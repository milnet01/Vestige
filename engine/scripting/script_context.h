// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_context.h
/// @brief Execution context for interpreting visual script graphs.
#pragma once

#include "scripting/blackboard.h"
#include "scripting/script_instance.h"
#include "scripting/script_value.h"
#include "scripting/node_type_registry.h"

#include <cstdint>
#include <string>
#include <unordered_map>

namespace Vestige
{

class Engine;

/// @brief How much a chain has run so far. The scripts that a chain sets off
/// by publishing an event count towards the same one.
struct ExecutionBudget
{
    int callDepth = 0;
    int nodesExecuted = 0;
    bool aborted = false;  ///< A limit was hit; no execution node runs any more.
};

/// @brief Execution context for one impulse through a script graph.
///
/// Created when an event fires or execution is resumed from a latent action.
/// Provides the API that node execute functions use to read inputs, write
/// outputs, trigger downstream nodes, and access engine systems.
///
/// The context walks the graph node-by-node (interpreter pattern). Data pins
/// are evaluated lazily by pulling from connected outputs.
class ScriptContext
{
public:
    /// @brief Create a context for executing within a specific instance.
    /// @param instance The script instance (owns graph + runtime state).
    /// @param registry The node type registry (for looking up execute functions).
    /// @param engine The engine (for EventBus, systems, etc.). May be
    ///   ``nullptr`` for unit tests that only exercise the interpreter;
    ///   nodes that need the engine must check before deref (see
    ///   ``engine()``). Previously this was ``Engine&`` and tests used a
    ///   ``reinterpret_cast<Engine*>(&nullptr)`` hack to get around the
    ///   reference-must-be-valid rule — that was UB optimizable to false
    ///   under -O2, fixed by making the pointer nullable here (AUDIT.md §H5).
    /// @param sharedBudget The budget of the chain this one is part of; it
    ///   must outlive the context. Null gives the context its own.
    ScriptContext(ScriptInstance& instance,
                  const NodeTypeRegistry& registry,
                  Engine* engine,
                  ExecutionBudget* sharedBudget = nullptr);

    // m_budget may refer to the context's own m_ownBudget.
    ScriptContext(const ScriptContext&) = delete;
    ScriptContext& operator=(const ScriptContext&) = delete;

    // -- Data evaluation (pull from connected outputs or use default) --

    /// @brief Read a data input pin's value.
    /// If connected, evaluates the source node's output. Otherwise returns the
    /// pin's default value or the node's property override.
    ///
    /// PinId form is the hot path used by node lambdas (audit M10). The
    /// `const std::string&` overload interns the name and forwards — keeps
    /// test code and editor lookups readable.
    ScriptValue readInput(const ScriptNodeInstance& node, PinId pinId);
    ScriptValue readInput(const ScriptNodeInstance& node,
                          const std::string& pinName);

    /// @brief Typed convenience wrapper for readInput.
    template <typename T>
    T readInputAs(const ScriptNodeInstance& node, PinId pinId);
    template <typename T>
    T readInputAs(const ScriptNodeInstance& node, const std::string& pinName)
    {
        return readInputAs<T>(node, internPin(pinName));
    }

    /// @brief Read an entity input pin. 0, the script's own entity, comes only
    /// from a pin with nothing connected. A connected pin that brings 0 (a
    /// search that found nothing, a hit on something that is no entity, a
    /// variable never set) gives NO_ENTITY_ID.
    uint32_t readEntityId(const ScriptNodeInstance& node, PinId pinId);

    // -- Output value setting --

    /// @brief Set a data output pin's value (called from node execute functions).
    void setOutput(const ScriptNodeInstance& node, PinId pinId,
                   const ScriptValue& value);
    void setOutput(const ScriptNodeInstance& node, const std::string& pinName,
                   const ScriptValue& value);

    // -- Execution flow (push through execution pins) --

    /// @brief Trigger an execution output pin, continuing the chain.
    /// Follows the connection from the named output pin to the next node
    /// and calls that node's execute function.
    void triggerOutput(const ScriptNodeInstance& node, PinId pinId);
    void triggerOutput(const ScriptNodeInstance& node,
                       const std::string& pinName);

    /// @brief Execute a specific node by ID (used for event entry points).
    void executeNode(uint32_t nodeId);

    // -- Variable access --

    /// @brief The variable's value. A Flow variable not set in this chain has
    /// the default the graph declares for it; anything else unset reads 0.
    ScriptValue getVariable(const std::string& name, VariableScope scope) const;
    bool hasVariable(const std::string& name, VariableScope scope) const;
    void setVariable(const std::string& name, VariableScope scope,
                     const ScriptValue& value);

    /// @brief Reads the node's "Scope" pin: "flow", "graph", "entity", "scene"
    /// or "application". Any other text means "graph"; the compiler warns.
    VariableScope readVariableScope(const ScriptNodeInstance& node);

    // -- Latent support --

    /// @brief Longest time a latent action may take. Far above it, taking one
    /// frame off the remaining time no longer changes the float.
    static constexpr float MAX_LATENT_SECONDS = 3600.0f;

    /// @brief @a seconds cut to MAX_LATENT_SECONDS, with a warning when it was
    /// longer.
    static float limitLatentSeconds(float seconds);

    /// @brief Register a time-based latent action (e.g. Delay).
    /// After the given seconds, the specified output pin will be triggered.
    void scheduleDelay(const ScriptNodeInstance& node,
                       const std::string& outputPin, float seconds);

    /// @brief Register a condition-based latent action.
    /// Each frame, the condition is checked. When it returns true, the output
    /// pin is triggered.
    void scheduleWaitForCondition(const ScriptNodeInstance& node,
                                  const std::string& outputPin,
                                  std::function<bool()> condition);

    // -- Engine access --

    /// @brief Engine pointer (may be null in tests — always check before
    /// dereferencing).
    Engine* engine() { return m_engine; }
    ScriptInstance& instance() { return m_instance; }

    // -- Scene/entity convenience (may return nullptr in headless tests) --

    /// @brief Get the active scene, or nullptr if none / engine is uninitialised.
    class Scene* activeScene();

    /// @brief Look up an entity by ID in the active scene. Returns nullptr
    /// if no scene is active or the entity doesn't exist.
    class Entity* findEntity(uint32_t entityId);

    /// @brief Resolve an entity reference: value 0 means "owner entity"
    /// (the entity this script instance is attached to). Any other value is
    /// treated as a raw entity ID looked up in the active scene, where
    /// NO_ENTITY_ID is never found.
    class Entity* resolveEntity(uint32_t entityId);

    // -- Multi-input dispatch (audit L6) --

    /// @brief PinId of the input pin whose connection routed execution into
    /// the currently-executing node. INVALID_PIN_ID for the initial entry
    /// of an execution chain (no incoming connection). Multi-input nodes
    /// (Gate's Open/Close/Toggle, future merge nodes) dispatch on this to
    /// distinguish which input fired.
    PinId entryPin() const { return m_entryPin; }

    // -- Diagnostics --

    int callDepth() const { return m_budget.callDepth; }
    int nodesExecuted() const { return m_budget.nodesExecuted; }

    /// @brief True once the chain has hit MAX_CALL_DEPTH or
    /// MAX_NODES_PER_CHAIN. No further execution node runs in this context; a
    /// node that loops over its outputs should stop looping. The input that
    /// hit the limit was read as if the refused pure node gave 0; the running
    /// node's other inputs still evaluate, within the same limits.
    bool isAborted() const { return m_budget.aborted; }

    /// @brief Maximum nested nodes within a single chain, pure nodes
    /// included. Reaching it aborts the whole chain. Prevents infinite recursion via a cycle of execution-pin connections.
    /// 256 leaves plenty of room for legitimate branch/sequence/switch
    /// nesting while catching pathological graphs. Latent re-triggers and
    /// events from outside a script start at 0; a script that hears an event
    /// a script published counts on from the publisher (3D_E-1544).
    static constexpr int MAX_CALL_DEPTH = 256;

    /// @brief Maximum total nodes executed within a single chain, pure nodes
    /// included. Guards against runaway non-recursive patterns. flow_nodes.cpp
    /// checks at compile time that it leaves the loop nodes room to reach
    /// their own iteration caps first (3D_E-0862).
    static constexpr int MAX_NODES_PER_CHAIN = 100000;

private:
    /// @brief Find the connection feeding a node's input pin.
    const ScriptConnection* findInputConnection(uint32_t nodeId,
                                                 PinId pinId) const;

    /// @brief Whether the limits allow one more node now. The first refusal
    /// logs an error and aborts the chain; later ones are silent.
    bool mayRunAnotherNode();

    /// @brief The default the graph declares for a Flow variable, or null.
    const ScriptValue* findFlowDefault(const std::string& name) const;

    /// @brief Evaluate a pure node's output value by calling its execute function.
    ScriptValue evaluatePureNode(uint32_t nodeId, PinId outputPinId);

    ScriptInstance& m_instance;
    const NodeTypeRegistry& m_registry;
    Engine* m_engine;  ///< Nullable; see constructor docstring.

    ExecutionBudget m_ownBudget;  ///< Unused when the budget is shared.
    ExecutionBudget& m_budget;
    int m_refusedEvaluations = 0; ///< Pure nodes a limit kept from running.
    PinId m_entryPin = INVALID_PIN_ID; ///< Set by triggerOutput before executeNode.

    // Blackboard references for non-owned scopes
    Blackboard m_flowBlackboard; ///< Flow scope — local to this execution chain

    /// @brief Memoization cache for pure-node outputs (audit M11). Key packs
    /// `(nodeId << 32) | pinId` — a pure node read several times between two
    /// impure nodes runs once. executeNode empties it whenever an impure node
    /// runs, since that node may change what the pure nodes read (3D_E-0861).
    /// Cache lives on the ScriptContext stack and dies with it, so cross-tick
    /// or cross-event-dispatch staleness is impossible.
    std::unordered_map<uint64_t, ScriptValue> m_pureCache;
};

// ---------------------------------------------------------------------------
// Template implementations
// ---------------------------------------------------------------------------

template <>
inline bool ScriptContext::readInputAs<bool>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asBool();
}

template <>
inline int32_t ScriptContext::readInputAs<int32_t>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asInt();
}

template <>
inline float ScriptContext::readInputAs<float>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asFloat();
}

template <>
inline std::string ScriptContext::readInputAs<std::string>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asString();
}

template <>
inline glm::vec3 ScriptContext::readInputAs<glm::vec3>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asVec3();
}

template <>
inline glm::vec4 ScriptContext::readInputAs<glm::vec4>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asVec4();
}

template <>
inline glm::quat ScriptContext::readInputAs<glm::quat>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readInput(node, pinId).asQuat();
}

template <>
inline uint32_t ScriptContext::readInputAs<uint32_t>(
    const ScriptNodeInstance& node, PinId pinId)
{
    return readEntityId(node, pinId);
}

} // namespace Vestige
