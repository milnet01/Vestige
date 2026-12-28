// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scripting_system.cpp
/// @brief ScriptingSystem implementation — visual script lifecycle and execution.
#include "scripting/scripting_system.h"
#include "scripting/action_nodes.h"
#include "scripting/core_nodes.h"
#include "scripting/event_nodes.h"
#include "scripting/flow_nodes.h"
#include "scripting/latent_nodes.h"
#include "scripting/pure_nodes.h"
#include "scripting/script_compiler.h"
#include "scripting/script_context.h"
#include "scripting/script_events.h"
#include "core/engine.h"
#include "core/system_events.h"
#include "core/logger.h"
#include "physics/collision_event.h"  // CollisionEvent (S8 wires OnCollisionEnter/Exit) — Jolt-free
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <unordered_set>
#include <utility>

namespace Vestige
{

namespace
{

/// @brief The entity that @p owner touches or lets go of in a contact, or
///        nothing when the contact is not for its node: another phase, a sensor
///        contact for a collision node (or the reverse), or other entities'.
///        A graph on entity 0 hears every contact, and gets the far side's id.
std::optional<uint32_t> otherSideOf(const CollisionEvent& e, uint32_t owner, bool isEnter,
                                    bool isTrigger)
{
    if (e.isEnter != isEnter || e.isTrigger != isTrigger
        || (owner != 0 && e.entityA != owner && e.entityB != owner))
    {
        return std::nullopt;
    }
    return e.entityA == owner ? e.entityB : e.entityA;
}

/// @brief Helper that subscribes one event node to an EventBus event type.
/// The populate lambda copies event fields into the node's output data pins,
/// then the trigger pin is fired to continue execution.
///
/// Lifetime model: the lambda captures *pointers* and performs a liveness
/// check via ScriptingSystem::isInstanceActive before dereferencing. The check
/// is safe for a destroyed instance because its destructor unregisters it.
///
/// A populate lambda that returns `false` (via the overload taking a
/// predicate-shaped callable) signals "filter mismatch" — the trigger pin is
/// NOT fired in that case (audit M1).
template <typename EventT>
SubscriptionId subscribeOneEventNode(
    ScriptingSystem* sys,
    ScriptInstance* instance,
    uint32_t nodeId,
    std::string triggerPin,
    std::function<void(const EventT&, ScriptNodeInstance&)> populate)
{
    const uint32_t subscribeGen = instance ? instance->generation() : 0u;
    return sys->engine()->getEventBus().subscribe<EventT>(
        [sys, instance, subscribeGen, nodeId,
         triggerPin = std::move(triggerPin),
         populate = std::move(populate)]
        (const EventT& event)
        {
            // Liveness guard (Sc6): drop if instance is gone OR has been
            // re-initialised since this subscription was captured. The
            // generation gate closes the ABA hazard noted in AUDIT §H9.
            if (!sys || !sys->isInstanceActive(instance, subscribeGen))
            {
                return;
            }
            // Re-entrancy guard: stops a PublishEvent node that re-publishes
            // the event type its OnCustomEvent is listening for after a few
            // rounds, well before the chain's limits would.
            if (instance->eventDispatchDepth() >=
                ScriptInstance::MAX_EVENT_REENTRY_DEPTH)
            {
                Logger::warning(
                    "[ScriptingSystem] Event re-entrancy cap hit in graph '" +
                    instance->graph().name + "' — event dropped");
                return;
            }
            ScriptNodeInstance* nodeInst = instance->getNodeInstance(nodeId);
            if (!nodeInst)
            {
                return;
            }
            populate(event, *nodeInst);
            instance->incrementEventDispatchDepth();
            sys->triggerOutput(*instance, *nodeInst, triggerPin);
            instance->decrementEventDispatchDepth();
        });
}

/// @brief Variant of subscribeOneEventNode that honors a populate function
/// returning bool: true = fire the trigger, false = filter out (skip).
/// Used for OnCustomEvent where the node has a per-event name filter and
/// should NOT fire downstream execution on filter mismatch.
template <typename EventT>
SubscriptionId subscribeFilteredEventNode(
    ScriptingSystem* sys,
    ScriptInstance* instance,
    uint32_t nodeId,
    std::string triggerPin,
    std::function<bool(const EventT&, ScriptNodeInstance&)> populate)
{
    const uint32_t subscribeGen = instance ? instance->generation() : 0u;
    return sys->engine()->getEventBus().subscribe<EventT>(
        [sys, instance, subscribeGen, nodeId,
         triggerPin = std::move(triggerPin),
         populate = std::move(populate)]
        (const EventT& event)
        {
            if (!sys || !sys->isInstanceActive(instance, subscribeGen))
            {
                return;
            }
            if (instance->eventDispatchDepth() >=
                ScriptInstance::MAX_EVENT_REENTRY_DEPTH)
            {
                Logger::warning(
                    "[ScriptingSystem] Event re-entrancy cap hit in graph '" +
                    instance->graph().name + "' — event dropped");
                return;
            }
            ScriptNodeInstance* nodeInst = instance->getNodeInstance(nodeId);
            if (!nodeInst)
            {
                return;
            }
            if (!populate(event, *nodeInst))
            {
                // Filter rejected this event — do not trigger downstream.
                return;
            }
            instance->incrementEventDispatchDepth();
            sys->triggerOutput(*instance, *nodeInst, triggerPin);
            instance->decrementEventDispatchDepth();
        });
}

} // namespace

const std::string ScriptingSystem::SYSTEM_NAME = "Scripting";

/// @brief Marks one chain of a script as running. The outermost one holds the budget that
/// the chains it sets off share, and stops the scripts whose entity went
/// meanwhile when it ends.
class ScriptingSystem::ChainScope
{
public:
    ChainScope(ScriptingSystem& system, ScriptInstance& instance)
        : m_system(system)
        , m_instance(instance)
        , m_isOutermost(system.m_chainBudget == nullptr)
    {
        m_instance.beginChain();
        if (m_isOutermost)
        {
            m_system.m_chainBudget = &m_budget;
        }
    }

    ~ChainScope()
    {
        m_instance.endChain();
        if (m_isOutermost)
        {
            m_system.m_chainBudget = nullptr;
            m_system.stopScriptsOfDestroyedEntities();
        }
    }

    ChainScope(const ChainScope&) = delete;
    ChainScope& operator=(const ChainScope&) = delete;

private:
    ScriptingSystem& m_system;
    ScriptInstance& m_instance;
    ExecutionBudget m_budget;
    bool m_isOutermost;
};

ScriptingSystem::~ScriptingSystem()
{
    // shutdown() is the way to take handlers off the bus; the engine may be
    // gone by now. The scripts must not call back into this object.
    for (auto* instance : m_activeInstances)
    {
        instance->setRegisteredWith(nullptr);
    }
}

// ---------------------------------------------------------------------------
// ISystem interface
// ---------------------------------------------------------------------------

const std::string& ScriptingSystem::getSystemName() const
{
    return SYSTEM_NAME;
}

bool ScriptingSystem::initialize(Engine& engine)
{
    m_engine = &engine;

    // Register all built-in node types
    registerCoreNodes();

    if (m_entityDestroyedSubscription == 0)
    {
        m_entityDestroyedSubscription = engine.getEventBus().subscribe<EntityDestroyedEvent>(
            [this](const EntityDestroyedEvent& e) { onEntityDestroyed(e.entityId); });
    }

    Logger::info("[ScriptingSystem] Initialized with " +
                 std::to_string(m_nodeRegistry.nodeCount()) + " node types");
    return true;
}

void ScriptingSystem::shutdown()
{
    deactivateAllInstances();
    m_sceneBlackboard.clear();
    // Note: appBlackboard persists across scenes but is cleared on shutdown
    m_appBlackboard.clear();
    if (m_engine)
    {
        m_engine->getEventBus().unsubscribe(m_entityDestroyedSubscription);
    }
    m_entityDestroyedSubscription = 0;
    m_engine = nullptr;

    Logger::info("[ScriptingSystem] Shut down");
}

void ScriptingSystem::deactivateAllInstances()
{
    // Takes each instance's handlers off the EventBus too: every handler holds
    // a pointer to this system, and the bus outlives it.
    while (!m_activeInstances.empty())
    {
        unregisterInstance(*m_activeInstances.back());
    }
}

void ScriptingSystem::update(float deltaTime)
{
    // 1. Tick OnUpdate event nodes
    tickUpdateNodes(deltaTime);

    // 2. Tick pending latent actions (timers, conditions)
    tickLatentActions(deltaTime);
}

void ScriptingSystem::onSceneLoad(Scene& /*scene*/)
{
    // In the future, this will:
    // 1. Find all entities with ScriptComponent
    // 2. Load their graph assets
    // 3. Create ScriptInstance objects + call registerInstance() on each
    // 4. Fire OnStart for all scripts
    //
    // For now, instances are managed manually (via registerInstance) or by
    // the editor test-play workflow.

    Logger::info("[ScriptingSystem] Scene loaded — " +
                 std::to_string(m_activeInstances.size()) + " active scripts");
}

void ScriptingSystem::fireOnDestroyNodes(ScriptInstance& instance)
{
    const uint32_t generation = instance.generation();
    for (uint32_t nodeId : instance.nodesByType("OnDestroy"))
    {
        fireEvent(instance, nodeId);
        if (!isInstanceActive(&instance, generation))
        {
            return;  // The script ended itself; the list may be gone.
        }
    }
}

void ScriptingSystem::fireOnDestroyForScene(Scene& scene)
{
    m_unloadingScene = true;
    {
        // An entity one script destroys stays until every script has run.
        Scene::ScopedUpdate update(scene);
        const std::vector<ScriptInstance*> instances = m_activeInstances;
        for (auto* instance : instances)
        {
            if (!isInstanceActive(instance))
            {
                continue;  // An earlier script ended it.
            }
            // A script whose entity went earlier has fired already.
            const uint32_t owner = instance->entityId();
            if (owner != 0 && !scene.findEntityById(owner))
            {
                continue;
            }
            fireOnDestroyNodes(*instance);
        }
    }
    m_unloadingScene = false;
}

void ScriptingSystem::onEntityDestroyed(uint32_t entityId)
{
    // fireOnDestroyForScene fires the nodes itself, once, and every script
    // stops after it.
    if (m_unloadingScene || entityId == 0)
    {
        return;
    }
    std::vector<ScriptInstance*> owned;
    std::copy_if(m_activeInstances.begin(), m_activeInstances.end(), std::back_inserter(owned),
                 [entityId](const ScriptInstance* i) { return i->entityId() == entityId; });
    for (auto* instance : owned)
    {
        if (isInstanceActive(instance))
        {
            fireOnDestroyNodes(*instance);
        }
    }
    for (auto* instance : owned)
    {
        if (isInstanceActive(instance))
        {
            m_stoppingInstances.push_back(instance);
        }
    }
    // A script that destroys its own entity still runs the rest of its chain,
    // with its variables.
    if (!m_chainBudget)
    {
        stopScriptsOfDestroyedEntities();
    }
}

void ScriptingSystem::stopScriptsOfDestroyedEntities()
{
    while (!m_stoppingInstances.empty())
    {
        ScriptInstance& instance = *m_stoppingInstances.back();
        const size_t waits = instance.pendingActions().size() + instance.waitsBeingTicked();
        if (waits > 0)
        {
            Logger::warning("[ScriptingSystem] Script '" + instance.graph().name + "': its entity " +
                            std::to_string(instance.entityId()) + " is gone, so " +
                            std::to_string(waits) + " wait(s) were cancelled");
        }
        unregisterInstance(instance);
    }
}

void ScriptingSystem::onSceneUnload(Scene& scene)
{
    fireOnDestroyForScene(scene);
    deactivateAllInstances();
    m_sceneBlackboard.clear();

    Logger::info("[ScriptingSystem] Scene unloaded — all scripts deactivated");
}

// ---------------------------------------------------------------------------
// Instance registration
// ---------------------------------------------------------------------------

void ScriptingSystem::shareBlackboards(ScriptInstance& instance, Blackboard* entityBlackboard)
{
    instance.setSharedBlackboards({entityBlackboard, &m_sceneBlackboard, &m_appBlackboard});
    for (const VariableDef& def : instance.graph().variables)
    {
        // ScriptContext gives Flow variables their default.
        if (def.scope == VariableScope::FLOW)
        {
            continue;
        }
        Blackboard& store = instance.blackboard(def.scope);
        if (!store.has(def.name))
        {
            store.set(def.name, def.defaultValue);
        }
    }
}

void ScriptingSystem::registerInstance(ScriptInstance& instance, Blackboard* entityBlackboard)
{
    if (!m_engine)
    {
        Logger::warning("[ScriptingSystem] registerInstance called before initialize");
        return;
    }

    // Prevent double-registration
    auto it = std::find(m_activeInstances.begin(), m_activeInstances.end(),
                        &instance);
    if (it != m_activeInstances.end())
    {
        return;
    }

    // Validate the graph against the current node registry. Errors (unknown
    // types, dangling connections, pin-type mismatches, pure-data cycles)
    // would otherwise surface inside ScriptContext with a partial trace —
    // at registration we still have the full graph in scope, so log it all
    // and refuse to activate. Warnings are recorded but don't block.
    const CompilationResult compileResult =
        ScriptGraphCompiler::compile(instance.graph(), m_nodeRegistry);
    for (const auto& diag : compileResult.diagnostics)
    {
        const std::string prefix =
            "[ScriptingSystem] graph '" + instance.graph().name + "': ";
        switch (diag.severity)
        {
        case CompileSeverity::ERROR:
            Logger::error(prefix + diag.message);
            break;
        case CompileSeverity::WARNING:
            Logger::warning(prefix + diag.message);
            break;
        case CompileSeverity::INFO:
            Logger::info(prefix + diag.message);
            break;
        }
    }
    if (!compileResult.success)
    {
        Logger::error("[ScriptingSystem] Refusing to activate graph '" +
                      instance.graph().name +
                      "' — compile produced " +
                      std::to_string(
                          compileResult.countAt(CompileSeverity::ERROR)) +
                      " error(s)");
        return;
    }

    shareBlackboards(instance, entityBlackboard);
    subscribeEventNodes(instance);
    instance.setActive(true);
    instance.setRegisteredWith(this);
    m_activeInstances.push_back(&instance);
    warnIfOnlyListensForHitsOnASensor(instance);
}

void ScriptingSystem::warnIfOnlyListensForHitsOnASensor(const ScriptInstance& instance)
{
    const auto has = [&instance](const char* typeName)
    { return !instance.nodesByType(typeName).empty(); };
    if ((!has("OnCollisionEnter") && !has("OnCollisionExit"))
        || has("OnTriggerEnter") || has("OnTriggerExit"))
    {
        return;
    }
    Scene* scene = m_engine->getSceneManager().getActiveScene();
    const Entity* owner = scene ? scene->findEntityById(instance.entityId()) : nullptr;
    const auto* collider = owner ? owner->getComponent<Collider2DComponent>() : nullptr;
    if (!collider || !collider->isSensor
        || !m_graphsWarnedOnSensors.insert(instance.graph().name).second)
    {
        return;
    }
    Logger::warning("[ScriptingSystem] graph '" + instance.graph().name + "' on '"
                    + owner->getName() + "': its collider is a sensor, which nothing hits, so "
                    "its On Collision nodes never fire. Use On Trigger Enter and On Trigger Exit");
}

void ScriptingSystem::unregisterInstance(ScriptInstance& instance)
{
    if (m_engine)
    {
        for (uint32_t subId : instance.subscriptions())
        {
            m_engine->getEventBus().unsubscribe(subId);
        }
    }
    instance.clearSubscriptions();
    instance.pendingActions().clear();
    instance.setWaitsBeingTicked(0);
    instance.setSharedBlackboards({});
    instance.setActive(false);
    instance.setRegisteredWith(nullptr);

    for (auto* list : {&m_activeInstances, &m_stoppingInstances})
    {
        list->erase(std::remove(list->begin(), list->end(), &instance), list->end());
    }
}

bool ScriptingSystem::isInstanceActive(const ScriptInstance* instance) const
{
    if (!instance)
    {
        return false;
    }
    // Liveness check: pointer must still be in the active list. An instance
    // leaves it when it is unregistered, which its destructor does too.
    return std::find(m_activeInstances.begin(), m_activeInstances.end(),
                     instance) != m_activeInstances.end();
}

bool ScriptingSystem::isInstanceActive(const ScriptInstance* instance,
                                       uint32_t expectedGeneration) const
{
    if (!isInstanceActive(instance))
    {
        return false;
    }
    // Generation gate: a captured subscription whose underlying instance has
    // since been re-initialized (bumping `m_generation`) is stale — drop it
    // rather than dispatch into a graph that may have changed shape.
    return instance->generation() == expectedGeneration;
}

// ---------------------------------------------------------------------------
// Event node bridge — subscribe graph event nodes to EventBus
// ---------------------------------------------------------------------------

void ScriptingSystem::subscribeEventNodes(ScriptInstance& instance)
{
    if (!m_engine)
    {
        return;
    }

    const ScriptGraph& graph = instance.graph();
    for (const auto& nodeDef : graph.nodes)
    {
        const NodeTypeDescriptor* desc = m_nodeRegistry.findNode(nodeDef.typeName);
        if (!desc || desc->eventTypeName.empty())
        {
            continue;
        }

        SubscriptionId subId = 0;
        const std::string& eventTypeName = desc->eventTypeName;

        if (eventTypeName == "KeyPressedEvent")
        {
            subId = subscribeOneEventNode<KeyPressedEvent>(
                this, &instance, nodeDef.id, "Pressed",
                [](const KeyPressedEvent& e, ScriptNodeInstance& n)
                {
                    static const PinId pinKeyCode = internPin("keyCode");
                    static const PinId pinIsRepeat = internPin("isRepeat");
                    n.outputValues[pinKeyCode] = ScriptValue(static_cast<int32_t>(e.keyCode));
                    n.outputValues[pinIsRepeat] = ScriptValue(e.isRepeat);
                });
        }
        else if (eventTypeName == "KeyReleasedEvent")
        {
            subId = subscribeOneEventNode<KeyReleasedEvent>(
                this, &instance, nodeDef.id, "Released",
                [](const KeyReleasedEvent& e, ScriptNodeInstance& n)
                {
                    static const PinId pinKeyCode = internPin("keyCode");
                    n.outputValues[pinKeyCode] = ScriptValue(static_cast<int32_t>(e.keyCode));
                });
        }
        else if (eventTypeName == "MouseButtonPressedEvent")
        {
            subId = subscribeOneEventNode<MouseButtonPressedEvent>(
                this, &instance, nodeDef.id, "Pressed",
                [](const MouseButtonPressedEvent& e, ScriptNodeInstance& n)
                {
                    static const PinId pinButton = internPin("button");
                    n.outputValues[pinButton] = ScriptValue(static_cast<int32_t>(e.button));
                });
        }
        else if (eventTypeName == "SceneLoadedEvent")
        {
            subId = subscribeOneEventNode<SceneLoadedEvent>(
                this, &instance, nodeDef.id, "Loaded",
                [](const SceneLoadedEvent&, ScriptNodeInstance&) {});
        }
        else if (eventTypeName == "WeatherChangedEvent")
        {
            subId = subscribeOneEventNode<WeatherChangedEvent>(
                this, &instance, nodeDef.id, "Changed",
                [](const WeatherChangedEvent& e, ScriptNodeInstance& n)
                {
                    static const PinId pinTemperature   = internPin("temperature");
                    static const PinId pinHumidity      = internPin("humidity");
                    static const PinId pinPrecipitation = internPin("precipitation");
                    static const PinId pinWindStrength  = internPin("windStrength");
                    n.outputValues[pinTemperature]   = ScriptValue(e.temperature);
                    n.outputValues[pinHumidity]      = ScriptValue(e.humidity);
                    n.outputValues[pinPrecipitation] = ScriptValue(e.precipitation);
                    n.outputValues[pinWindStrength]  = ScriptValue(e.windStrength);
                });
        }
        else if (eventTypeName == "ScriptCustomEvent")
        {
            // OnCustomEvent: filter by name property, expose payload as data.
            // Filter mismatches are reported through the populate lambda's
            // bool return — subscribeFilteredEventNode suppresses the trigger
            // on false (audit M1).
            std::string filterName;
            auto propIt = nodeDef.properties.find("Name");
            if (propIt != nodeDef.properties.end())
            {
                filterName = propIt->second.asString();
            }
            subId = subscribeFilteredEventNode<ScriptCustomEvent>(
                this, &instance, nodeDef.id, "Fired",
                [filterName](const ScriptCustomEvent& e, ScriptNodeInstance& n) -> bool
                {
                    // Empty filter = pass through every event.
                    if (!filterName.empty() && e.name != filterName)
                    {
                        return false;
                    }
                    static const PinId pinName = internPin("name");
                    static const PinId pinPayload = internPin("payload");
                    n.outputValues[pinName] = ScriptValue(e.name);
                    n.outputValues[pinPayload] = e.payload;
                    return true;
                });
        }
        else if (eventTypeName == "EntityDestroyedEvent")
        {
            // OnDestroy: onEntityDestroyed fires the nodes of the scripts on the
            // entity. A graph attached to entity 0 hears every destruction, but
            // not those during an unload, where fireOnDestroyForScene fires it.
            if (instance.entityId() != 0)
            {
                continue;
            }
            subId = subscribeFilteredEventNode<EntityDestroyedEvent>(
                this, &instance, nodeDef.id, "Destroying",
                [this](const EntityDestroyedEvent&, ScriptNodeInstance&) -> bool
                { return !m_unloadingScene; });
        }
        else if (eventTypeName == "CollisionEnterEvent")
        {
            // OnCollisionEnter: fires on a CollisionEvent onset. Filtered to the
            // owning entity's own collisions (a graph attached to entity 0 is a
            // global listener). Enter carries the full geometry; `otherEntity`
            // is the far side of the pair, and `normal` points to it from the
            // owner. AX4 S8.
            const uint32_t ownerEntity = instance.entityId();
            subId = subscribeFilteredEventNode<CollisionEvent>(
                this, &instance, nodeDef.id, "Hit",
                [ownerEntity](const CollisionEvent& e, ScriptNodeInstance& n) -> bool
                {
                    const auto other = otherSideOf(e, ownerEntity, /*isEnter*/ true,
                                                   /*isTrigger*/ false);
                    if (!other) return false;
                    static const PinId pinOther  = internPin("otherEntity");
                    static const PinId pinPoint  = internPin("contactPoint");
                    static const PinId pinNormal = internPin("normal");
                    n.outputValues[pinOther]  = ScriptValue::entityId(*other);
                    n.outputValues[pinPoint]  = ScriptValue(e.point);
                    // The event's normal points from A to B.
                    const bool isOwnerB = ownerEntity != 0 && e.entityB == ownerEntity;
                    n.outputValues[pinNormal] = ScriptValue(isOwnerB ? -e.normal : e.normal);
                    return true;
                });
        }
        else if (eventTypeName == "CollisionExitEvent")
        {
            // OnCollisionExit: fires on contact removal. Jolt gives no body
            // access on removal, so the event carries only the entity pair —
            // point/normal are absent (the pins keep their zero defaults). S8.
            const uint32_t ownerEntity = instance.entityId();
            subId = subscribeFilteredEventNode<CollisionEvent>(
                this, &instance, nodeDef.id, "Separated",
                [ownerEntity](const CollisionEvent& e, ScriptNodeInstance& n) -> bool
                {
                    const auto other = otherSideOf(e, ownerEntity, /*isEnter*/ false,
                                                   /*isTrigger*/ false);
                    if (!other) return false;
                    static const PinId pinOther = internPin("otherEntity");
                    n.outputValues[pinOther] = ScriptValue::entityId(*other);
                    return true;
                });
        }
        else if (eventTypeName == "TriggerEnterEvent" || eventTypeName == "TriggerExitEvent")
        {
            // OnTriggerEnter / OnTriggerExit: a contact with a sensor, which
            // only overlaps. Both the sensor's graph and its visitor's hear it.
            const uint32_t ownerEntity = instance.entityId();
            const bool isEnter = eventTypeName == "TriggerEnterEvent";
            subId = subscribeFilteredEventNode<CollisionEvent>(
                this, &instance, nodeDef.id, isEnter ? "Entered" : "Exited",
                [ownerEntity, isEnter](const CollisionEvent& e, ScriptNodeInstance& n) -> bool
                {
                    const auto other = otherSideOf(e, ownerEntity, isEnter, /*isTrigger*/ true);
                    if (!other) return false;
                    static const PinId pinOther = internPin("otherEntity");
                    n.outputValues[pinOther] = ScriptValue::entityId(*other);
                    return true;
                });
        }
        // Other event types (OnAudioFinished, OnVariableChanged) are registered as descriptors so they appear in
        // the palette but are not wired yet — they require new engine events
        // that do not exist yet.
        else
        {
            // AUDIT.md §M7 / FIXPLAN: warn on unknown eventTypeName so that
            // typos don't silently produce non-firing nodes. The known-not-
            // yet-wired set is explicitly ignored to avoid noise.
            static const std::unordered_set<std::string> kKnownUnwired = {
                "AudioFinishedEvent", "VariableChangedEvent"
            };
            if (kKnownUnwired.count(eventTypeName) == 0)
            {
                Logger::warning(std::string("[ScriptingSystem] No "
                    "subscription branch for eventTypeName '") +
                    eventTypeName + "' on node id " +
                    std::to_string(nodeDef.id) + " (type '" +
                    nodeDef.typeName + "'). Node will never fire — likely "
                    "a typo. See AUDIT.md §M7.");
            }
        }

        if (subId != 0)
        {
            instance.addSubscription(subId);
        }
    }
}

// ---------------------------------------------------------------------------
// Event firing
// ---------------------------------------------------------------------------

void ScriptingSystem::fireEvent(ScriptInstance& instance, uint32_t nodeId)
{
    if (!m_engine)
    {
        return;
    }

    const ChainScope chain(*this, instance);
    ScriptContext ctx(instance, m_nodeRegistry, m_engine, m_chainBudget);
    ctx.executeNode(nodeId);
}

void ScriptingSystem::triggerOutput(ScriptInstance& instance, const ScriptNodeInstance& node,
                                    const std::string& pinName)
{
    const ChainScope chain(*this, instance);
    ScriptContext ctx(instance, m_nodeRegistry, m_engine, m_chainBudget);
    ctx.triggerOutput(node, pinName);
}

// ---------------------------------------------------------------------------
// Per-frame updates
// ---------------------------------------------------------------------------

void ScriptingSystem::tickUpdateNodes(float deltaTime)
{
    if (!m_engine)
    {
        return;
    }

    // A copy: a script may register, unregister or destroy scripts.
    const std::vector<ScriptInstance*> instances = m_activeInstances;
    for (auto* instance : instances)
    {
        if (!isInstanceActive(instance) || !instance->isActive())
        {
            continue;
        }

        // Use the cached OnUpdate node list built at initialize() time. This
        // collapses a per-frame O(nodes) scan into O(OnUpdates) (audit H3).
        const uint32_t generation = instance->generation();
        for (uint32_t nodeId : instance->updateNodes())
        {
            ScriptNodeInstance* nodeInst = instance->getNodeInstance(nodeId);
            if (!nodeInst)
            {
                continue;
            }

            // Set deltaTime as the node's output before triggering
            static const PinId pinDeltaTime = internPin("deltaTime");
            nodeInst->outputValues[pinDeltaTime] = ScriptValue(deltaTime);

            triggerOutput(*instance, *nodeInst, "Tick");
            if (!isInstanceActive(instance, generation))
            {
                break;  // The script ended itself; the node list may be gone.
            }
        }
    }
}

void ScriptingSystem::tickLatentActions(float deltaTime)
{
    if (!m_engine)
    {
        return;
    }

    // A copy: a script may register, unregister or destroy scripts.
    const std::vector<ScriptInstance*> instances = m_activeInstances;
    for (auto* instance : instances)
    {
        if (isInstanceActive(instance) && instance->isActive()
            && !instance->pendingActions().empty())
        {
            tickLatentActionsOf(*instance, deltaTime);
        }
    }
}

void ScriptingSystem::tickLatentActionsOf(ScriptInstance& instance, float deltaTime)
{
    // Taken out of the instance while they run: a callback may schedule more
    // actions, or unregister or destroy the script.
    const uint32_t generation = instance.generation();
    std::vector<PendingLatentAction> waiting = std::move(instance.pendingActions());
    instance.pendingActions().clear();
    instance.setWaitsBeingTicked(waiting.size());

    std::vector<PendingLatentAction> completed;
    std::vector<PendingLatentAction> pending;
    pending.reserve(waiting.size());

    for (auto& action : waiting)
    {
        bool done = false;
        if (action.condition)
        {
            // Condition-based: check each frame
            done = action.condition();
        }
        else if (action.remainingTime >= 0.0f)
        {
            // Time-based: count down
            action.remainingTime -= deltaTime;
            done = action.remainingTime <= 0.0f;
        }

        // Per-frame tick callback (Timeline, MoveTo) — fires with progress
        // [0,1] while the action is still pending. Guard against non-finite
        // inputs that would produce NaN progress.
        if (action.onTick && std::isfinite(action.totalDuration) &&
            action.totalDuration > 0.0f)
        {
            float progress = 1.0f - (action.remainingTime / action.totalDuration);
            if (!std::isfinite(progress)) progress = 0.0f;
            if (progress < 0.0f) progress = 0.0f;
            if (progress > 1.0f) progress = 1.0f;
            action.onTick(progress);
        }

        if (!isInstanceActive(&instance, generation))
        {
            return;  // A callback ended the script, and its waits with it.
        }
        (done ? completed : pending).push_back(std::move(action));
    }

    // What the callbacks scheduled waits behind the rest.
    std::vector<PendingLatentAction>& scheduled = instance.pendingActions();
    std::move(scheduled.begin(), scheduled.end(), std::back_inserter(pending));
    scheduled = std::move(pending);

    // Fire continuations. They may schedule new latent actions, which wait for
    // the next frame.
    size_t left = completed.size();
    instance.setWaitsBeingTicked(left);
    for (const auto& action : completed)
    {
        instance.setWaitsBeingTicked(--left);
        if (const ScriptNodeInstance* nodeInst = instance.getNodeInstance(action.nodeId))
        {
            triggerOutput(instance, *nodeInst, action.outputPin);
            if (!isInstanceActive(&instance, generation))
            {
                return;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Node registration
// ---------------------------------------------------------------------------

void registerAllNodeTypes(NodeTypeRegistry& registry)
{
    registerCoreNodeTypes(registry);
    registerEventNodeTypes(registry);
    registerActionNodeTypes(registry);
    registerPureNodeTypes(registry);
    registerFlowNodeTypes(registry);
    registerLatentNodeTypes(registry);
}

void ScriptingSystem::registerCoreNodes()
{
    registerAllNodeTypes(m_nodeRegistry);
}

} // namespace Vestige
