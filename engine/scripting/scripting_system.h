// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scripting_system.h
/// @brief Domain system for visual scripting — manages script lifecycle and execution.
#pragma once

#include "core/event_bus.h"
#include "core/i_system.h"
#include "scripting/blackboard.h"
#include "scripting/node_type_registry.h"
#include "scripting/script_instance.h"

#include <set>
#include <string>
#include <vector>

namespace Vestige
{

struct ExecutionBudget;

/// @brief Registers every built-in node family into @a registry. The one list
///        of families: ScriptingSystem and the editor's node palette both
///        call it, so a new family appears in both.
void registerAllNodeTypes(NodeTypeRegistry& registry);

/// @brief Domain system that manages visual script lifecycle and execution.
///
/// Responsibilities:
/// - Registers built-in node types at initialization
/// - Loads script graphs and creates instances on scene load (not wired yet:
///   onSceneLoad only logs; instances come from registerInstance)
/// - Subscribes event nodes to the EventBus
/// - Ticks OnUpdate nodes and latent actions each frame
/// - Manages scene and application blackboards
/// - Cleans up on scene unload
class ScriptingSystem : public ISystem
{
public:
    ScriptingSystem() = default;

    /// @brief Forgets the registered scripts. Call shutdown() first: it takes
    ///        their handlers off the EventBus.
    ~ScriptingSystem() override;

    // -- ISystem interface --
    const std::string& getSystemName() const override;

    /// @brief Initialise the scripting system.
    ///
    /// Registers the built-in node types. Initialising again replaces each
    /// entry by its type name, so it makes no duplicates. Call shutdown()
    /// first: it takes the running scripts off the previous engine's EventBus.
    bool initialize(Engine& engine) override;

    /// @brief Tear down the scripting system.
    ///
    /// Deactivates and forgets every script instance and empties the scene and
    /// application blackboards. The node types stay registered.
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneLoad(Scene& scene) override;
    void onSceneUnload(Scene& scene) override;

    // -- Node type registry --
    NodeTypeRegistry& nodeRegistry() { return m_nodeRegistry; }
    const NodeTypeRegistry& nodeRegistry() const { return m_nodeRegistry; }

    // -- Engine access (for subscription callbacks that need it) --
    Engine* engine() { return m_engine; }
    const Engine* engine() const { return m_engine; }

    // -- Blackboards --
    Blackboard& sceneBlackboard() { return m_sceneBlackboard; }
    Blackboard& appBlackboard() { return m_appBlackboard; }

    // -- Active instances (for debugging/profiling) --
    const std::vector<ScriptInstance*>& activeInstances() const
    {
        return m_activeInstances;
    }

    /// @brief Manually execute an event on a specific instance (for testing).
    void fireEvent(ScriptInstance& instance, uint32_t nodeId);

    /// @brief Runs what is connected to an output pin of @a node. For the
    ///        EventBus handlers of event nodes. A chain started while another
    ///        runs counts towards that one's limits.
    void triggerOutput(ScriptInstance& instance, const ScriptNodeInstance& node,
                       const std::string& pinName);

    /// @brief Register a script instance for active execution. Subscribes its
    /// event nodes to the EventBus and adds it to the active list.
    ///
    /// Call this after the instance's graph has been assigned to make the
    /// script live. It stops at unregisterInstance(), at the instance's next
    /// initialize(), when the instance is destroyed, or once the instance's
    /// entity is destroyed: its On Destroy nodes fire first, and its waits are
    /// cancelled with a warning. While a chain of the instance runs, neither
    /// initialize nor destroy it: unregister it, and do the rest later.
    ///
    /// @param entityBlackboard Where its Entity variables live: the owning
    ///        ScriptComponent's entityBlackboard(), which must outlive the
    ///        registration. Null, for a script on no entity, keeps them in
    ///        the script's own store.
    void registerInstance(ScriptInstance& instance, Blackboard* entityBlackboard = nullptr);

    /// @brief Unregister a script instance. Unsubscribes event nodes, cancels
    /// pending latent actions, and removes it from the active list.
    void unregisterInstance(ScriptInstance& instance);

    /// @brief Check whether a given instance pointer is currently registered.
    /// Used by EventBus callbacks to guard against calling back into an
    /// instance that has already been unregistered or destroyed.
    bool isInstanceActive(const ScriptInstance* instance) const;

    /// @brief Generation-aware liveness check (Phase 10.9 Sc6 / AUDIT §H9).
    /// Returns true only when the pointer is registered AND the instance's
    /// current generation matches the one captured at subscribe time. Closes
    /// the ABA hazard where a re-initialised instance, or a new one at the
    /// address of a destroyed one (each gets a new generation in `ScriptInstance::initialize`) would otherwise dispatch
    /// events captured under the previous graph state.
    bool isInstanceActive(const ScriptInstance* instance,
                          uint32_t expectedGeneration) const;

private:
    class ChainScope;

    /// @brief Register all built-in node types.
    void registerCoreNodes();

    /// @brief Gives the instance the stores it shares with other scripts, and
    ///        gives each variable it declares there its default, unless the
    ///        variable has a value already.
    void shareBlackboards(ScriptInstance& instance, Blackboard* entityBlackboard);

    /// @brief Subscribe all event nodes in the given instance's graph to the
    /// EventBus. Handled by eventTypeName string dispatch.
    void subscribeEventNodes(ScriptInstance& instance);

    /// @brief Warns, once per graph, when the script has collision nodes and no
    ///        trigger nodes on an entity whose collider is a sensor: a sensor
    ///        hits nothing, so none of them ever fires.
    void warnIfOnlyListensForHitsOnASensor(const ScriptInstance& instance);

    /// @brief Unsubscribes and deactivates every registered instance, then
    ///        forgets them. Shared by shutdown() and onSceneUnload().
    void deactivateAllInstances();

    /// @brief Fires the OnDestroy nodes of every script whose entity is still
    ///        in @a scene, which is about to be emptied.
    void fireOnDestroyForScene(Scene& scene);

    /// @brief Fires the OnDestroy nodes of one script.
    void fireOnDestroyNodes(ScriptInstance& instance);

    /// @brief Fires the OnDestroy nodes of the entity's scripts, then stops the
    ///        scripts: at once, or when the chain that is running ends.
    void onEntityDestroyed(uint32_t entityId);

    /// @brief Unregisters the scripts onEntityDestroyed() left to stop.
    void stopScriptsOfDestroyedEntities();

    /// @brief Tick all pending latent actions (timers, conditions).
    void tickLatentActions(float deltaTime);

    /// @brief Ticks one script's latent actions and runs what the finished
    ///        ones are connected to.
    void tickLatentActionsOf(ScriptInstance& instance, float deltaTime);

    /// @brief Tick OnUpdate nodes on all active instances.
    void tickUpdateNodes(float deltaTime);

    static const std::string SYSTEM_NAME;

    Engine* m_engine = nullptr;
    NodeTypeRegistry m_nodeRegistry;

    std::vector<ScriptInstance*> m_activeInstances;
    std::vector<ScriptInstance*> m_stoppingInstances;  ///< Active ones whose entity is destroyed.
    bool m_unloadingScene = false;  ///< True inside fireOnDestroyForScene().
    SubscriptionId m_entityDestroyedSubscription = 0;
    ExecutionBudget* m_chainBudget = nullptr;  ///< Of the running chain; null when none runs.
    std::set<std::string> m_graphsWarnedOnSensors;  ///< By graph name.

    Blackboard m_sceneBlackboard;
    Blackboard m_appBlackboard;
};

} // namespace Vestige
