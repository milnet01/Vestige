// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scripting_system_bridge.cpp
/// @brief Unit tests for the ScriptingSystem event bridge.
#include "scripting/scripting_system.h"
#include "scripting/script_events.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "scripting/script_context.h"
#include "scripting/script_value.h"
#include "scripting/node_type_registry.h"
#include "scripting/core_nodes.h"
#include "scripting/event_nodes.h"
#include "scripting/action_nodes.h"
#include "scripting/latent_nodes.h"
#include "core/engine.h"
#include "core/event.h"
#include "core/system_events.h"
#include "physics/collision_event.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>

using namespace Vestige;

namespace
{

/// Build a CollisionEvent between entity ids a and b for the S8 bridge tests.
CollisionEvent collisionEvent(uint32_t a, uint32_t b, bool isEnter)
{
    CollisionEvent e;
    e.entityA = a;
    e.entityB = b;
    e.isEnter = isEnter;
    e.point = glm::vec3(4.0f, 5.0f, 6.0f);
    e.normal = glm::vec3(0.0f, 1.0f, 0.0f);
    e.approachSpeed = 3.0f;
    e.matA = SurfaceMaterial::Stone;
    e.matB = SurfaceMaterial::Metal;
    return e;
}

}  // namespace

TEST(ScriptingSystemBridge, KeyPressedEventTriggersOnKeyPressedNode)
{
    Engine engine;  // default-constructed: EventBus is usable, other subsystems are not
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    // Build a graph: OnKeyPressed -> PrintToScreen
    ScriptGraph graph;
    graph.name = "BridgeTest";
    uint32_t onKey = graph.addNode("OnKeyPressed");
    uint32_t printer = graph.addNode("PrintToScreen");
    graph.addConnection(onKey, "Pressed", printer, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    // Publish a KeyPressedEvent — the bridge should fire onKey's execute,
    // which triggers the PrintToScreen node.
    KeyPressedEvent evt(42, false);
    engine.getEventBus().publish(evt);

    // The onKey node's keyCode output should be populated by the bridge.
    auto* nodeInst = instance.getNodeInstance(onKey);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_EQ(nodeInst->outputValues[internPin("keyCode")].asInt(), 42);
    EXPECT_FALSE(nodeInst->outputValues[internPin("isRepeat")].asBool());

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, UnregisterCleansUpSubscriptions)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    graph.addNode("OnKeyPressed");
    graph.addNode("OnMouseButton");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    // Should have subscribed to at least two event types
    EXPECT_GE(instance.subscriptions().size(), 2u);

    sys.unregisterInstance(instance);
    EXPECT_EQ(instance.subscriptions().size(), 0u);
    EXPECT_FALSE(instance.isActive());

    sys.shutdown();
}

TEST(ScriptingSystemBridge, PublishEventNodeDeliversToOnCustomEvent)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    // Two graphs: publisher and subscriber
    ScriptGraph pubGraph;
    uint32_t pubNode = pubGraph.addNode("PublishEvent");
    pubGraph.findNode(pubNode)->properties["name"] =
        ScriptValue(std::string("HelloEvent"));
    pubGraph.findNode(pubNode)->properties["payload"] = ScriptValue(7.0f);
    ScriptInstance publisher;
    publisher.initialize(pubGraph, 1);

    ScriptGraph subGraph;
    uint32_t onCustom = subGraph.addNode("OnCustomEvent");
    subGraph.findNode(onCustom)->properties["Name"] =
        ScriptValue(std::string("HelloEvent"));
    ScriptInstance subscriber;
    subscriber.initialize(subGraph, 2);

    sys.registerInstance(publisher);
    sys.registerInstance(subscriber);

    // Fire the publisher's PublishEvent node manually
    sys.fireEvent(publisher, pubNode);

    // The subscriber's OnCustomEvent node should have been populated
    auto* subNode = subscriber.getNodeInstance(onCustom);
    ASSERT_NE(subNode, nullptr);
    EXPECT_EQ(subNode->outputValues[internPin("name")].asString(), "HelloEvent");
    EXPECT_FLOAT_EQ(subNode->outputValues[internPin("payload")].asFloat(), 7.0f);

    sys.unregisterInstance(publisher);
    sys.unregisterInstance(subscriber);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, LatentActionOnTickFiresDuringTickLatentActions)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t tlId = graph.addNode("Timeline");
    graph.findNode(tlId)->properties["Duration"] = ScriptValue(1.0f);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    // Manually fire the Timeline's execute to schedule the latent action
    sys.fireEvent(instance, tlId);
    ASSERT_EQ(instance.pendingActions().size(), 1u);

    // Simulate half a second elapsing — onTick should have set Alpha ~0.5
    sys.update(0.5f);
    auto* nodeInst = instance.getNodeInstance(tlId);
    ASSERT_NE(nodeInst, nullptr);
    float alpha = nodeInst->outputValues[internPin("Alpha")].asFloat();
    EXPECT_GE(alpha, 0.45f);
    EXPECT_LE(alpha, 0.55f);

    // Finish the timeline
    sys.update(0.6f);
    EXPECT_EQ(instance.pendingActions().size(), 0u);

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, CustomEventReEntrancyHitsDepthLimit)
{
    // One OnCustomEvent wired to a PublishEvent that re-publishes the same
    // event type. Without the depth guard this would recurse forever.
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onEvt = graph.addNode("OnCustomEvent");
    graph.findNode(onEvt)->properties["Name"] =
        ScriptValue(std::string("loop"));
    uint32_t pub = graph.addNode("PublishEvent");
    graph.findNode(pub)->properties["name"] =
        ScriptValue(std::string("loop"));
    graph.addConnection(onEvt, "Fired", pub, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    ScriptCustomEvent evt("loop", ScriptValue(1.0f));
    // Should complete without stack overflow thanks to the node-count /
    // call-depth limits in ScriptContext.
    engine.getEventBus().publish(evt);

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, OnCustomEventFilterMismatchDoesNotFire)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onEvt = graph.addNode("OnCustomEvent");
    graph.findNode(onEvt)->properties["Name"] =
        ScriptValue(std::string("expected"));
    uint32_t sink = graph.addNode("PrintToScreen");
    graph.addConnection(onEvt, "Fired", sink, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    // Publish an event whose name does NOT match the filter.
    ScriptCustomEvent evt("different", ScriptValue(0.0f));
    engine.getEventBus().publish(evt);

    // The OnCustomEvent node's `name` output should NOT have been populated,
    // because the filter rejected the event upstream.
    auto* nodeInst = instance.getNodeInstance(onEvt);
    ASSERT_NE(nodeInst, nullptr);
    auto it = nodeInst->outputValues.find(internPin("name"));
    EXPECT_TRUE(it == nodeInst->outputValues.end())
        << "name output should be absent on filter mismatch";

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, KeyReleasedEventPopulatesOutputs)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onKey = graph.addNode("OnKeyReleased");
    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    KeyReleasedEvent evt(101);
    engine.getEventBus().publish(evt);

    auto* nodeInst = instance.getNodeInstance(onKey);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_EQ(nodeInst->outputValues[internPin("keyCode")].asInt(), 101);

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, MouseButtonEventPopulatesOutputs)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onMouse = graph.addNode("OnMouseButton");
    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    MouseButtonPressedEvent evt(2);
    engine.getEventBus().publish(evt);

    auto* nodeInst = instance.getNodeInstance(onMouse);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_EQ(nodeInst->outputValues[internPin("button")].asInt(), 2);

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, IsInstanceActiveReflectsRegistration)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    graph.addNode("OnKeyPressed");
    ScriptInstance instance;
    instance.initialize(graph, 1);

    EXPECT_FALSE(sys.isInstanceActive(&instance));
    sys.registerInstance(instance);
    EXPECT_TRUE(sys.isInstanceActive(&instance));
    sys.unregisterInstance(instance);
    EXPECT_FALSE(sys.isInstanceActive(&instance));
    EXPECT_FALSE(sys.isInstanceActive(nullptr));

    sys.shutdown();
}

// Phase 10.9 Sc6: liveness must include a generation-tag check, not just
// pointer identity. ScriptInstance::initialize bumps `m_generation`; an
// EventBus subscription captured under generation N must drop dispatches
// after the instance has been re-initialized to generation N+1.
TEST(ScriptingSystemBridge, IsInstanceActiveGenerationGate_Sc6)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    graph.addNode("OnKeyPressed");
    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    const uint32_t gen0 = instance.generation();
    EXPECT_TRUE(sys.isInstanceActive(&instance, gen0));

    // Re-initialize bumps the generation. The captured gen0 must now
    // fail the gate while the up-to-date generation passes.
    instance.initialize(graph, 1);
    EXPECT_NE(gen0, instance.generation());
    EXPECT_FALSE(sys.isInstanceActive(&instance, gen0))
        << "stale-generation subscription must be gated out (ABA hazard)";
    EXPECT_TRUE(sys.isInstanceActive(&instance, instance.generation()));

    // nullptr fails regardless of expected generation.
    EXPECT_FALSE(sys.isInstanceActive(nullptr, 0));
    EXPECT_FALSE(sys.isInstanceActive(nullptr, gen0));

    sys.unregisterInstance(instance);
    sys.shutdown();
}

// --- AX4 S8: OnCollisionEnter / OnCollisionExit wire-up --------------------

TEST(ScriptingSystemBridge, CollisionEnterPopulatesOtherEntityPointAndNormal)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onHit = graph.addNode("OnCollisionEnter");
    ScriptInstance instance;
    instance.initialize(graph, /*entityId*/ 1);   // owner = entity 1
    sys.registerInstance(instance);

    // Entity 1 (owner) strikes entity 2 — the node's `otherEntity` is 2.
    engine.getEventBus().publish(collisionEvent(1, 2, /*isEnter*/ true));

    auto* nodeInst = instance.getNodeInstance(onHit);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_EQ(nodeInst->outputValues[internPin("otherEntity")].asEntityId(), 2u);
    EXPECT_EQ(nodeInst->outputValues[internPin("contactPoint")].asVec3(),
              glm::vec3(4.0f, 5.0f, 6.0f));
    EXPECT_EQ(nodeInst->outputValues[internPin("normal")].asVec3(),
              glm::vec3(0.0f, 1.0f, 0.0f));

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, CollisionExitPopulatesOtherEntityWhenOwnerIsBodyB)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onSep = graph.addNode("OnCollisionExit");
    ScriptInstance instance;
    instance.initialize(graph, /*entityId*/ 1);
    sys.registerInstance(instance);

    // Owner is the *B* side of the pair here — otherEntity must still resolve
    // to the far body (2), exercising the ternary's other branch.
    engine.getEventBus().publish(collisionEvent(2, 1, /*isEnter*/ false));

    auto* nodeInst = instance.getNodeInstance(onSep);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_EQ(nodeInst->outputValues[internPin("otherEntity")].asEntityId(), 2u);

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, CollisionEnterNodeIgnoresExitEvent)
{
    // An OnCollisionEnter node must not fire on an Exit event (phase filter);
    // its outputs stay unpopulated.
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onHit = graph.addNode("OnCollisionEnter");
    ScriptInstance instance;
    instance.initialize(graph, /*entityId*/ 1);
    sys.registerInstance(instance);

    engine.getEventBus().publish(collisionEvent(1, 2, /*isEnter*/ false));

    auto* nodeInst = instance.getNodeInstance(onHit);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_TRUE(nodeInst->outputValues.find(internPin("otherEntity"))
                == nodeInst->outputValues.end())
        << "Enter node must not populate outputs from an Exit event";

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, CollisionForUninvolvedEntityDoesNotFire)
{
    // A collision between two other entities must not reach an entity-scoped
    // graph (owner-entity filter, mirroring OnDestroy).
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t onHit = graph.addNode("OnCollisionEnter");
    ScriptInstance instance;
    instance.initialize(graph, /*entityId*/ 1);
    sys.registerInstance(instance);

    engine.getEventBus().publish(collisionEvent(5, 6, /*isEnter*/ true));

    auto* nodeInst = instance.getNodeInstance(onHit);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_TRUE(nodeInst->outputValues.find(internPin("otherEntity"))
                == nodeInst->outputValues.end())
        << "a collision not involving the owner must not fire the node";

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, TimelineHandlesRemainingTimeNaNGracefully)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    uint32_t tlId = graph.addNode("Timeline");
    graph.findNode(tlId)->properties["Duration"] = ScriptValue(1.0f);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    sys.fireEvent(instance, tlId);
    ASSERT_EQ(instance.pendingActions().size(), 1u);

    // Inject NaN into remainingTime — ticker should not crash or emit NaN.
    instance.pendingActions()[0].remainingTime =
        std::numeric_limits<float>::quiet_NaN();
    sys.update(0.1f);

    auto* nodeInst = instance.getNodeInstance(tlId);
    ASSERT_NE(nodeInst, nullptr);
    float alpha = nodeInst->outputValues[internPin("Alpha")].asFloat();
    EXPECT_TRUE(std::isfinite(alpha));

    sys.unregisterInstance(instance);
    sys.shutdown();
}

TEST(ScriptingSystemBridge, OnTickThatSchedulesActionsDoesNotInvalidateTheRunningAction)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    ScriptInstance instance;
    instance.initialize(graph, 1);
    sys.registerInstance(instance);

    // One action whose per-frame callback schedules many more, which forces
    // the pending vector to reallocate while the first action is running.
    PendingLatentAction first;
    first.nodeId = 0;
    first.remainingTime = 1.0f;
    first.totalDuration = 1.0f;
    first.onTick = [&instance](float)
    {
        for (int i = 0; i < 64; ++i)
        {
            PendingLatentAction extra;
            extra.nodeId = 0;
            extra.remainingTime = 5.0f;
            extra.totalDuration = 5.0f;
            instance.pendingActions().push_back(extra);
        }
    };
    instance.pendingActions().push_back(first);

    sys.update(0.1f);

    // The original action is still pending, and so are the 64 new ones.
    EXPECT_EQ(instance.pendingActions().size(), 65u);

    sys.unregisterInstance(instance);
    sys.shutdown();
}

// 3D_E-0874 — shutdown() dropped the instances but left their handlers on
// the EventBus, each holding a pointer to the system. Only onSceneUnload
// removed them, so a publish after the system was destroyed called into it.
TEST(ScriptingSystemBridge, ShutdownRemovesEventBusHandlers_0874)
{
    Engine engine;
    const size_t before = engine.getEventBus().getListenerCount();
    {
        ScriptingSystem sys;
        ASSERT_TRUE(sys.initialize(engine));

        ScriptGraph graph;
        graph.name = "ShutdownTest";
        graph.addNode("OnKeyPressed");
        ScriptInstance instance;
        instance.initialize(graph, 1);
        sys.registerInstance(instance);
        ASSERT_GT(engine.getEventBus().getListenerCount(), before);

        sys.shutdown();
        EXPECT_TRUE(instance.subscriptions().empty());
    }
    EXPECT_EQ(engine.getEventBus().getListenerCount(), before)
        << "a handler outlived the system it points at";
}

// --- An entity that is not there is no entity (3D_E-1540) -------------------

namespace
{

/// Runs a graph on an entity called "Owner" and tells whether it is still in
/// the scene afterwards. @a wire adds the nodes; @a run fires the graph.
bool ownerSurvives(const std::function<void(ScriptGraph&)>& wire,
                   const std::function<void(Engine&, uint32_t owner)>& run)
{
    Engine engine;
    engine.getSceneManager().createScene("s");
    engine.getSceneManager().setActiveScene("s");
    Scene& scene = *engine.getSceneManager().getActiveScene();
    const uint32_t owner = scene.createEntity("Owner")->getId();

    ScriptingSystem sys;
    EXPECT_TRUE(sys.initialize(engine));
    ScriptGraph graph;
    wire(graph);
    ScriptInstance instance;
    instance.initialize(graph, owner);
    sys.registerInstance(instance);
    run(engine, owner);
    sys.unregisterInstance(instance);
    sys.shutdown();
    return scene.findEntityById(owner) != nullptr;
}

void pressKey(Engine& engine, uint32_t /*owner*/)
{
    engine.getEventBus().publish(KeyPressedEvent(42, false));
}

}  // namespace

TEST(ScriptingSystemBridge, DestroyingAnEntityThatWasNotFoundLeavesTheOwner)
{
    EXPECT_TRUE(ownerSurvives(
        [](ScriptGraph& graph)
        {
            const uint32_t key = graph.addNode("OnKeyPressed");
            const uint32_t find = graph.addNode("FindEntityByName");
            graph.findNode(find)->properties["name"] = ScriptValue(std::string("NoSuchEnemy"));
            const uint32_t destroy = graph.addNode("DestroyEntity");
            graph.addConnection(key, "Pressed", destroy, "Exec");
            graph.addConnection(find, "entity", destroy, "entity");
        },
        pressKey));
}

TEST(ScriptingSystemBridge, DestroyingAnUnsetVariableLeavesTheOwner)
{
    EXPECT_TRUE(ownerSurvives(
        [](ScriptGraph& graph)
        {
            const uint32_t key = graph.addNode("OnKeyPressed");
            const uint32_t get = graph.addNode("GetVariable");
            graph.findNode(get)->properties["Name"] = ScriptValue(std::string("target"));
            const uint32_t destroy = graph.addNode("DestroyEntity");
            graph.addConnection(key, "Pressed", destroy, "Exec");
            graph.addConnection(get, "Value", destroy, "entity");
        },
        pressKey));
}

// Terrain and other bodies with no entity hit with id 0.
TEST(ScriptingSystemBridge, DestroyingWhatIsNoEntityOnAHitLeavesTheOwner)
{
    EXPECT_TRUE(ownerSurvives(
        [](ScriptGraph& graph)
        {
            const uint32_t hit = graph.addNode("OnCollisionEnter");
            const uint32_t destroy = graph.addNode("DestroyEntity");
            graph.addConnection(hit, "Hit", destroy, "Exec");
            graph.addConnection(hit, "otherEntity", destroy, "entity");
        },
        [](Engine& engine, uint32_t owner)
        { engine.getEventBus().publish(collisionEvent(owner, 0, /*isEnter*/ true)); }));
}

TEST(ScriptingSystemBridge, AnUnconnectedEntityPinStillMeansTheOwner)
{
    EXPECT_FALSE(ownerSurvives(
        [](ScriptGraph& graph)
        {
            const uint32_t key = graph.addNode("OnKeyPressed");
            const uint32_t destroy = graph.addNode("DestroyEntity");
            graph.addConnection(key, "Pressed", destroy, "Exec");
        },
        pressKey));
}

// --- On Destroy (3D_E-1084) -------------------------------------------------

namespace
{

/// A scene with an entity "Owner", whose script publishes the custom event
/// "gone" from On Destroy; `gone` counts them.
struct OnDestroyRig
{
    Engine engine;
    Scene* scene = nullptr;
    uint32_t owner = 0;
    ScriptingSystem sys;
    ScriptGraph graph;
    uint32_t publishNode = 0;
    ScriptInstance instance;
    int gone = 0;

    OnDestroyRig()
    {
        engine.getSceneManager().attachEventBus(engine.getEventBus());
        engine.getSceneManager().createScene("s");
        engine.getSceneManager().setActiveScene("s");
        scene = engine.getSceneManager().getActiveScene();
        owner = scene->createEntity("Owner")->getId();
        engine.getEventBus().subscribe<ScriptCustomEvent>(
            [this](const ScriptCustomEvent& e) { gone += e.name == "gone" ? 1 : 0; });

        EXPECT_TRUE(sys.initialize(engine));
        const uint32_t onDestroy = graph.addNode("OnDestroy");
        publishNode = graph.addNode("PublishEvent");
        graph.findNode(publishNode)->properties["name"] = ScriptValue(std::string("gone"));
        graph.addConnection(onDestroy, "Destroying", publishNode, "Exec");
    }

    void start(uint32_t entityId)
    {
        instance.initialize(graph, entityId);
        sys.registerInstance(instance);
    }

    ~OnDestroyRig()
    {
        sys.unregisterInstance(instance);
        sys.shutdown();
    }
};

}  // namespace

TEST(ScriptingSystemBridge, OnDestroyFiresWhileItsEntityIsStillThere_1084)
{
    OnDestroyRig rig;
    rig.start(rig.owner);
    bool ownerFound = false;
    rig.engine.getEventBus().subscribe<EntityDestroyedEvent>(
        [&](const EntityDestroyedEvent& e)
        { ownerFound = rig.scene->findEntityById(e.entityId) != nullptr; });

    const uint32_t other = rig.scene->createEntity("Other")->getId();
    rig.scene->removeEntity(other);
    EXPECT_EQ(rig.gone, 0) << "fired for another entity";

    rig.scene->removeEntity(rig.owner);
    EXPECT_EQ(rig.gone, 1);
    EXPECT_TRUE(ownerFound);
    EXPECT_EQ(rig.scene->findEntityById(rig.owner), nullptr);
}

TEST(ScriptingSystemBridge, OnDestroyFiresOnceForARemovalAskedForDuringAnUpdate_1084)
{
    OnDestroyRig rig;
    rig.start(rig.owner);
    {
        Scene::ScopedUpdate update(*rig.scene);
        rig.scene->removeEntity(rig.owner);
        rig.scene->removeEntity(rig.owner);
        EXPECT_EQ(rig.gone, 0);
    }
    EXPECT_EQ(rig.gone, 1);
}

TEST(ScriptingSystemBridge, OnDestroyFiresForAChildOfTheRemovedEntity_1084)
{
    OnDestroyRig rig;
    Entity* child = rig.scene->findEntityById(rig.owner)->addChild(
        std::make_unique<Entity>("Child"));
    rig.scene->registerEntityRecursive(child);
    rig.start(child->getId());

    rig.scene->removeEntity(rig.owner);
    EXPECT_EQ(rig.gone, 1);
}

// An On Destroy that destroys its own entity must not start over, and one that
// destroys another must not free it under the code doing the first removal.
TEST(ScriptingSystemBridge, OnDestroyMayDestroyEntitiesItself_1084)
{
    OnDestroyRig rig;
    const uint32_t other = rig.scene->createEntity("Other")->getId();
    const uint32_t destroySelf = rig.graph.addNode("DestroyEntity");
    const uint32_t destroyOther = rig.graph.addNode("DestroyEntity");
    rig.graph.findNode(destroyOther)->properties["entity"] = ScriptValue::entityId(other);
    rig.graph.addConnection(rig.publishNode, "Then", destroySelf, "Exec");
    rig.graph.addConnection(destroySelf, "Then", destroyOther, "Exec");
    rig.start(rig.owner);

    rig.scene->removeEntity(rig.owner);
    EXPECT_EQ(rig.gone, 1);
    EXPECT_EQ(rig.scene->findEntityById(rig.owner), nullptr);
    EXPECT_NE(rig.scene->findEntityById(other), nullptr);

    rig.scene->update(0.0f);
    EXPECT_EQ(rig.scene->findEntityById(other), nullptr);
    EXPECT_EQ(rig.gone, 1);
}

TEST(ScriptingSystemBridge, OnDestroyFiresOnceWhenTheSceneIsUnloaded_1084)
{
    OnDestroyRig rig;
    const uint32_t destroySelf = rig.graph.addNode("DestroyEntity");
    rig.graph.addConnection(rig.publishNode, "Then", destroySelf, "Exec");
    rig.start(rig.owner);

    rig.sys.onSceneUnload(*rig.scene);
    EXPECT_EQ(rig.gone, 1);
    EXPECT_FALSE(rig.instance.isActive());
}

TEST(ScriptingSystemBridge, OnDestroyDoesNotFireAgainAtUnloadForAnEntityAlreadyGone_1084)
{
    OnDestroyRig rig;
    rig.start(rig.owner);
    rig.scene->removeEntity(rig.owner);
    rig.sys.onSceneUnload(*rig.scene);
    EXPECT_EQ(rig.gone, 1);
}

// --- Light nodes (3D_E-1541, 3D_E-1547) -------------------------------------

namespace
{

/// An entity with one light, and a script that can set its colour and
/// intensity.
template <typename LightT>
struct LightRig
{
    Engine engine;
    LightT* component = nullptr;
    ScriptingSystem sys;
    ScriptGraph graph;
    uint32_t colorNode = 0;
    uint32_t intensityNode = 0;
    ScriptInstance instance;

    LightRig()
    {
        engine.getSceneManager().createScene("s");
        engine.getSceneManager().setActiveScene("s");
        Entity* lamp = engine.getSceneManager().getActiveScene()->createEntity("Lamp");
        component = lamp->addComponent<LightT>();
        EXPECT_TRUE(sys.initialize(engine));
        colorNode = graph.addNode("SetLightColor");
        intensityNode = graph.addNode("SetLightIntensity");
        instance.initialize(graph, lamp->getId());
        sys.registerInstance(instance);
    }

    ~LightRig() { sys.shutdown(); }

    void setColor(const glm::vec3& color)
    {
        instance.getNodeInstance(colorNode)->properties["color"] =
            ScriptValue(glm::vec4(color, 1.0f));
        sys.fireEvent(instance, colorNode);
    }

    void setIntensity(float intensity)
    {
        instance.getNodeInstance(intensityNode)->properties["intensity"] = ScriptValue(intensity);
        sys.fireEvent(instance, intensityNode);
    }

    void expectLight(const glm::vec3& color, float brightness) const
    {
        const glm::vec3 expected = glm::normalize(color) * brightness;
        EXPECT_LT(glm::distance(component->light.diffuse, expected), 1e-3f)
            << "brightness " << glm::length(component->light.diffuse);
        EXPECT_EQ(component->light.specular, component->light.diffuse);
    }
};

const glm::vec3 WHITE_LIGHT(1.0f);
const glm::vec3 AMBER_LIGHT(1.0f, 0.75f, 0.0f);

template <typename LightT>
void colorKeepsBrightness()
{
    LightRig<LightT> rig;
    rig.component->light.diffuse = glm::vec3(0.0f, 0.0f, 2.0f);
    for (int i = 0; i < 100; ++i)
    {
        rig.setColor(WHITE_LIGHT);
    }
    rig.expectLight(WHITE_LIGHT, 2.0f);

    rig.setColor(glm::vec3(0.0f));
    EXPECT_EQ(rig.component->light.diffuse, glm::vec3(0.0f));
    rig.setColor(AMBER_LIGHT);
    rig.expectLight(AMBER_LIGHT, 2.0f);
}

template <typename LightT>
void intensityKeepsColor()
{
    LightRig<LightT> rig;
    rig.component->light.diffuse = AMBER_LIGHT;
    rig.setIntensity(0.0f);
    EXPECT_EQ(rig.component->light.diffuse, glm::vec3(0.0f));
    rig.setIntensity(1.0f);
    rig.expectLight(AMBER_LIGHT, 1.0f);
}

}  // namespace

TEST(ScriptingSystemBridge, SettingALightsColorKeepsItsBrightness_1541)
{
    colorKeepsBrightness<PointLightComponent>();
    colorKeepsBrightness<SpotLightComponent>();
    colorKeepsBrightness<DirectionalLightComponent>();
}

TEST(ScriptingSystemBridge, ALightSwitchedOffAndOnKeepsItsColor_1547)
{
    intensityKeepsColor<PointLightComponent>();
    intensityKeepsColor<SpotLightComponent>();
    intensityKeepsColor<DirectionalLightComponent>();
}
