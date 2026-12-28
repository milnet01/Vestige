// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_instance.h
/// @brief Runtime state for one visual script graph attached to one entity.
#pragma once

#include "scripting/blackboard.h"
#include "scripting/script_graph.h"
#include "scripting/script_value.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class Engine;
class ScriptingSystem;

/// @brief Runtime state for a single node in an active script.
struct ScriptNodeInstance
{
    uint32_t nodeId = 0;
    std::string typeName;

    /// @brief Per-instance property values (from graph definition + overrides).
    /// Keyed by string because the on-disk schema (ScriptNodeDef::properties)
    /// uses strings; values are read by ScriptContext::readInput which falls
    /// back to this map after checking output caches and connections.
    std::map<std::string, ScriptValue> properties;

    /// @brief Cached output pin values, set during execute(). Keyed by PinId
    /// for hot-path performance — no string hashing on read/write (audit M10).
    /// Use ScriptContext::setOutput / readInput for the string-named path.
    std::unordered_map<PinId, ScriptValue> outputValues;

    /// @brief Persistent per-node runtime state for stateful nodes.
    /// Survives across execute() calls (unlike outputValues, which is cleared).
    /// Used by DoOnce, Gate, FlipFlop, ForLoop index, etc. Keyed by PinId
    /// (audit M10).
    std::unordered_map<PinId, ScriptValue> runtimeState;
};

/// @brief A pending latent action (e.g. Delay timer, WaitForEvent, Timeline).
struct PendingLatentAction
{
    uint32_t nodeId = 0;
    std::string outputPin;  ///< Output pin to trigger when the action completes

    /// @brief Remaining time in seconds (time-based actions). Set to < 0 to mean
    /// "not time-based" (condition-only). Reaching 0 fires outputPin.
    float remainingTime = 0.0f;

    /// @brief Total duration (for progress calculation). 0 if not used.
    float totalDuration = 0.0f;

    /// @brief For condition-based waits — returns true when the wait is satisfied.
    std::function<bool()> condition;

    /// @brief Optional per-frame callback invoked before completion. Receives
    /// progress in [0,1] (1 = complete). Used by Timeline / MoveTo.
    std::function<void(float progress)> onTick;
};

/// @brief Runtime instance of a ScriptGraph, owning execution state.
///
/// Created when a ScriptComponent activates a graph. Destroyed when the
/// component is removed or the scene unloads.
class ScriptInstance
{
public:
    ScriptInstance() = default;

    /// @brief Unregisters the script first when it is still registered.
    ///
    /// **Never destroy a script while its own chain runs** (isRunningChain()),
    /// for example from a listener of an event it publishes: the chain goes on
    /// with this object. Unregister it there and destroy it later. A debug
    /// build stops on an assert; a release build logs an error and may crash.
    ~ScriptInstance();

    // ScriptingSystem and waiting actions keep this object's address.
    ScriptInstance(const ScriptInstance&) = delete;
    ScriptInstance& operator=(const ScriptInstance&) = delete;

    /// @brief Initialize from a graph definition. A registered instance is
    /// unregistered first: register it again to run it. Not while its own
    /// chain runs: a debug build stops on an assert, a release build logs an
    /// error and leaves the script as it was.
    /// @param graph The graph asset (shared, not owned). See the lifetime
    ///   contract below — the caller must ensure the graph outlives every
    ///   ScriptInstance referencing it.
    /// @param entityId The entity this instance is attached to.
    ///
    /// **Graph lifetime contract:** this class stores a raw pointer to the
    /// graph (`m_graph`). It does NOT extend the graph's lifetime. The caller
    /// is responsible for destroying all ScriptInstances derived from a graph
    /// **before** the graph itself is destroyed. Violating this invariant
    /// produces use-after-free when the instance or its connection indices
    /// are queried. If this becomes a recurring footgun, the mitigation is to
    /// switch `m_graph` to `std::shared_ptr<const ScriptGraph>` at the cost
    /// of one extra atomic refcount per instance (audit H2).
    void initialize(const ScriptGraph& graph, uint32_t entityId);

    /// @brief Get the source graph.
    const ScriptGraph& graph() const { return *m_graph; }

    /// @brief Get the entity this instance belongs to.
    uint32_t entityId() const { return m_entityId; }

    /// @brief Whether this instance is currently active (processing events).
    bool isActive() const { return m_active; }
    void setActive(bool active) { m_active = active; }

    /// @brief The system this instance is registered with, or null. Only
    /// ScriptingSystem calls it.
    void setRegisteredWith(ScriptingSystem* system) { m_registeredWith = system; }

    /// @brief Whether a chain of this script is running, also while it waits
    /// for one it set off in another script.
    bool isRunningChain() const { return m_runningChains > 0; }

    /// @brief Called by ScriptingSystem around each chain.
    void beginChain() { ++m_runningChains; }
    void endChain() { --m_runningChains; }

    // -- Node instances --

    ScriptNodeInstance* getNodeInstance(uint32_t nodeId);
    const ScriptNodeInstance* getNodeInstance(uint32_t nodeId) const;
    const std::unordered_map<uint32_t, ScriptNodeInstance>& nodeInstances() const
    {
        return m_nodeInstances;
    }

    // -- Variables --

    /// @brief The stores this script shares with others. ScriptingSystem sets
    /// them while the instance is registered; null means there is none.
    struct SharedBlackboards
    {
        Blackboard* entity = nullptr;
        Blackboard* scene = nullptr;
        Blackboard* application = nullptr;
    };
    void setSharedBlackboards(const SharedBlackboards& shared) { m_shared = shared; }

    /// @brief The store that holds the variables of @a scope. The script's own
    /// one stands in where there is no other: for a shared store that is null
    /// (for Entity the first use logs a warning, since a script may expect it),
    /// for Saved, which nothing keeps on disk yet, and for Flow, whose
    /// variables live in the ScriptContext.
    Blackboard& blackboard(VariableScope scope);

    // -- Graph-scope blackboard --

    Blackboard& graphBlackboard() { return m_graphBlackboard; }
    const Blackboard& graphBlackboard() const { return m_graphBlackboard; }

    // -- Latent actions --

    /// @brief Most actions that may wait at once, for one node and for the
    /// whole script. Without a limit, a wait started every frame that never
    /// ends would use ever more memory and time. The lower limit for one node
    /// leaves room for the script's other timers; it still lets a Delay
    /// started every frame at 60 FPS last 17 seconds.
    static constexpr size_t MAX_PENDING_ACTIONS_PER_NODE = 1024;
    static constexpr size_t MAX_PENDING_ACTIONS = 4096;

    /// @brief Queues an action to finish on a later frame. Past a limit above
    /// it is dropped, so its output never fires; the first drop is logged.
    void addLatentAction(PendingLatentAction action);
    std::vector<PendingLatentAction>& pendingActions() { return m_pendingActions; }

    /// @brief How many waits ScriptingSystem took out of pendingActions() for
    /// this frame's tick and has not run yet. They are lost, too, when the
    /// script stops meanwhile.
    size_t waitsBeingTicked() const { return m_waitsBeingTicked; }
    void setWaitsBeingTicked(size_t count) { m_waitsBeingTicked = count; }

    // -- Generation token (AUDIT.md §H9, FIXPLAN D4) -----------------------
    //
    // Every initialize() call of any instance takes a new number, so latent-
    // action callbacks that capture this instance by raw pointer can validate
    // that it hasn't been re-initialised (e.g. editor test-play cycle), or
    // replaced by another one at the same address, since the callback was
    // enqueued. A mismatch means the captured nodeId may now
    // refer to a different node in a rebuilt graph — the callback should
    // drop rather than dereference.

    uint32_t generation() const { return m_generation; }

    // -- Event subscriptions (for cleanup) --

    void addSubscription(uint32_t subscriptionId);
    const std::vector<uint32_t>& subscriptions() const { return m_subscriptions; }
    void clearSubscriptions() { m_subscriptions.clear(); }

    // -- Event re-entrancy guard --

    /// @brief Cap on synchronous EventBus re-entries into this instance.
    /// Drops the event when, e.g., a PublishEvent node re-publishes the event
    /// type its OnCustomEvent is listening for. Nested dispatches count
    /// towards one ScriptContext::MAX_CALL_DEPTH too, but reaching that stops
    /// the whole chain; this ends the loop after a few rounds. Small values allow legitimate one-or-two-hop chains
    /// (A publishes B, B's handler publishes C) without harm.
    static constexpr int MAX_EVENT_REENTRY_DEPTH = 4;

    int eventDispatchDepth() const { return m_eventDispatchDepth; }
    void incrementEventDispatchDepth() { ++m_eventDispatchDepth; }
    void decrementEventDispatchDepth() { --m_eventDispatchDepth; }

    // -- Find nodes by type --

    /// @brief Find all node instances of a given type name. Backed by the
    /// pre-built type index (audit M9) — O(1) average map lookup with no
    /// per-call allocation. Returns an empty vector for unknown types.
    const std::vector<uint32_t>& nodesByType(const std::string& typeName) const;

    /// @brief Backwards-compatible by-value variant. Internally calls
    /// nodesByType() and copies. Prefer nodesByType() on hot paths.
    std::vector<uint32_t> findNodesByType(const std::string& typeName) const;

    // -- Hot-path caches (populated in initialize(), immutable thereafter) --

    /// @brief Cached IDs of OnUpdate nodes. Avoids a per-frame linear scan of
    /// all nodes inside ScriptingSystem::tickUpdateNodes (audit H3 → M9).
    const std::vector<uint32_t>& updateNodes() const;

    /// @brief Find the (first) connection whose source is the given node/pin.
    /// Uses a pre-built index: O(pins-per-node) instead of O(total-connections)
    /// per call (audit H4). Returns nullptr if no such connection exists.
    /// PinId form is the hot path; the string overload interns + forwards.
    const ScriptConnection* findOutputConnection(
        uint32_t nodeId, PinId pinId) const;
    const ScriptConnection* findOutputConnection(
        uint32_t nodeId, const std::string& pinName) const;

    /// @brief Visit every connection that fans out from the given node/pin.
    /// Phase 10.9 Sc1 — replaces the "first match wins" semantics of
    /// `findOutputConnection` for execution fan-out. Templates like
    /// `DoOnce.Then → PlayAnim` *and* `DoOnce.Then → PlaySound` are valid
    /// graph constructs (the compiler accepts them; pass 6 only forbids
    /// duplicate *input* pins). The callback is invoked once per matching
    /// `ScriptConnection`. Order matches `m_outputByNode[nodeId]` insertion
    /// order, which mirrors the source `ScriptGraph::connections` vector.
    template <typename F>
    void forEachOutputConnection(uint32_t nodeId, PinId pinId, F&& fn) const
    {
        auto it = m_outputByNode.find(nodeId);
        if (it == m_outputByNode.end())
        {
            return;
        }
        for (const auto& pc : it->second)
        {
            if (pc.pin == pinId)
            {
                fn(*pc.conn);
            }
        }
    }

    /// @brief Find the connection whose target is the given node/pin. Returns
    /// nullptr if the pin has no incoming connection.
    const ScriptConnection* findInputConnection(
        uint32_t nodeId, PinId pinId) const;
    const ScriptConnection* findInputConnection(
        uint32_t nodeId, const std::string& pinName) const;

private:
    /// @brief Rebuild the hot-path caches (updateNodes + connection indices).
    /// Called at the end of initialize(); no runtime graph mutation is
    /// supported by this design.
    void rebuildCaches();

    struct PinConnection
    {
        PinId pin;                 ///< Interned pin id (audit M10).
        const ScriptConnection* conn;
    };

    const ScriptGraph* m_graph = nullptr;
    uint32_t m_entityId = 0;
    uint32_t m_generation = 0;  ///< New on every initialize(); see AUDIT.md §H9.
    bool m_active = false;
    ScriptingSystem* m_registeredWith = nullptr;

    std::unordered_map<uint32_t, ScriptNodeInstance> m_nodeInstances;
    Blackboard m_graphBlackboard;
    SharedBlackboards m_shared;
    std::vector<PendingLatentAction> m_pendingActions;
    size_t m_waitsBeingTicked = 0;
    bool m_pendingLimitReported = false;  ///< One log line per initialize().
    bool m_noEntityStoreReported = false; ///< One log line per initialize().
    std::vector<uint32_t> m_subscriptions; ///< EventBus subscription IDs
    int m_eventDispatchDepth = 0;
    int m_runningChains = 0;

    // Hot-path caches (see audit H3/H4/M9).
    std::unordered_map<std::string, std::vector<uint32_t>> m_typeIndex;
    std::unordered_map<uint32_t, std::vector<PinConnection>> m_outputByNode;
    std::unordered_map<uint32_t, std::vector<PinConnection>> m_inputByNode;
};

} // namespace Vestige
