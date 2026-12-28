// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics2d_system.cpp
/// @brief Unit tests for Physics2DSystem + RigidBody2DComponent +
/// Collider2DComponent (Phase 9F-2).
///
/// Each test spins up a standalone PhysicsWorld, injects it into the
/// system via `setPhysicsWorldForTesting`, builds a handful of entities
/// with 2D rigid bodies + colliders, and validates the resulting Jolt
/// simulation behaves 2D (Z locked, planar motion, gravity falls).
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "editor/commands/delete_entity_command.h"
#include "physics/collision_event.h"
#include "physics/ground_probe.h"
#include "physics/physics_layers.h"
#include "physics/physics_world.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/physics2d_system.h"

#include <gtest/gtest.h>

#include <Jolt/Physics/Body/AllowedDOFs.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

namespace
{

struct PhysicsFixture
{
    PhysicsWorld world;
    Physics2DSystem system;

    PhysicsFixture()
    {
        world.initialize();
        system.setPhysicsWorldForTesting(&world);
    }

    ~PhysicsFixture()
    {
        world.shutdown();
    }

    void step(float dt = 1.0f / 60.0f, int substeps = 1)
    {
        for (int i = 0; i < substeps; ++i)
        {
            world.update(dt);
        }
    }
};

std::unique_ptr<Entity> makeDynamic(const glm::vec2& pos,
                                    ColliderShape2D shape = ColliderShape2D::Box)
{
    auto e = std::make_unique<Entity>("Dynamic");
    e->transform.position = glm::vec3(pos, 0.0f);
    auto* rb = e->addComponent<RigidBody2DComponent>();
    rb->type = BodyType2D::Dynamic;
    rb->mass = 1.0f;
    auto* cc = e->addComponent<Collider2DComponent>();
    cc->shape = shape;
    cc->halfExtents = glm::vec2(0.5f);
    cc->radius = 0.5f;
    return e;
}

std::unique_ptr<Entity> makeStaticFloor(const glm::vec2& pos, const glm::vec2& half)
{
    auto e = std::make_unique<Entity>("Floor");
    e->transform.position = glm::vec3(pos, 0.0f);
    auto* rb = e->addComponent<RigidBody2DComponent>();
    rb->type = BodyType2D::Static;
    auto* cc = e->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::Box;
    cc->halfExtents = half;
    return e;
}

} // namespace

TEST(Physics2DSystem, InitializeWithSharedWorld)
{
    PhysicsFixture fx;
    EXPECT_TRUE(fx.system.isInitialized());
    EXPECT_EQ(fx.system.liveBodyCount(), 0u);
}

TEST(Physics2DSystem, CreatesDynamicBody)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 10.0f});
    const auto id = fx.system.ensureBody(*e);
    EXPECT_FALSE(id.IsInvalid());
    EXPECT_EQ(fx.system.liveBodyCount(), 1u);

    auto* rb = e->getComponent<RigidBody2DComponent>();
    ASSERT_NE(rb, nullptr);
    EXPECT_FALSE(rb->bodyId.IsInvalid());
    EXPECT_EQ(rb->bodyId, id);
}

TEST(Physics2DSystem, EnsureBodyIsIdempotent)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 0.0f});
    const auto id1 = fx.system.ensureBody(*e);
    const auto id2 = fx.system.ensureBody(*e);
    EXPECT_EQ(id1, id2);
    EXPECT_EQ(fx.system.liveBodyCount(), 1u);
}

TEST(Physics2DSystem, GravityFallsDynamicBody)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 10.0f});
    fx.system.ensureBody(*e);

    // Step 1 second at 60 Hz. Free-fall: y = 0.5 * g * t^2 (g ≈ 9.81).
    // Jolt's default gravity vector is (0, -9.81, 0).
    for (int i = 0; i < 60; ++i) { fx.step(1.0f / 60.0f); }

    auto v = fx.system.getLinearVelocity(*e);
    EXPECT_LE(v.y, -9.0f);       // fell a full g for ~1s
    EXPECT_GE(v.y, -10.5f);      // within tolerance
    EXPECT_NEAR(v.x, 0.0f, 0.01f);
}

TEST(Physics2DSystem, Plane2DLocksZTranslation)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 10.0f});
    fx.system.ensureBody(*e);

    // Add a Z impulse — the Plane2D DOF lock should absorb it.
    auto* rb = e->getComponent<RigidBody2DComponent>();
    fx.world.applyImpulse(rb->bodyId, glm::vec3(0.0f, 0.0f, 50.0f));
    for (int i = 0; i < 60; ++i) { fx.step(1.0f / 60.0f); }

    auto pos = fx.world.getBodyPosition(rb->bodyId);
    EXPECT_NEAR(pos.z, 0.0f, 0.01f) << "Plane2D DOF did not lock Z translation";
}

TEST(Physics2DSystem, DynamicRestsOnStaticFloor)
{
    PhysicsFixture fx;
    auto floor = makeStaticFloor({0.0f, -1.0f}, {5.0f, 0.5f});
    auto ball  = makeDynamic({0.0f, 3.0f}, ColliderShape2D::Circle);

    fx.system.ensureBody(*floor);
    fx.system.ensureBody(*ball);

    for (int i = 0; i < 120; ++i) { fx.step(1.0f / 60.0f); }

    const auto* rb = ball->getComponent<RigidBody2DComponent>();
    auto pos = fx.world.getBodyPosition(rb->bodyId);
    // Ball should have settled above the floor (y > -0.5 - radius approx).
    EXPECT_GT(pos.y, -1.0f);
    EXPECT_LT(pos.y, 3.0f);
    // And nearly stationary.
    auto v = fx.system.getLinearVelocity(*ball);
    EXPECT_LT(std::abs(v.y), 1.5f);
}

TEST(Physics2DSystem, ApplyImpulseMovesInXY)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 0.0f});
    auto* rb = e->getComponent<RigidBody2DComponent>();
    rb->gravityScale = 0.0f;  // Float in space — easier to isolate impulse.
    fx.system.ensureBody(*e);

    fx.system.applyImpulse(*e, glm::vec2(5.0f, 0.0f));
    fx.step(1.0f / 60.0f, 5);
    auto v = fx.system.getLinearVelocity(*e);
    EXPECT_GT(v.x, 3.0f);
    EXPECT_NEAR(v.y, 0.0f, 0.1f);
}

TEST(Physics2DSystem, SetLinearVelocityPicksUp)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 0.0f});
    auto* rb = e->getComponent<RigidBody2DComponent>();
    rb->gravityScale = 0.0f;
    fx.system.ensureBody(*e);

    fx.system.setLinearVelocity(*e, glm::vec2(2.0f, -1.0f));
    fx.step(1.0f / 60.0f);
    auto v = fx.system.getLinearVelocity(*e);
    EXPECT_NEAR(v.x, 2.0f, 0.05f);
    EXPECT_NEAR(v.y, -1.0f, 0.05f);
}

TEST(Physics2DSystem, RemoveBodyCleansUp)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 0.0f});
    const auto id = fx.system.ensureBody(*e);
    ASSERT_FALSE(id.IsInvalid());

    fx.system.removeBody(*e);
    EXPECT_EQ(fx.system.liveBodyCount(), 0u);
    const auto* rb = e->getComponent<RigidBody2DComponent>();
    EXPECT_TRUE(rb->bodyId.IsInvalid());

    // Double-remove is safe.
    fx.system.removeBody(*e);
    EXPECT_EQ(fx.system.liveBodyCount(), 0u);
}

TEST(Physics2DSystem, PolygonShapeAccepted)
{
    PhysicsFixture fx;
    auto e = std::make_unique<Entity>("Poly");
    e->transform.position = glm::vec3(0, 5, 0);
    auto* rb = e->addComponent<RigidBody2DComponent>();
    rb->type = BodyType2D::Dynamic;
    auto* cc = e->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::Polygon;
    cc->vertices = {
        {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}
    };
    EXPECT_FALSE(fx.system.ensureBody(*e).IsInvalid());
}

TEST(Physics2DSystem, DegeneratePolygonRejected)
{
    PhysicsFixture fx;
    auto e = std::make_unique<Entity>("BadPoly");
    e->addComponent<RigidBody2DComponent>();
    auto* cc = e->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::Polygon;
    cc->vertices = {{0, 0}, {1, 0}};  // only 2 vertices — not a polygon
    const auto id = fx.system.ensureBody(*e);
    EXPECT_TRUE(id.IsInvalid());
    EXPECT_EQ(fx.system.liveBodyCount(), 0u);
}

TEST(Physics2DSystem, EdgeChainAcceptedAsStatic)
{
    PhysicsFixture fx;
    auto e = std::make_unique<Entity>("EdgeChain");
    auto* rb = e->addComponent<RigidBody2DComponent>();
    rb->type = BodyType2D::Static;
    auto* cc = e->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::EdgeChain;
    cc->vertices = {{-5, 0}, {0, 1}, {5, 0}};
    EXPECT_FALSE(fx.system.ensureBody(*e).IsInvalid());
}

TEST(Physics2DSystem, FixedRotationDisablesZRotation)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 10.0f});
    auto* rb = e->getComponent<RigidBody2DComponent>();
    rb->fixedRotation = true;
    fx.system.ensureBody(*e);

    // Apply an angular impulse (world.applyImpulse doesn't do torque —
    // use body interface directly).
    auto& bi = fx.world.getBodyInterface();
    bi.AddAngularImpulse(rb->bodyId, JPH::Vec3(0.0f, 0.0f, 10.0f));

    for (int i = 0; i < 30; ++i) { fx.step(1.0f / 60.0f); }
    auto rot = fx.world.getBodyRotation(rb->bodyId);
    const float angle = std::acos(std::max(-1.0f, std::min(1.0f, rot.w))) * 2.0f;
    EXPECT_LT(angle, 0.05f) << "Fixed-rotation body rotated despite lock";
}

TEST(Physics2DSystem, SensorDoesNotResolveContact)
{
    PhysicsFixture fx;
    auto floor = makeStaticFloor({0.0f, -1.0f}, {5.0f, 0.5f});
    auto ball  = makeDynamic({0.0f, 3.0f}, ColliderShape2D::Circle);
    auto* cc = ball->getComponent<Collider2DComponent>();
    cc->isSensor = true;
    cc->radius = 0.5f;

    fx.system.ensureBody(*floor);
    fx.system.ensureBody(*ball);

    // Sensors still fall under gravity but pass through geometry.
    for (int i = 0; i < 120; ++i) { fx.step(1.0f / 60.0f); }
    const auto* rb = ball->getComponent<RigidBody2DComponent>();
    auto pos = fx.world.getBodyPosition(rb->bodyId);
    EXPECT_LT(pos.y, -1.0f) << "Sensor did not pass through static floor";
}

TEST(Physics2DSystem, UpdateWithoutSceneIsNoop)
{
    // Honest scope: without an Engine-driven Scene, `update()` early-
    // returns without invoking the velocity-cache pass — this test pins
    // only the no-scene safe-no-op contract. The actual velocity-cache
    // write-back is exercised by integration tests with a live Engine.
    PhysicsFixture fx;
    fx.system.update(0.016f);
    SUCCEED();
}

// 3D_E-0730 INV-6: a scene filled inside a Replacement gets its 2D bodies from
// the loaded event, and the next replacement removes them. The registry's half
// of the path is INV-5's; here two handlers stand in for it, because
// Physics2DSystem::initialize needs a constructed Engine.
TEST(Physics2DSystem, SceneEventsCreateAndRemoveBodies_INV6)
{
    PhysicsFixture fx;
    Scene scene("Physics2DScene");
    EventBus bus;
    scene.attachEventBus(&bus);
    bus.subscribe<SceneLoadedEvent>([&fx](const SceneLoadedEvent& e)
    {
        fx.system.onSceneLoad(*e.scene);
    });
    bus.subscribe<SceneUnloadedEvent>([&fx](const SceneUnloadedEvent& e)
    {
        fx.system.onSceneUnload(*e.scene);
    });

    {
        Scene::Replacement replacement(scene);
        Entity* e = scene.createEntity("Box");
        e->transform.position = glm::vec3(0.0f, 10.0f, 0.0f);
        e->addComponent<RigidBody2DComponent>()->type = BodyType2D::Dynamic;
        e->addComponent<Collider2DComponent>()->shape = ColliderShape2D::Box;
    }
    EXPECT_EQ(fx.system.liveBodyCount(), 1u);

    {
        Scene::Replacement replacement(scene);
    }
    EXPECT_EQ(fx.system.liveBodyCount(), 0u);
}

// 3D_E-0874: the circle collider was a cylinder left standing along Y, so in
// the XY plane it was a rectangle one zThickness tall, not a disc.
TEST(Physics2DSystem, CircleColliderIsRoundInTheXYPlane)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 0.0f}, ColliderShape2D::Circle);
    const auto id = fx.system.ensureBody(*e);
    ASSERT_FALSE(id.IsInvalid());

    const JPH::AABox bounds =
        fx.world.getBodyInterface().GetTransformedShape(id).GetWorldSpaceBounds();
    const JPH::Vec3 half = bounds.GetExtent();
    EXPECT_NEAR(half.GetX(), 0.5f, 0.01f);
    EXPECT_NEAR(half.GetY(), 0.5f, 0.01f);
    EXPECT_LT(half.GetZ(), 0.1f) << "the disc's thickness lies along Z";
}

// 3D_E-0874: setTransform moved the body to z = 0, out of the plane
// ensureBody had put it in (the entity's z plus the collider's zOffset).
TEST(Physics2DSystem, SetTransformKeepsTheBodyInItsPlane)
{
    PhysicsFixture fx;
    auto e = makeDynamic({0.0f, 0.0f});
    e->transform.position.z = 2.0f;
    e->getComponent<Collider2DComponent>()->zOffset = 0.5f;
    const auto id = fx.system.ensureBody(*e);
    ASSERT_FALSE(id.IsInvalid());
    ASSERT_NEAR(fx.world.getBodyPosition(id).z, 2.5f, 1e-4f);

    fx.system.setTransform(*e, {3.0f, 4.0f}, 0.0f);

    const glm::vec3 pos = fx.world.getBodyPosition(id);
    EXPECT_NEAR(pos.x, 3.0f, 1e-4f);
    EXPECT_NEAR(pos.y, 4.0f, 1e-4f);
    EXPECT_NEAR(pos.z, 2.5f, 1e-4f);
}

// 3D_E-0874: an edge chain is a triangle mesh, which Jolt only supports on
// a body that is not dynamic: it cannot work out a mass. A dynamic one is
// refused, not handed to Jolt.
TEST(Physics2DSystem, EdgeChainOnADynamicBodyIsRefused)
{
    PhysicsFixture fx;
    auto e = std::make_unique<Entity>("EdgeChain");
    auto* rb = e->addComponent<RigidBody2DComponent>();
    rb->type = BodyType2D::Dynamic;
    auto* cc = e->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::EdgeChain;
    cc->vertices = {{-5, 0}, {0, 1}, {5, 0}};

    EXPECT_TRUE(fx.system.ensureBody(*e).IsInvalid());
    EXPECT_EQ(fx.system.liveBodyCount(), 0u);
    EXPECT_TRUE(rb->bodyId.IsInvalid());
}

// 3D_E-0874: a scene's bodies are made when it loads, before its first
// update. Entity::getWorldPosition() is a cache that update fills, so every
// body was made at the origin, unrotated.
TEST(Physics2DSystem, BodyIsMadeWhereTheEntityIsBeforeTheFirstUpdate)
{
    PhysicsFixture fx;
    Scene scene("Physics2DScene");
    Entity* parent = scene.createEntity("Parent");
    parent->transform.position = glm::vec3(5.0f, 0.0f, 0.0f);
    auto owned = std::make_unique<Entity>("Box");
    owned->transform.position = glm::vec3(1.0f, 10.0f, 0.0f);
    owned->transform.rotation.z = 30.0f;
    owned->addComponent<RigidBody2DComponent>()->type = BodyType2D::Dynamic;
    owned->addComponent<Collider2DComponent>()->shape = ColliderShape2D::Box;
    Entity* box = parent->addChild(std::move(owned));

    fx.system.onSceneLoad(scene);  // no scene.update() has run
    const auto id = box->getComponent<RigidBody2DComponent>()->bodyId;
    ASSERT_FALSE(id.IsInvalid());

    const glm::vec3 pos = fx.world.getBodyPosition(id);
    EXPECT_NEAR(pos.x, 6.0f, 1e-4f);
    EXPECT_NEAR(pos.y, 10.0f, 1e-4f);
    const glm::quat rot = fx.world.getBodyRotation(id);
    EXPECT_NEAR(glm::degrees(2.0f * std::atan2(rot.z, rot.w)), 30.0f, 1e-3f);
}

// 3D_E-0874: nothing wrote a 2D body's pose back to its entity, so a falling
// body fell in the physics world while its sprite stayed where it was placed.
TEST(Physics2DSystem, MovingBodyMovesItsEntity)
{
    PhysicsFixture fx;
    Scene scene("Physics2DScene");
    Entity* parent = scene.createEntity("Parent");
    parent->transform.position = glm::vec3(5.0f, 0.0f, 0.0f);
    auto owned = std::make_unique<Entity>("Box");
    owned->transform.position = glm::vec3(1.0f, 10.0f, 2.0f);
    owned->addComponent<RigidBody2DComponent>()->type = BodyType2D::Dynamic;
    auto* cc = owned->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::Box;
    cc->zOffset = 0.5f;
    Entity* box = parent->addChild(std::move(owned));
    scene.rebuildEntityIndex();  // addChild does not index; the system looks up by id

    const auto id = fx.system.ensureBody(*box);
    ASSERT_FALSE(id.IsInvalid());
    fx.system.setTransform(*box, {6.0f, 10.0f}, glm::radians(45.0f));
    fx.step(1.0f / 60.0f, 30);
    fx.system.syncTransforms(scene);

    const glm::vec3 body = fx.world.getBodyPosition(id);
    ASSERT_LT(body.y, 9.5f) << "the body did not fall";
    // The entity's position is local to its parent, 5 along x.
    EXPECT_NEAR(box->transform.position.x, body.x - 5.0f, 1e-4f);
    EXPECT_NEAR(box->transform.position.y, body.y, 1e-4f);
    EXPECT_NEAR(box->transform.position.z, 2.0f, 1e-4f)
        << "the collider's zOffset leaked into the entity";
    const glm::quat rot = fx.world.getBodyRotation(id);
    EXPECT_NEAR(box->transform.rotation.z,
                glm::degrees(2.0f * std::atan2(rot.z, rot.w)), 1e-3f);
    EXPECT_GT(box->transform.rotation.z, 1.0f) << "the test's rotation was lost";
}

// --- Bodies follow the scene (3D_E-1085) -------------------------------------

namespace
{

/// A bare engine with physics and an active scene, and the 2D system on it.
struct EngineRig
{
    Engine engine;
    Physics2DSystem system;
    Scene* scene = nullptr;

    EngineRig()
    {
        engine.getPhysicsWorld().initialize();
        system.initialize(engine);
        scene = activate("first");
    }

    ~EngineRig() { system.shutdown(); }

    Scene* activate(const std::string& name)
    {
        engine.getSceneManager().createScene(name);
        engine.getSceneManager().setActiveScene(name);
        return engine.getSceneManager().getActiveScene();
    }

    bool exists(JPH::BodyID id)
    {
        return engine.getPhysicsWorld().getBodyInterface().IsAdded(id);
    }
};

void addBox2D(Entity& entity)
{
    entity.addComponent<RigidBody2DComponent>()->type = BodyType2D::Dynamic;
    entity.addComponent<Collider2DComponent>()->shape = ColliderShape2D::Box;
}

/// A script that deletes another entity from its own update.
class DeletesEntity : public Component
{
public:
    DeletesEntity(Scene& scene, uint32_t victim) : m_scene(scene), m_victim(victim) {}
    void update(float /*deltaTime*/) override { m_scene.removeEntity(m_victim); }
    std::unique_ptr<Component> clone() const override
    {
        return std::make_unique<DeletesEntity>(m_scene, m_victim);
    }

private:
    Scene& m_scene;
    uint32_t m_victim;
};

}  // namespace

TEST(Physics2DBodyLifetime, DeletedEntityLosesItsBody)
{
    EngineRig rig;
    Entity* entity = rig.scene->createEntity("Box");
    addBox2D(*entity);
    const JPH::BodyID id = rig.system.ensureBody(*entity);
    ASSERT_TRUE(rig.exists(id));

    ASSERT_TRUE(rig.scene->removeEntity(entity->getId()));
    rig.system.update(0.016f);

    EXPECT_FALSE(rig.exists(id)) << "an invisible body stayed in the world";
    EXPECT_EQ(rig.system.liveBodyCount(), 0u);
}

TEST(Physics2DBodyLifetime, EntityDeletedByAScriptDuringUpdateLosesItsBody)
{
    EngineRig rig;
    Entity* victim = rig.scene->createEntity("Victim");
    addBox2D(*victim);
    const JPH::BodyID id = rig.system.ensureBody(*victim);
    rig.scene->createEntity("Script")->addComponent<DeletesEntity>(*rig.scene,
                                                                   victim->getId());
    rig.scene->update(0.016f);
    rig.system.update(0.016f);

    EXPECT_FALSE(rig.exists(id));
    EXPECT_EQ(rig.system.liveBodyCount(), 0u);
}

TEST(Physics2DBodyLifetime, SceneChangeRemovesTheBodyOfAnEntityDeletedJustBefore)
{
    EngineRig rig;
    Entity* entity = rig.scene->createEntity("Box");
    addBox2D(*entity);
    const JPH::BodyID id = rig.system.ensureBody(*entity);
    rig.scene->removeEntity(entity->getId());

    rig.system.onSceneUnload(*rig.scene);  // no update() in between

    EXPECT_FALSE(rig.exists(id));
    EXPECT_EQ(rig.system.liveBodyCount(), 0u);
}

TEST(Physics2DBodyLifetime, EntityWithAReusedIdGetsItsOwnBody)
{
    EngineRig rig;
    Entity* first = rig.scene->createEntity("First");
    addBox2D(*first);
    const uint32_t entityId = first->getId();
    const JPH::BodyID oldBody = rig.system.ensureBody(*first);
    rig.scene->removeEntity(entityId);

    Entity* second = rig.scene->createEntity("Second");
    second->restoreId(entityId);
    rig.scene->rebuildEntityIndex();
    second->transform.position = glm::vec3(7.0f, 0.0f, 0.0f);
    addBox2D(*second);
    const JPH::BodyID newBody = rig.system.ensureBody(*second);

    EXPECT_NE(newBody, oldBody) << "the new entity was given the deleted one's body";
    EXPECT_FALSE(rig.exists(oldBody));
    ASSERT_TRUE(rig.exists(newBody));
    EXPECT_NEAR(rig.engine.getPhysicsWorld().getBodyPosition(newBody).x, 7.0f, 1e-4f);
    EXPECT_EQ(second->getComponent<RigidBody2DComponent>()->bodyId, newBody);
    EXPECT_EQ(rig.system.liveBodyCount(), 1u);
}

TEST(Physics2DBodyLifetime, UndoingADeleteGivesTheBodyBack)
{
    EngineRig rig;
    Entity* entity = rig.scene->createEntity("Box");
    addBox2D(*entity);
    const JPH::BodyID id = rig.system.ensureBody(*entity);

    DeleteEntityCommand command(*rig.scene, entity->getId());
    command.execute();
    rig.system.update(0.016f);
    rig.system.update(0.016f);  // stays deleted for more than one frame
    EXPECT_FALSE(rig.exists(id));
    EXPECT_EQ(rig.system.liveBodyCount(), 0u);

    command.undo();
    rig.system.update(0.016f);
    EXPECT_EQ(rig.system.liveBodyCount(), 1u);
    EXPECT_TRUE(rig.exists(entity->getComponent<RigidBody2DComponent>()->bodyId));
}

TEST(Physics2DBodyLifetime, RemovedColliderTakesTheBodyAwayAndANewOneBringsItBack)
{
    EngineRig rig;
    Entity* entity = rig.scene->createEntity("Box");
    addBox2D(*entity);
    const JPH::BodyID id = rig.system.ensureBody(*entity);

    entity->removeComponent<Collider2DComponent>();
    rig.system.update(0.016f);
    EXPECT_FALSE(rig.exists(id));

    entity->addComponent<Collider2DComponent>();
    rig.system.update(0.016f);
    EXPECT_EQ(rig.system.liveBodyCount(), 1u);
}

// --- Bodies follow what the author edits (3D_E-1576, 3D_E-1763) --------------

namespace
{

glm::vec3 bodyPosition(EngineRig& rig, const Entity& entity)
{
    return rig.engine.getPhysicsWorld().getBodyPosition(
        entity.getComponent<RigidBody2DComponent>()->bodyId);
}

/// One frame as the engine runs it: physics first, then the 2D system.
void frames(EngineRig& rig, int count)
{
    for (int i = 0; i < count; ++i)
    {
        rig.engine.getPhysicsWorld().update(1.0f / 60.0f);
        rig.scene->update(1.0f / 60.0f);
        rig.system.update(1.0f / 60.0f);
    }
}

Entity* addFloor(EngineRig& rig, const glm::vec2& centre)
{
    Entity* floor = rig.scene->createEntity("Floor");
    floor->transform.position = glm::vec3(centre, 0.0f);
    addBox2D(*floor);
    floor->getComponent<RigidBody2DComponent>()->type = BodyType2D::Static;
    floor->getComponent<Collider2DComponent>()->halfExtents = glm::vec2(5.0f, 0.5f);
    rig.system.ensureBody(*floor);
    return floor;
}

}  // namespace

TEST(Physics2DEditing, AMovingObjectDraggedInEditModeStaysWhereItIsPut)
{
    for (const BodyType2D type : {BodyType2D::Dynamic, BodyType2D::Kinematic})
    {
        EngineRig rig;
        Entity* player = rig.scene->createEntity("Player");
        addBox2D(*player);
        player->getComponent<RigidBody2DComponent>()->type = type;
        player->getComponent<Collider2DComponent>()->zOffset = 0.25f;
        rig.system.ensureBody(*player);
        rig.engine.getPhysicsWorld().setPaused(true);

        player->transform.position = glm::vec3(6.0f, 4.0f, 0.0f);
        player->transform.rotation.z = 30.0f;
        frames(rig, 3);

        EXPECT_NEAR(player->transform.position.x, 6.0f, 1e-4f) << "snapped back";
        EXPECT_NEAR(player->transform.position.y, 4.0f, 1e-4f);
        EXPECT_NEAR(player->transform.rotation.z, 30.0f, 1e-3f);
        EXPECT_NEAR(bodyPosition(rig, *player).x, 6.0f, 1e-4f) << "the body stayed behind";
        EXPECT_NEAR(bodyPosition(rig, *player).z, 0.25f, 1e-4f);

        rig.engine.getPhysicsWorld().setPaused(false);
        frames(rig, 1);
        EXPECT_NEAR(player->transform.position.x, 6.0f, 1e-3f) << "Play starts elsewhere";
        EXPECT_NEAR(player->transform.rotation.z, 30.0f, 0.5f);
    }
}

TEST(Physics2DEditing, AMovedPlatformIsStoodOnAtItsNewPlace)
{
    EngineRig rig;
    Entity* floor = addFloor(rig, {0.0f, 0.0f});
    rig.engine.getPhysicsWorld().setPaused(true);
    floor->transform.position = glm::vec3(30.0f, 2.0f, 0.0f);
    frames(rig, 1);
    EXPECT_NEAR(bodyPosition(rig, *floor).x, 30.0f, 1e-4f);
    EXPECT_NEAR(bodyPosition(rig, *floor).y, 2.0f, 1e-4f);

    rig.engine.getPhysicsWorld().setPaused(false);
    Entity* box = rig.scene->createEntity("Box");
    box->transform.position = glm::vec3(30.0f, 4.0f, 0.0f);
    addBox2D(*box);
    rig.system.ensureBody(*box);
    frames(rig, 120);
    EXPECT_NEAR(box->transform.position.y, 3.0f, 0.1f) << "fell through the drawn platform";
}

TEST(Physics2DEditing, AStaticBodyPlacedByCodeIsNotPulledBack)
{
    EngineRig rig;
    Entity* floor = addFloor(rig, {0.0f, 0.0f});
    frames(rig, 1);
    rig.system.setTransform(*floor, {8.0f, 1.0f}, 0.0f);
    frames(rig, 3);
    EXPECT_NEAR(bodyPosition(rig, *floor).x, 8.0f, 1e-4f);
}

TEST(Physics2DEditing, AnEditedColliderChangesWhereABoxRests)
{
    EngineRig rig;
    Entity* floor = addFloor(rig, {0.0f, 0.0f});
    Entity* box = rig.scene->createEntity("Box");
    box->transform.position = glm::vec3(0.0f, 1.2f, 0.0f);
    addBox2D(*box);
    rig.system.ensureBody(*box);

    floor->getComponent<Collider2DComponent>()->halfExtents = glm::vec2(5.0f, 0.1f);
    frames(rig, 180);
    EXPECT_NEAR(box->transform.position.y, 0.6f, 0.05f);
    EXPECT_EQ(rig.system.liveBodyCount(), 2u);
}

TEST(Physics2DEditing, AnEditedSurfaceReachesTheBodyThatExists)
{
    EngineRig rig;
    Entity* box = rig.scene->createEntity("Box");
    addBox2D(*box);
    const JPH::BodyID id = rig.system.ensureBody(*box);
    auto* rb = box->getComponent<RigidBody2DComponent>();
    rb->friction = 0.9f;
    rb->restitution = 0.7f;
    rig.system.update(0.016f);

    const auto& bodies = rig.engine.getPhysicsWorld().getBodyInterface();
    EXPECT_EQ(rb->bodyId, id) << "a new body was made for a surface change";
    EXPECT_FLOAT_EQ(bodies.GetFriction(id), 0.9f);
    EXPECT_FLOAT_EQ(bodies.GetRestitution(id), 0.7f);
}

TEST(Physics2DEditing, AnEditInPlayKeepsTheBodysPlaceAndSpeed)
{
    EngineRig rig;
    Entity* box = rig.scene->createEntity("Box");
    addBox2D(*box);
    auto* rb = box->getComponent<RigidBody2DComponent>();
    rig.system.ensureBody(*box);
    rig.system.setTransform(*box, {3.0f, 9.0f}, 0.4f);
    rig.system.setLinearVelocity(*box, {2.0f, 1.0f});
    rb->gravityScale = 0.0f;
    rig.system.update(0.016f);

    EXPECT_NEAR(bodyPosition(rig, *box).x, 3.0f, 1e-4f);
    EXPECT_NEAR(bodyPosition(rig, *box).y, 9.0f, 1e-4f);
    EXPECT_NEAR(rig.system.getLinearVelocity(*box).x, 2.0f, 1e-4f);
    frames(rig, 30);
    EXPECT_NEAR(rig.system.getLinearVelocity(*box).y, 1.0f, 0.05f) << "gravity still pulls it";
}

TEST(Physics2DEditing, ARefusedColliderGetsABodyOnceItIsPutRight)
{
    EngineRig rig;
    Entity* entity = rig.scene->createEntity("Shape");
    addBox2D(*entity);
    auto* cc = entity->getComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::Polygon;
    cc->vertices = {{0, 0}, {1, 0}};
    EXPECT_TRUE(rig.system.ensureBody(*entity).IsInvalid());
    rig.system.update(0.016f);
    EXPECT_EQ(rig.system.liveBodyCount(), 0u);

    cc->vertices = {{0, 0}, {1, 0}, {0, 1}};
    rig.system.update(0.016f);
    EXPECT_EQ(rig.system.liveBodyCount(), 1u);
}

TEST(Physics2DEditing, AnObjectAddedInEditModeGetsABody)
{
    EngineRig rig;
    addFloor(rig, {0.0f, 0.0f});
    rig.engine.getPhysicsWorld().setPaused(true);
    Entity* copy = rig.scene->createEntity("Copy of Floor");
    addBox2D(*copy);
    frames(rig, 2);
    EXPECT_EQ(rig.system.liveBodyCount(), 2u);
    EXPECT_TRUE(rig.exists(copy->getComponent<RigidBody2DComponent>()->bodyId));
}

// --- What a body touches (3D_E-1583, 3D_E-1782, 3D_E-1779) --------------------

namespace
{

/// A floor whose top is at 0.5 and a box dropped on it, which then rests at 1.
struct BoxOnFloor : EngineRig
{
    Entity* floor = addFloor(*this, {0.0f, 0.0f});
    Entity* box = scene->createEntity("Box");
    RigidBody2DComponent* boxBody = nullptr;
    RigidBody2DComponent* floorBody = floor->getComponent<RigidBody2DComponent>();

    BoxOnFloor()
    {
        box->transform.position = glm::vec3(0.0f, 1.2f, 0.0f);
        addBox2D(*box);
        boxBody = box->getComponent<RigidBody2DComponent>();
        system.ensureBody(*box);
    }

    float restingHeight()
    {
        frames(*this, 180);
        return box->transform.position.y;
    }
};

/// Half the size of an entity's body in the world.
glm::vec2 bodyHalfSize(EngineRig& rig, const Entity& entity)
{
    const JPH::Vec3 half = rig.engine.getPhysicsWorld().getBodyInterface()
        .GetTransformedShape(entity.getComponent<RigidBody2DComponent>()->bodyId)
        .GetWorldSpaceBounds().GetExtent();
    return {half.GetX(), half.GetY()};
}

}  // namespace

TEST(Physics2DContacts, TheMasksOfBothBodiesDecideWhetherTheyTouch)
{
    struct Case
    {
        const char* name;
        uint32_t boxCategory, boxMask, floorCategory, floorMask;
        bool touches;
    };
    for (const Case& c : {Case{"defaults", 1, 0xFFFFFFFFu, 1, 0xFFFFFFFFu, true},
                          Case{"the box touches nothing", 1, 0, 1, 0xFFFFFFFFu, false},
                          Case{"the floor touches nothing", 1, 0xFFFFFFFFu, 1, 0, false},
                          Case{"the box's mask lacks the floor", 1, 1, 2, 0xFFFFFFFFu, false},
                          Case{"they name each other", 4, 2, 2, 4, true}})
    {
        SCOPED_TRACE(c.name);
        BoxOnFloor rig;
        rig.boxBody->categoryBits = c.boxCategory;
        rig.boxBody->maskBits = c.boxMask;
        rig.floorBody->categoryBits = c.floorCategory;
        rig.floorBody->maskBits = c.floorMask;
        const float height = rig.restingHeight();
        EXPECT_EQ(rig.system.findSurfaceContacts(*rig.box).ground, c.touches);
        if (c.touches)
        {
            EXPECT_NEAR(height, 1.0f, 0.05f);
        }
        else
        {
            EXPECT_LT(height, -5.0f);
        }
    }
}

TEST(Physics2DContacts, ABodyThatTouchesNothingIsNoGroundWhileItIsThere)
{
    BoxOnFloor rig;
    ASSERT_NEAR(rig.restingHeight(), 1.0f, 0.05f);
    ASSERT_TRUE(rig.system.findSurfaceContacts(*rig.box).ground);
    rig.boxBody->maskBits = 0;
    rig.system.update(0.016f);  // it still stands in the floor's place
    EXPECT_FALSE(rig.system.findSurfaceContacts(*rig.box).ground);
}

TEST(Physics2DContacts, AMaskOfNothingLetsA3DFloorThroughToo)
{
    for (const uint32_t mask : {0xFFFFFFFFu, 0u})
    {
        EngineRig rig;
        rig.engine.getPhysicsWorld().createStaticBody(
            new JPH::BoxShape(JPH::Vec3(5.0f, 0.5f, 5.0f)), glm::vec3(0.0f));
        Entity* box = rig.scene->createEntity("Box");
        box->transform.position = glm::vec3(0.0f, 1.2f, 0.0f);
        addBox2D(*box);
        box->getComponent<RigidBody2DComponent>()->maskBits = mask;
        rig.system.ensureBody(*box);
        frames(rig, 180);
        EXPECT_EQ(box->transform.position.y > 0.9f, mask != 0) << box->transform.position.y;
    }
}

TEST(Physics2DContacts, ASwitchedOffFloorHoldsNothingUntilItIsOnAgain)
{
    const std::vector<std::pair<std::string, std::function<void(Entity&, bool)>>> switches = {
        {"object", [](Entity& e, bool on) { e.setActive(on); }},
        {"parent", [](Entity& e, bool on) { e.getParent()->setActive(on); }},
        {"body", [](Entity& e, bool on) { e.getComponent<RigidBody2DComponent>()->setEnabled(on); }},
        {"collider", [](Entity& e, bool on) { e.getComponent<Collider2DComponent>()->setEnabled(on); }},
    };
    for (const auto& [name, setOn] : switches)
    {
        SCOPED_TRACE(name);
        BoxOnFloor rig;
        Entity* group = rig.scene->createEntity("Group");
        ASSERT_TRUE(rig.scene->reparentEntity(rig.floor->getId(), group->getId()));
        ASSERT_NEAR(rig.restingHeight(), 1.0f, 0.05f);

        setOn(*rig.floor, false);
        frames(rig, 30);
        EXPECT_LT(rig.box->transform.position.y, 0.5f) << "an unseen floor holds it up";
        EXPECT_TRUE(rig.floorBody->bodyId.IsInvalid());
        EXPECT_EQ(rig.system.liveBodyCount(), 1u);

        setOn(*rig.floor, true);
        rig.system.setTransform(*rig.box, {0.0f, 1.2f}, 0.0f);
        rig.system.setLinearVelocity(*rig.box, {0.0f, 0.0f});
        EXPECT_NEAR(rig.restingHeight(), 1.0f, 0.05f) << "it did not come back";
    }
}

TEST(Physics2DContacts, AnObjectThatStartsSwitchedOffGetsItsBodyInPlay)
{
    EngineRig rig;
    Entity* door = rig.scene->createEntity("Door");
    addBox2D(*door);
    door->setActive(false);
    rig.system.onSceneLoad(*rig.scene);
    frames(rig, 2);
    EXPECT_EQ(rig.system.liveBodyCount(), 0u);
    door->setActive(true);
    frames(rig, 1);
    EXPECT_EQ(rig.system.liveBodyCount(), 1u);
}

TEST(Physics2DContacts, AStretchedFloorHoldsABoxWhereItIsDrawn)
{
    BoxOnFloor rig;
    rig.box->transform.position.y = 3.0f;
    rig.system.setTransform(*rig.box, {0.0f, 3.0f}, 0.0f);
    rig.floor->transform.scale = glm::vec3(1.0f, 4.0f, 1.0f);
    EXPECT_NEAR(rig.restingHeight(), 2.5f, 0.05f);  // the floor's half height is 0.5
}

TEST(Physics2DContacts, EveryShapeTakesTheScaleOfItsObjectAndItsParent)
{
    EngineRig rig;
    Entity* parent = rig.scene->createEntity("Parent");
    parent->transform.scale = glm::vec3(2.0f, 1.0f, 1.0f);
    auto owned = std::make_unique<Entity>("Shape");
    owned->transform.scale = glm::vec3(-1.0f, 3.0f, 1.0f);  // twice as wide, mirrored
    addBox2D(*owned);
    auto* cc = owned->getComponent<Collider2DComponent>();
    cc->halfExtents = glm::vec2(0.5f, 0.25f);
    cc->radius = 0.5f;
    cc->height = 2.0f;
    cc->vertices = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}};
    Entity* entity = parent->addChild(std::move(owned));
    entity->getComponent<RigidBody2DComponent>()->type = BodyType2D::Static;
    rig.scene->rebuildEntityIndex();

    const std::vector<std::pair<ColliderShape2D, glm::vec2>> halfSizes = {
        {ColliderShape2D::Box, {1.0f, 0.75f}},
        {ColliderShape2D::Circle, {1.5f, 1.5f}},
        {ColliderShape2D::Capsule, {1.0f, 3.0f}},
        {ColliderShape2D::Polygon, {1.0f, 1.5f}},
        {ColliderShape2D::EdgeChain, {1.0f, 1.5f}},
    };
    rig.system.ensureBody(*entity);
    for (const auto& [shape, half] : halfSizes)
    {
        SCOPED_TRACE(static_cast<int>(shape));
        cc->shape = shape;
        rig.system.update(0.016f);
        EXPECT_NEAR(bodyHalfSize(rig, *entity).x, half.x, 0.06f);
        EXPECT_NEAR(bodyHalfSize(rig, *entity).y, half.y, 0.06f);
    }
    // The chain runs from 0 to 1 along x, so mirrored it lies left of its object.
    const JPH::Vec3 centre = rig.engine.getPhysicsWorld().getBodyInterface()
        .GetTransformedShape(entity->getComponent<RigidBody2DComponent>()->bodyId)
        .GetWorldSpaceBounds().GetCenter();
    EXPECT_NEAR(centre.GetX(), -1.0f, 0.06f);
}

TEST(Physics2DContacts, ATurningStretchedBodyIsNotMadeAnew)
{
    EngineRig rig;
    Entity* wheel = rig.scene->createEntity("Wheel");
    wheel->transform.scale = glm::vec3(3.0f, 0.7f, 1.0f);
    addBox2D(*wheel);
    auto* rb = wheel->getComponent<RigidBody2DComponent>();
    rb->gravityScale = 0.0f;
    const JPH::BodyID id = rig.system.ensureBody(*wheel);
    rig.engine.getPhysicsWorld().getBodyInterface().SetAngularVelocity(
        id, JPH::Vec3(0.0f, 0.0f, 5.0f));
    frames(rig, 120);
    EXPECT_EQ(rb->bodyId, id);
    EXPECT_GT(std::abs(rb->angularVelocity), 1.0f) << "it never turned";
}

// A wheel that rolls below a stretched parent lost its body, and so its
// contacts, on nearly every frame.
TEST(Physics2DContacts, AWheelTurningBelowAStretchedParentKeepsItsBody)
{
    EngineRig rig;
    Entity* parent = rig.scene->createEntity("Parent");
    parent->transform.scale = glm::vec3(2.0f, 1.0f, 1.0f);
    Entity* wheel = parent->addChild(std::make_unique<Entity>("Wheel"));
    rig.scene->rebuildEntityIndex();
    addBox2D(*wheel);
    wheel->getComponent<Collider2DComponent>()->shape = ColliderShape2D::Circle;
    auto* rb = wheel->getComponent<RigidBody2DComponent>();
    rb->gravityScale = 0.0f;
    const JPH::BodyID id = rig.system.ensureBody(*wheel);
    auto& bodies = rig.engine.getPhysicsWorld().getBodyInterface();
    const auto shape = bodies.GetShape(id);
    bodies.SetAngularVelocity(id, JPH::Vec3(0.0f, 0.0f, 5.0f));
    for (int i = 0; i < 120; ++i)
    {
        frames(rig, 1);
        ASSERT_EQ(rb->bodyId, id) << "frame " << i;
        ASSERT_EQ(bodies.GetShape(id), shape) << "frame " << i;
    }
    EXPECT_GT(std::abs(rb->angularVelocity), 1.0f) << "it never turned";
}

TEST(Physics2DContacts, TurningRoundOrGrowingEndsNoContact)
{
    EngineRig rig;
    EventBus bus;
    rig.engine.getPhysicsWorld().setEventBus(bus);
    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) { events.push_back(e); });
    Entity* zone = addFloor(rig, {0.0f, 1.5f});
    zone->getComponent<Collider2DComponent>()->isSensor = true;
    rig.system.update(0.016f);
    addFloor(rig, {0.0f, 0.0f});
    Entity* player = rig.scene->createEntity("Player");
    player->transform.position = glm::vec3(0.0f, 1.0f, 0.0f);
    addBox2D(*player);
    auto* rb = player->getComponent<RigidBody2DComponent>();
    rb->mass = 2.0f;
    const JPH::BodyID id = rig.system.ensureBody(*player);
    // All within the half second after which a still body sleeps: a sleeping one
    // leaves a sensor.
    frames(rig, 5);
    ASSERT_GE(events.size(), 2u) << "it touches neither the floor nor the zone";
    events.clear();

    for (int i = 0; i < 6; ++i)
    {
        player->transform.scale.x *= -1.0f;
        frames(rig, 1);
        EXPECT_EQ(rb->bodyId, id);
    }
    EXPECT_TRUE(events.empty()) << "turning round started " << events.size() << " contacts";

    for (int i = 0; i < 15; ++i)
    {
        player->transform.scale += glm::vec3(0.02f, 0.02f, 0.0f);
        frames(rig, 1);
        EXPECT_EQ(rb->bodyId, id);
    }
    const bool hasZoneEvent = std::any_of(events.begin(), events.end(),
                                          [](const CollisionEvent& e) { return e.isTrigger; });
    EXPECT_FALSE(hasZoneEvent) << "growing in the zone entered it again";
    EXPECT_NEAR(bodyHalfSize(rig, *player).x, 0.65f, 0.01f);
    frames(rig, 60);
    EXPECT_NEAR(player->transform.position.y, 0.5f + 0.65f, 0.05f);

    rig.system.setLinearVelocity(*player, {0.0f, 0.0f});
    rig.system.applyImpulse(*player, {2.0f, 0.0f});
    EXPECT_NEAR(rig.system.getLinearVelocity(*player).x, 1.0f, 1e-3f) << "its mass changed";
    // A square of 2 kg that reaches 0.65 from its middle.
    constexpr float INERTIA = 2.0f / 3.0f * 2.0f * 0.65f * 0.65f;
    auto& bodies = rig.engine.getPhysicsWorld().getBodyInterface();
    bodies.SetAngularVelocity(id, JPH::Vec3::sZero());
    bodies.AddAngularImpulse(id, JPH::Vec3(0.0f, 0.0f, INERTIA));
    EXPECT_NEAR(bodies.GetAngularVelocity(id).GetZ(), 1.0f, 0.02f) << "it turns like the small one";
}

// Jolt's triangles stop a body on one side only, so a chain drawn from left to
// right, or a mirrored one, let what fell on it through.
TEST(Physics2DContacts, AFloorDrawnAsAChainHoldsABoxWhicheverWayItIsDrawn)
{
    for (const float firstX : {5.0f, -5.0f})
    {
        for (const glm::vec2 scale : {glm::vec2(1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, -1.0f)})
        {
            SCOPED_TRACE(::testing::Message() << "from " << firstX << ", scale " << scale.x << ", "
                                              << scale.y);
            BoxOnFloor rig;
            auto* cc = rig.floor->getComponent<Collider2DComponent>();
            cc->shape = ColliderShape2D::EdgeChain;
            const float top = 0.5f * scale.y;  // in the world the floor is at 0.5
            cc->vertices = {{firstX, top}, {0.0f, top}, {-firstX, top}};
            rig.floor->transform.scale = glm::vec3(scale, 1.0f);
            EXPECT_NEAR(rig.restingHeight(), 1.0f, 0.05f);
        }
    }
}

TEST(Physics2DContacts, ABoxSlidesOverTheVerticesOfAFlatChain)
{
    BoxOnFloor rig;
    auto* cc = rig.floor->getComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::EdgeChain;
    cc->vertices.clear();
    for (float x = -6.0f; x <= 6.0f; x += 0.75f)
    {
        cc->vertices.emplace_back(x, 0.5f);
    }
    rig.floorBody->friction = 0.0f;
    rig.boxBody->friction = 0.0f;
    rig.system.setTransform(*rig.box, {-4.0f, 1.0f}, 0.0f);
    frames(rig, 10);
    rig.system.setLinearVelocity(*rig.box, {4.0f, 0.0f});
    for (int i = 0; i < 100; ++i)
    {
        frames(rig, 1);
        ASSERT_NEAR(rig.box->transform.position.y, 1.0f, 0.03f) << "frame " << i;
    }
    EXPECT_GT(rig.box->transform.position.x, 2.3f) << "it tripped over a vertex";
}

// Jolt asks only the first body's filter, and a ragdoll part brings its own.
TEST(Physics2DContacts, ABodyWithAFilterOfItsOwnFollowsTheMasksToo)
{
    for (const uint32_t mask : {0xFFFFFFFFu, 0u})
    {
        SCOPED_TRACE(mask);
        BoxOnFloor rig;
        rig.floorBody->maskBits = mask;
        rig.system.update(0.016f);
        JPH::BodyCreationSettings settings(new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f)),
                                           JPH::RVec3(3.0f, 1.2f, 0.0f), JPH::Quat::sIdentity(),
                                           JPH::EMotionType::Dynamic, ObjectLayers::DYNAMIC);
        settings.mCollisionGroup = JPH::CollisionGroup(new JPH::GroupFilterTable(1), 7, 0);
        PhysicsWorld& world = rig.engine.getPhysicsWorld();
        const JPH::BodyID limb = world.createBody(settings);
        frames(rig, 120);
        EXPECT_EQ(world.getBodyPosition(limb).y > 0.9f, mask != 0)
            << world.getBodyPosition(limb).y;
    }
}

// 3D_E-1779: the ground every scene is given held a 2D player up over a gap.
TEST(Physics2DContacts, A2DBodyFallsIntoAPitAnd3DOnesKeepTheirGround)
{
    EngineRig rig;
    PhysicsWorld& world = rig.engine.getPhysicsWorld();
    // As Engine::createPhysicsStaticBodies lays it in every scene.
    world.setStandInGround(world.createStaticBody(
        new JPH::BoxShape(JPH::Vec3(500.0f, 0.5f, 500.0f)), glm::vec3(0.0f, -0.5f, 0.0f)));
    addFloor(rig, {-6.0f, -0.5f});  // the gap goes from -1 to 1
    addFloor(rig, {6.0f, -0.5f});
    const auto drop = [&rig](float x)
    {
        Entity* box = rig.scene->createEntity("Box");
        box->transform.position = glm::vec3(x, 1.0f, 0.0f);
        addBox2D(*box);
        rig.system.ensureBody(*box);
        return box;
    };
    const Entity* overTheGap = drop(0.0f);
    const Entity* onTheFloor = drop(4.0f);
    const JPH::BodyID box3D = world.createBody(JPH::BodyCreationSettings(
        new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f)), JPH::RVec3(0.0f, 1.0f, 20.0f),
        JPH::Quat::sIdentity(), JPH::EMotionType::Dynamic, ObjectLayers::DYNAMIC));
    frames(rig, 180);

    EXPECT_LT(overTheGap->transform.position.y, -5.0f) << "it stands on nothing";
    EXPECT_NEAR(onTheFloor->transform.position.y, 0.5f, 0.05f);
    EXPECT_NEAR(world.getBodyPosition(box3D).y, 0.5f, 0.05f);
}

TEST(Physics2DContacts, AMoving2DPlatformIsGroundForA3DWalker)
{
    EngineRig rig;
    Entity* lift = rig.scene->createEntity("Lift");
    addBox2D(*lift);
    lift->getComponent<RigidBody2DComponent>()->type = BodyType2D::Kinematic;
    const JPH::BodyID id = rig.system.ensureBody(*lift);
    const auto hit = findGround(rig.engine.getPhysicsWorld(), glm::vec3(0.0f, 1.5f, 0.0f), 3.0f, nullptr);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->body, id);
}

// --- Collision events of 2D bodies (3D_E-1295) -------------------------------

TEST(Physics2DEvents, ContactNamesBothEntities)
{
    PhysicsFixture fx;
    EventBus bus;
    fx.world.setEventBus(bus);
    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) { events.push_back(e); });

    auto floor = makeStaticFloor({0.0f, 0.0f}, {10.0f, 0.5f});
    auto box = makeDynamic({0.0f, 3.0f});
    fx.system.ensureBody(*floor);
    fx.system.ensureBody(*box);
    fx.step(1.0f / 60.0f, 90);

    ASSERT_FALSE(events.empty());
    const CollisionEvent& hit = events.front();
    EXPECT_TRUE(hit.isEnter);
    EXPECT_FALSE(hit.isTrigger);
    EXPECT_GT(hit.approachSpeed, 1.0f);
    EXPECT_EQ(std::min(hit.entityA, hit.entityB), std::min(floor->getId(), box->getId()));
    EXPECT_EQ(std::max(hit.entityA, hit.entityB), std::max(floor->getId(), box->getId()));
}

TEST(Physics2DEvents, SensorReportsEnterAndExitAsATriggerWithNoForce)
{
    PhysicsFixture fx;
    EventBus bus;
    fx.world.setEventBus(bus);
    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) { events.push_back(e); });

    auto zone = makeStaticFloor({0.0f, 0.0f}, {10.0f, 0.5f});
    zone->getComponent<Collider2DComponent>()->isSensor = true;
    auto box = makeDynamic({0.0f, 3.0f});
    fx.system.ensureBody(*zone);
    fx.system.ensureBody(*box);
    fx.step(1.0f / 60.0f, 180);  // falls through the zone

    ASSERT_EQ(events.size(), 2u);
    EXPECT_TRUE(events[0].isEnter);
    EXPECT_TRUE(events[0].isTrigger);
    EXPECT_FLOAT_EQ(events[0].approachSpeed, 0.0f) << "a trigger must not sound like a hit";
    EXPECT_FLOAT_EQ(events[0].impulse, 0.0f);
    EXPECT_FALSE(events[1].isEnter);
    EXPECT_TRUE(events[1].isTrigger);
}

namespace
{

/// A sensor zone with a solid floor inside it, and what the zone was told.
struct ZoneFixture : PhysicsFixture
{
    EventBus bus;
    int enters = 0;
    int exits = 0;
    std::unique_ptr<Entity> floor = makeStaticFloor({0.0f, 0.0f}, {10.0f, 0.5f});
    std::unique_ptr<Entity> zone = makeStaticFloor({0.0f, 1.0f}, {10.0f, 1.0f});
    std::unique_ptr<Entity> box = makeDynamic({0.0f, 1.2f});

    ZoneFixture()
    {
        world.setEventBus(bus);
        bus.subscribe<CollisionEvent>([this](const CollisionEvent& e)
        {
            if (e.isTrigger)
            {
                ++(e.isEnter ? enters : exits);
            }
        });
        zone->getComponent<Collider2DComponent>()->isSensor = true;
        system.ensureBody(*floor);
        system.ensureBody(*zone);
        system.ensureBody(*box);
    }

    /// Lets the box fall asleep on the floor, inside the zone.
    void letItSleep()
    {
        step(1.0f / 60.0f, 240);
        EXPECT_FALSE(world.getBodyInterface().IsActive(system.ensureBody(*box)));
    }
};

} // namespace

// 3D_E-1546: Jolt drops a sensor's contact with a body that falls asleep, which
// was told as an Exit, and a second Enter when it woke.
TEST(Physics2DEvents, ABoxAsleepInAZoneHasNotLeftIt_1546)
{
    ZoneFixture fx;
    fx.letItSleep();
    EXPECT_EQ(fx.enters, 1);
    EXPECT_EQ(fx.exits, 0) << "asleep";

    fx.system.applyImpulse(*fx.box, {0.5f, 0.0f});
    fx.step(1.0f / 60.0f, 10);
    EXPECT_EQ(fx.enters, 1) << "awake again";
    EXPECT_EQ(fx.exits, 0);

    fx.letItSleep();
    fx.system.applyImpulse(*fx.box, {0.0f, 12.0f});
    fx.step(1.0f / 60.0f, 40);
    EXPECT_EQ(fx.enters, 1);
    EXPECT_EQ(fx.exits, 1) << "thrown out";
}

TEST(Physics2DEvents, WhatEndsAVisitWhileTheBoxSleepsGivesOneExit_1546)
{
    for (const char* const end : {"box destroyed", "zone destroyed", "zone moved away"})
    {
        SCOPED_TRACE(end);
        ZoneFixture fx;
        fx.letItSleep();
        const std::string how = end;
        if (how == "zone moved away")
        {
            fx.system.setTransform(*fx.zone, {0.0f, 20.0f}, 0.0f);
        }
        else
        {
            fx.system.removeBody(how == "box destroyed" ? *fx.box : *fx.zone);
        }
        fx.step(1.0f / 60.0f, 60);
        EXPECT_EQ(fx.enters, 1);
        EXPECT_EQ(fx.exits, 1);
    }
}

// 3D_E-1546: each segment of the chain that a box touched told its own Enter and
// Exit.
TEST(Physics2DEvents, AnEdgeChainIsOneZone_1546)
{
    PhysicsFixture fx;
    EventBus bus;
    fx.world.setEventBus(bus);
    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) { events.push_back(e); });

    auto chain = makeStaticFloor({0.0f, 0.0f}, {1.0f, 1.0f});
    auto* cc = chain->getComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::EdgeChain;
    cc->vertices = {{2.0f, 0.4f}, {0.3f, 0.0f}, {-0.3f, 0.0f}, {-2.0f, 0.4f}};
    cc->isSensor = true;
    auto box = makeDynamic({0.0f, 2.0f});
    ASSERT_FALSE(fx.system.ensureBody(*chain).IsInvalid());
    fx.system.ensureBody(*box);
    fx.step(1.0f / 60.0f, 180);  // falls through the chain

    ASSERT_EQ(events.size(), 2u);
    EXPECT_TRUE(events[0].isEnter);
    EXPECT_FALSE(events[1].isEnter);
    EXPECT_TRUE(events[1].isTrigger);
}

TEST(PhysicsWorldCreateBody, KeepsTheAllowedDegreesOfFreedom)
{
    PhysicsFixture fx;
    JPH::BodyCreationSettings settings(new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f)),
                                       JPH::RVec3(0.0f, 5.0f, 2.0f), JPH::Quat::sIdentity(),
                                       JPH::EMotionType::Dynamic, ObjectLayers::DYNAMIC);
    settings.mAllowedDOFs = JPH::EAllowedDOFs::Plane2D;
    settings.mLinearVelocity = JPH::Vec3(1.0f, 0.0f, 4.0f);
    const JPH::BodyID id = fx.world.createBody(settings);
    ASSERT_FALSE(id.IsInvalid());
    fx.step(1.0f / 60.0f, 30);

    const glm::vec3 position = fx.world.getBodyPosition(id);
    EXPECT_GT(position.x, 0.2f) << "the body was not awake";
    EXPECT_LT(position.y, 4.5f);
    EXPECT_NEAR(position.z, 2.0f, 1e-4f) << "the body left its plane";
}
