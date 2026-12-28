// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_destruction_system.cpp
/// @brief 3D_E-1255: breakable objects through the engine path: physics hits,
///        the DestructionSystem, Play and Stop, saving, and Add Component.
#include "alloc_counter.h"
#include "gl_test_fixture.h"

#include "core/demo_breakables.h"
#include "core/engine.h"
#include "core/logger.h"
#include "core/system_events.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "editor/scene_serializer.h"
#include "environment/foliage_manager.h"
#include "physics/breakable_component.h"
#include "physics/collision_event.h"
#include "physics/jolt_helpers.h"
#include "physics/rigid_body.h"
#include "resource/resource_manager.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "scripting/action_nodes.h"
#include "scripting/node_type_registry.h"
#include "scripting/script_context.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "systems/destruction_system.h"
#include "utils/entity_serializer.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace Vestige::Test
{
namespace
{

constexpr float DT = 1.0f / 60.0f;

/// Keeps the workers that cut pieces busy until release(), so a cut asked for
/// meanwhile has not run yet.
class HeldWorkers
{
public:
    explicit HeldWorkers(JobSystem& jobs)
    {
        for (int i = 0; i < jobs.maxBackgroundInFlight(); ++i)
        {
            jobs.submitBackground([held = m_held]()
            {
                while (held->load())
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            });
        }
    }
    ~HeldWorkers() { release(); }
    HeldWorkers(const HeldWorkers&) = delete;
    HeldWorkers& operator=(const HeldWorkers&) = delete;

    void release() { m_held->store(false); }

private:
    std::shared_ptr<std::atomic<bool>> m_held = std::make_shared<std::atomic<bool>>(true);
};

/// An engine with physics and the DestructionSystem, stepped the way
/// Engine::run does it.
class DestructionTest : public GLTestFixture
{
protected:
    Engine m_engine;
    ResourceManager m_resources;
    DestructionSystem* m_system = nullptr;
    Scene* m_scene = nullptr;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_engine.getSceneManager().attachEventBus(m_engine.getEventBus());
        m_scene = m_engine.getSceneManager().createScene("Breaking");
        m_engine.getSceneManager().setActiveScene("Breaking");
        ASSERT_TRUE(m_engine.getPhysicsWorld().initialize());
        m_engine.getPhysicsWorld().setEventBus(m_engine.getEventBus());
        m_system = m_engine.getSystemRegistry().registerSystem<DestructionSystem>();
        ASSERT_TRUE(m_engine.getSystemRegistry().initializeAll(m_engine));
        m_engine.getSystemRegistry().subscribeSceneEvents(m_engine.getEventBus());
    }

    void TearDown() override
    {
        if (!m_system)
        {
            return;
        }
        m_engine.getSystemRegistry().shutdownAll();
        m_engine.getSystemRegistry().clear();
        {
            Scene::Replacement empty(*m_scene);  // bodies go before their world
        }
        m_engine.getPhysicsWorld().shutdown();
    }

    void frame(float dt = DT)
    {
        m_engine.getJobSystem().drainMainThreadQueue();
        m_engine.getSceneManager().update(dt);
        m_engine.syncPhysicsToScene(*m_scene);
        m_engine.getPhysicsWorld().update(dt);
        m_engine.getSystemRegistry().updateAll(dt);
    }

    void frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            frame();
        }
    }

    /// Runs frames of no length until every breakable has its pieces, or a
    /// reason for having none. They are cut on real worker threads.
    void cutPieces()
    {
        for (int i = 0; i < 5000; ++i)
        {
            frame(0.0f);
            bool waiting = false;
            m_scene->forEachEntity([&waiting](Entity& entity)
            {
                const auto* breakable = entity.getComponent<BreakableComponent>();
                waiting = waiting || (breakable && !breakable->isFractured()
                    && (breakable->getStatus() == FractureStatus::NotPrepared
                        || breakable->getStatus() == FractureStatus::Preparing));
            });
            if (!waiting)
            {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        FAIL() << "the pieces were never cut";
    }

    Entity* addSolid(const std::string& name, const glm::vec3& position, const glm::vec3& size,
                     BodyMotionType motion, float mass = 1.0f)
    {
        Entity* entity = m_scene->createEntity(name);
        entity->transform.position = position;
        entity->transform.scale = size;
        entity->addComponent<MeshRenderer>(m_resources.getCubeMesh(),
                                           m_resources.createMaterial("mat_" + name));
        auto* body = entity->addComponent<RigidBody>();
        body->motionType = motion;
        body->shapeSize = 0.5f * size;
        body->mass = mass;
        return entity;
    }

    /// A 1 m crate hanging still (no gravity needed: static) that breaks at 50 N*s.
    Entity* addCrate(BodyMotionType motion = BodyMotionType::STATIC)
    {
        Entity* crate = addSolid("Crate", glm::vec3(0.0f, 5.0f, 0.0f), glm::vec3(1.0f), motion,
                                 500.0f);
        crate->addComponent<BreakableComponent>();
        return crate;
    }

    /// A 10 kg ball going up into the crate's underside at @p speed.
    Entity* throwBall(float speed)
    {
        Entity* ball = addSolid("Ball", glm::vec3(0.0f, 4.0f, 0.0f), glm::vec3(0.4f),
                                BodyMotionType::DYNAMIC, 10.0f);
        m_scene->update(0.0f);
        auto* body = ball->getComponent<RigidBody>();
        body->createBody(m_engine.getPhysicsWorld());
        m_engine.getPhysicsWorld().getBodyInterface().SetLinearVelocity(
            body->getBodyId(), JPH::Vec3(0.0f, speed, 0.0f));
        return ball;
    }

    std::vector<Entity*> pieces()
    {
        std::vector<Entity*> found;
        for (const auto& child : m_scene->getRoot()->getChildren())
        {
            if (child->isTransient())
            {
                found.push_back(child.get());
            }
        }
        return found;
    }

    Entity* named(const std::string& name)
    {
        for (const auto& child : m_scene->getRoot()->getChildren())
        {
            if (child->getName() == name)
            {
                return child.get();
            }
        }
        return nullptr;
    }

    static BreakableComponent& breakableOf(Entity& entity)
    {
        return *entity.getComponent<BreakableComponent>();
    }

    glm::vec3 velocityOf(const Entity& entity)
    {
        return toGlm(m_engine.getPhysicsWorld().getBodyInterface().GetLinearVelocity(
            entity.getComponent<RigidBody>()->getBodyId()));
    }

    /// Every physics body that stands for this entity.
    std::vector<JPH::BodyID> bodiesOf(std::uint32_t entityId)
    {
        const PhysicsWorld& world = m_engine.getPhysicsWorld();
        JPH::BodyIDVector all;
        world.getSystem()->GetBodies(all);
        std::vector<JPH::BodyID> found;
        for (const JPH::BodyID id : all)
        {
            if (world.getBodyEntity(id) == entityId)
            {
                found.push_back(id);
            }
        }
        return found;
    }

    glm::vec3 centreOfMassOfPieces()
    {
        glm::vec3 weighted(0.0f);
        float mass = 0.0f;
        for (const Entity* piece : pieces())
        {
            const float m = piece->getComponent<RigidBody>()->mass;
            weighted += m * piece->getWorldPosition();
            mass += m;
        }
        return weighted / mass;
    }

    void setPlaying(bool playing)
    {
        m_engine.getEventBus().publish(ScenePlaybackChangedEvent(playing));
    }
};

// A 10 kg ball at 8 m/s hits with 80 N*s: more than the crate's 50.
TEST_F(DestructionTest, AHardHitShattersIt)
{
    Entity* crate = addCrate();
    breakableOf(*crate).insideMaterial = std::make_shared<Material>();
    breakableOf(*crate).insideMaterial->name = "Inside";
    const std::uint32_t crateId = crate->getId();
    cutPieces();
    ASSERT_EQ(breakableProblem(*crate), nullptr) << breakableProblem(*crate);
    const std::size_t pieceCount = breakableOf(*crate).getPieces().size();

    throwBall(8.0f);
    frames(10);

    ASSERT_EQ(m_scene->findEntityById(crateId), crate) << "the broken entity itself stays";
    ASSERT_TRUE(breakableOf(*crate).isFractured()) << "the hit did not break it";
    EXPECT_FALSE(crate->getComponent<MeshRenderer>()->isEnabled());
    EXPECT_FALSE(crate->getComponent<RigidBody>()->hasBody());

    const std::vector<Entity*> broken = pieces();
    ASSERT_EQ(broken.size(), pieceCount);
    ASSERT_GE(broken.size(), 2u);
    float mass = 0.0f;
    bool anyInside = false;
    for (Entity* piece : broken)
    {
        auto* renderer = piece->getComponent<MeshRenderer>();
        if (renderer)
        {
            EXPECT_GT(renderer->getMesh()->getIndexCount(), 0u);
            EXPECT_EQ(renderer->getMaterial(), crate->getComponent<MeshRenderer>()->getMaterial());
        }
        for (const auto& child : piece->getChildren())
        {
            EXPECT_EQ(child->getComponent<MeshRenderer>()->getMaterial(),
                      breakableOf(*crate).insideMaterial);
            anyInside = true;
        }
        auto* body = piece->getComponent<RigidBody>();
        ASSERT_TRUE(body && body->hasBody());
        EXPECT_EQ(body->shapeType, CollisionShapeType::CONVEX_HULL);
        EXPECT_EQ(m_engine.getPhysicsWorld().getBodyInterface().GetMotionQuality(body->getBodyId()),
                  JPH::EMotionQuality::Discrete)
            << "a sweep for each of many small pieces";
        mass += body->mass;
    }
    EXPECT_TRUE(anyInside) << "no cut faces with the inside material";
    EXPECT_NEAR(mass, 500.0f, 5.0f) << "500 kg/m3 times 1 cubic metre";
}

// The same ball, slower, hits with about 44: it bounces off.
TEST_F(DestructionTest, AWeakHitDoesNot)
{
    Entity* crate = addCrate();
    cutPieces();
    int hits = 0;
    float impulse = 0.0f;
    m_engine.getEventBus().subscribe<CollisionEvent>([&](const CollisionEvent& e)
    {
        ++hits;
        impulse = std::max(impulse, e.impulse);
    });
    throwBall(5.0f);  // gravity slows it a little on the way up
    frames(20);
    ASSERT_GT(hits, 0) << "the ball missed";
    EXPECT_GT(impulse, 20.0f);
    EXPECT_LT(impulse, 50.0f);
    EXPECT_FALSE(breakableOf(*crate).isFractured());
    EXPECT_TRUE(pieces().empty());
}

// A falling, spinning object breaks: its pieces go on falling and share the
// push, so their total momentum is the object's plus the impulse.
TEST_F(DestructionTest, PiecesKeepTheMotionAndShareThePush)
{
    Entity* crate = addCrate(BodyMotionType::DYNAMIC);
    breakableOf(*crate).fragmentMassDensity = 100.0f;  // for fixed objects only
    cutPieces();
    auto& bodies = m_engine.getPhysicsWorld().getBodyInterface();
    const JPH::BodyID id = crate->getComponent<RigidBody>()->getBodyId();
    bodies.SetLinearAndAngularVelocity(id, JPH::Vec3(2.0f, -3.0f, 0.0f), JPH::Vec3(0.0f, 4.0f, 0.0f));

    const glm::vec3 push(1000.0f, 0.0f, 0.0f);
    const glm::vec3 middle = crate->getWorldPosition();
    m_system->breakEntity(crate->getId(), crate->getWorldPosition() - glm::vec3(0.5f, 0.0f, 0.0f), push);
    m_engine.getSystemRegistry().updateAll(DT);  // no physics step in between

    ASSERT_FALSE(pieces().empty());
    glm::vec3 momentum(0.0f);
    float mass = 0.0f;
    float nearSpeed = 0.0f;
    float farSpeed = 1e9f;
    for (Entity* piece : pieces())
    {
        const float m = piece->getComponent<RigidBody>()->mass;
        momentum += m * velocityOf(*piece);
        mass += m;
        const glm::vec3 spin = glm::cross(glm::vec3(0.0f, 4.0f, 0.0f),
                                          piece->getWorldPosition() - middle);
        nearSpeed = std::max(nearSpeed, (velocityOf(*piece) - spin).x);
        farSpeed = std::min(farSpeed, (velocityOf(*piece) - spin).x);
        EXPECT_NEAR(toGlm(bodies.GetAngularVelocity(piece->getComponent<RigidBody>()->getBodyId())).y,
                    4.0f, 1e-3f);
    }
    EXPECT_NEAR(mass, 500.0f, 0.5f) << "the pieces weigh what the crate did";
    const glm::vec3 expected = 500.0f * glm::vec3(2.0f, -3.0f, 0.0f) + push;
    EXPECT_NEAR(glm::distance(momentum, expected), 0.0f, 0.02f * glm::length(expected));
    EXPECT_GT(nearSpeed, farSpeed + 0.5f) << "every piece got the same speed";
}

// Pieces flying off a fixed object must not outrun what hit it.
TEST_F(DestructionTest, PiecesOfAFixedObjectDoNotOutrunTheStriker)
{
    Entity* crate = addCrate();
    breakableOf(*crate).fragmentMassDensity = 1.0f;  // 1 kg in all, hit by 10 kg
    breakableOf(*crate).breakImpulse = 10.0f;
    cutPieces();
    throwBall(8.0f);
    for (int i = 0; i < 20 && pieces().empty(); ++i)
    {
        frame();
    }
    ASSERT_FALSE(pieces().empty());
    glm::vec3 momentum(0.0f);
    float mass = 0.0f;
    for (Entity* piece : pieces())
    {
        const float m = piece->getComponent<RigidBody>()->mass;
        momentum += m * velocityOf(*piece);
        mass += m;
    }
    EXPECT_GT(momentum.y / mass, 1.0f);
    EXPECT_LE(momentum.y / mass, 8.0f);
}

// A vase on a table, hit from above: the table took the push, so the pieces
// must neither jump up as if the vase had been falling, nor get the push a
// second time.
TEST_F(DestructionTest, ARestingObjectHitFromAboveKeepsItsOwnMotion)
{
    addSolid("Table", glm::vec3(0.0f, 4.0f, 0.0f), glm::vec3(4.0f, 1.0f, 4.0f),
             BodyMotionType::STATIC);
    Entity* vase = addSolid("Vase", glm::vec3(0.0f, 5.0f, 0.0f), glm::vec3(1.0f),
                            BodyMotionType::DYNAMIC, 20.0f);
    vase->addComponent<BreakableComponent>();
    cutPieces();
    frames(5);
    ASSERT_FALSE(breakableOf(*vase).isFractured());
    Entity* ball = addSolid("Ball", glm::vec3(0.0f, 6.0f, 0.0f), glm::vec3(0.4f),
                            BodyMotionType::DYNAMIC, 40.0f);
    m_scene->update(0.0f);
    auto* body = ball->getComponent<RigidBody>();
    body->createBody(m_engine.getPhysicsWorld());
    m_engine.getPhysicsWorld().getBodyInterface().SetLinearVelocity(
        body->getBodyId(), JPH::Vec3(0.0f, -8.0f, 0.0f));
    // Events go out after the physics step, before the vase is broken.
    float vaseSpeed = 1e9f;
    m_engine.getEventBus().subscribe<CollisionEvent>([&](const CollisionEvent& e)
    {
        if (e.isEnter && (e.entityA == ball->getId() || e.entityB == ball->getId())
            && vase->getComponent<RigidBody>()->hasBody())
        {
            vaseSpeed = velocityOf(*vase).y;
        }
    });
    for (int i = 0; i < 20 && pieces().empty(); ++i)
    {
        frame();
    }
    ASSERT_FALSE(pieces().empty());
    float momentum = 0.0f;
    float mass = 0.0f;
    for (Entity* piece : pieces())
    {
        momentum += piece->getComponent<RigidBody>()->mass * velocityOf(*piece).y;
        mass += piece->getComponent<RigidBody>()->mass;
    }
    // The push alone would move the vase's 20 kg at over 5 m/s.
    EXPECT_NEAR(vaseSpeed, 0.0f, 1.0f) << "the table did not take the push";
    EXPECT_NEAR(momentum / mass, vaseSpeed, 0.05f) << "m/s upward";
}

// A body stands for its object's mesh, so the mesh has no static box as well. One
// whose body could not be made (Jolt takes no box this thin) keeps its box.
TEST_F(DestructionTest, ABodysMeshIsNotAlsoAStaticBox)
{
    Entity* moving = addSolid("Moving", glm::vec3(0.0f, 5.0f, 0.0f), glm::vec3(1.0f),
                              BodyMotionType::DYNAMIC);
    auto carried = std::make_unique<Entity>("Carried");
    carried->addComponent<MeshRenderer>(m_resources.getCubeMesh(), nullptr);
    m_scene->registerEntityRecursive(moving->addChild(std::move(carried)));
    addSolid("Fixed", glm::vec3(9.0f, 5.0f, 0.0f), glm::vec3(1.0f), BodyMotionType::STATIC);
    Entity* plain = m_scene->createEntity("Plain");
    plain->addComponent<MeshRenderer>(m_resources.getCubeMesh(), nullptr);
    addSolid("Thin", glm::vec3(18.0f, 5.0f, 0.0f), glm::vec3(1.0f, 0.02f, 1.0f),
             BodyMotionType::DYNAMIC);
    frame(0.0f);

    std::vector<AABB> boxes;
    std::vector<BodyTag> tags;
    m_scene->collectColliders(boxes, tags);
    EXPECT_EQ(boxes.size(), 2u) << "only Plain and Thin have no body of their own";
    EXPECT_EQ(tags.size(), boxes.size());

    std::vector<AABB> walkerBoxes;
    m_scene->collectColliders(walkerBoxes);
    EXPECT_EQ(walkerBoxes.size(), 5u) << "the walker without physics still needs them all";
}

// An object just given its body still has the box of its mesh as well. The pieces
// must not start inside either, also while something else on the move keeps the
// boxes from being rebuilt.
TEST_F(DestructionTest, AFixedObjectsMeshBoxGoesTheMomentItBreaks)
{
    Entity* crate = addCrate();
    const std::uint32_t crateId = crate->getId();
    Entity* postEntity = m_scene->createEntity("Post");
    postEntity->addComponent<MeshRenderer>(m_resources.getCubeMesh(), nullptr);
    postEntity->transform.position = glm::vec3(9.0f, 5.0f, 0.0f);
    const std::uint32_t postId = postEntity->getId();
    Entity* cart = m_scene->createEntity("Cart");
    cart->addComponent<MeshRenderer>(m_resources.getCubeMesh(), nullptr);
    cart->transform.position = glm::vec3(20.0f, 5.0f, 0.0f);
    cutPieces();
    auto* body = crate->getComponent<RigidBody>();
    body->destroyBody();
    body->setEnabled(false);
    frames(3);
    ASSERT_EQ(bodiesOf(crateId).size(), 1u) << "the box of its mesh";
    const std::vector<JPH::BodyID> post = bodiesOf(postId);
    ASSERT_EQ(post.size(), 1u);
    body->setEnabled(true);
    cart->transform.position.x += 0.1f;
    frame();
    ASSERT_EQ(bodiesOf(crateId).size(), 2u) << "its body, and still the box";

    cart->transform.position.x += 0.1f;
    m_system->breakEntity(crateId, glm::vec3(0.0f), glm::vec3(0.0f));
    frame();
    ASSERT_FALSE(pieces().empty());
    EXPECT_TRUE(bodiesOf(crateId).empty()) << "the pieces are inside a solid box";
    EXPECT_EQ(bodiesOf(postId), post) << "every box was rebuilt for one break";

    frames(3);  // the cart stops: now they are rebuilt
    EXPECT_TRUE(bodiesOf(crateId).empty());
    EXPECT_EQ(bodiesOf(postId).size(), 1u);
}

// A static body stays where it was made. The object was moved since, in the
// editor or by a script, and breaks where it is seen.
TEST_F(DestructionTest, AMovedFixedObjectBreaksWhereItIs)
{
    Entity* crate = addCrate();
    cutPieces();
    crate->transform.position = glm::vec3(7.0f, 5.0f, 2.0f);
    crate->transform.rotation = glm::vec3(0.0f, 30.0f, 0.0f);
    frame();
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    m_system->update(DT);
    ASSERT_FALSE(pieces().empty());
    EXPECT_NEAR(glm::distance(centreOfMassOfPieces(), glm::vec3(7.0f, 5.0f, 2.0f)), 0.0f, 0.02f);
}

// A mirrored object's body is turned half a circle, because a rotation cannot
// mirror. The drawn mesh and the pieces must both undo that turn. A wedge shows
// it: its centre of mass is off-centre in Y and Z.
TEST_F(DestructionTest, AMirroredObjectIsDrawnAndBreaksAsItWasBuilt)
{
    Entity* ramp = addCrate(BodyMotionType::DYNAMIC);
    ramp->getComponent<MeshRenderer>()->setMesh(m_resources.getWedgeMesh());
    ramp->transform.scale = glm::vec3(-1.0f, 1.0f, 1.0f);
    ramp->transform.rotation = glm::vec3(0.0f, 30.0f, 0.0f);
    const glm::vec3 wedgeCentre(0.0f, -1.0f / 6.0f, -1.0f / 6.0f);
    const glm::vec3 built = glm::mat3(ramp->transform.getLocalMatrix()) * wedgeCentre;
    cutPieces();
    frames(3);
    const glm::vec3 drawn = glm::mat3(ramp->getWorldMatrix()) * wedgeCentre;
    EXPECT_NEAR(glm::distance(drawn, built), 0.0f, 1e-3f) << "drawn turned round";

    const glm::vec3 middle = m_engine.getPhysicsWorld().getBodyPosition(
        ramp->getComponent<RigidBody>()->getBodyId());
    m_system->breakEntity(ramp->getId(), middle, glm::vec3(0.0f));
    m_system->update(DT);
    ASSERT_FALSE(pieces().empty());
    EXPECT_NEAR(glm::distance(centreOfMassOfPieces() - middle, built), 0.0f, 0.02f)
        << "the pieces are turned round";
}

// Resting on the floor is no hit, whatever the object weighs. One step of
// gravity gives 2000 kg a momentum of over 300 N*s; the crate breaks at 50.
TEST_F(DestructionTest, AHeavyObjectDoesNotBreakByResting)
{
    addSolid("Floor", glm::vec3(0.0f, 4.0f, 0.0f), glm::vec3(4.0f, 1.0f, 4.0f),
             BodyMotionType::STATIC);
    Entity* crate = addCrate(BodyMotionType::DYNAMIC);
    crate->getComponent<RigidBody>()->mass = 2000.0f;
    cutPieces();
    int touches = 0;
    m_engine.getEventBus().subscribe<CollisionEvent>(
        [&touches](const CollisionEvent& e) { touches += e.isEnter ? 1 : 0; });
    frames(30);
    ASSERT_GT(touches, 0) << "it never touched the floor";
    EXPECT_FALSE(breakableOf(*crate).isFractured());
}

// Many breaks at once must not cost one long frame. They wait their turn.
TEST_F(DestructionTest, ManyBreaksAreSpreadOverFramesInOrder)
{
    std::vector<Entity*> crates;
    for (int i = 0; i < 6; ++i)
    {
        crates.push_back(addCrate());
        crates.back()->transform.position.x = 3.0f * static_cast<float>(i);
        breakableOf(*crates.back()).fragmentCount = 20;
    }
    cutPieces();
    for (const Entity* crate : crates)
    {
        m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    }
    std::size_t before = 0;
    for (std::size_t i = 0; i < crates.size(); ++i)
    {
        frame();
        const std::size_t now = pieces().size();
        EXPECT_LE(now - before, DestructionSystem::MAX_PIECES_PER_FRAME) << "frame " << i;
        before = now;
        for (std::size_t c = 1; c < crates.size(); ++c)
        {
            EXPECT_TRUE(!breakableOf(*crates[c]).isFractured()
                        || breakableOf(*crates[c - 1]).isFractured())
                << "crate " << c << " jumped the queue";
        }
        if (i == 0)
        {
            EXPECT_TRUE(breakableOf(*crates.front()).isFractured()) << "the first must not wait";
        }
    }
    EXPECT_TRUE(breakableOf(*crates.back()).isFractured()) << "never got its turn";
}

// Refused, not passed to the physics engine. No physics step here: should this
// fail, the pieces have NaN speeds.
TEST_F(DestructionTest, ABreakThatIsNotFiniteIsRefused)
{
    Entity* crate = addCrate();
    cutPieces();
    const float infinite = std::numeric_limits<float>::infinity();
    const float notANumber = std::numeric_limits<float>::quiet_NaN();
    const std::uint32_t id = crate->getId();
    m_system->breakEntity(id, glm::vec3(0.0f), glm::vec3(0.0f, notANumber, 0.0f));
    m_system->breakEntity(id, glm::vec3(0.0f), glm::vec3(infinite, 0.0f, 0.0f));
    m_system->breakEntity(id, glm::vec3(0.0f, 0.0f, notANumber), glm::vec3(0.0f));
    m_system->breakEntity(id, glm::vec3(-infinite, 0.0f, 0.0f), glm::vec3(0.0f));
    m_system->update(DT);
    EXPECT_FALSE(breakableOf(*crate).isFractured());
}

// The largest push a script can name, from as far off, gives a fast piece: not
// an infinite speed, which Jolt would turn into a standstill.
TEST_F(DestructionTest, AHugePushStopsAtTheFastestABodyCanGo)
{
    Entity* crate = addCrate();
    cutPieces();
    m_system->breakEntity(crate->getId(), glm::vec3(-1e30f, 0.0f, 0.0f),
                          glm::vec3(1e38f, 0.0f, 0.0f));
    m_system->update(DT);
    ASSERT_FALSE(pieces().empty());
    for (const Entity* piece : pieces())
    {
        EXPECT_NEAR(velocityOf(*piece).x, 500.0f, 0.5f);
    }
}

TEST_F(DestructionTest, PiecesGoAfterTheirLifetime)
{
    Entity* crate = addCrate();
    breakableOf(*crate).fragmentLifetime = 0.5f;
    cutPieces();
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frame();
    ASSERT_FALSE(pieces().empty());

    m_engine.getPhysicsWorld().setPaused(true);
    frames(60);
    EXPECT_FALSE(pieces().empty()) << "pieces went while the game was paused";
    m_engine.getPhysicsWorld().setPaused(false);

    frames(25);
    EXPECT_FALSE(pieces().empty()) << "gone too soon";
    frames(10);
    EXPECT_TRUE(pieces().empty());
    EXPECT_EQ(m_system->livePieceCount(), 0u);
}

// 3D_E-1806: a fixed object that sets no bounce has none, but its pieces move.
TEST_F(DestructionTest, PiecesOfAFixedObjectBounceAsMovingThingsDo_1806)
{
    Entity* crate = addCrate();
    cutPieces();
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frame();
    ASSERT_FALSE(pieces().empty());
    for (const Entity* piece : pieces())
    {
        EXPECT_FLOAT_EQ(m_engine.getPhysicsWorld().getBodyInterface().GetRestitution(
                            piece->getComponent<RigidBody>()->getBodyId()),
                        0.3f);
    }
}

// Breaking again and again cannot fill the scene.
TEST_F(DestructionTest, TheNumberOfPiecesIsBounded)
{
    std::vector<std::uint32_t> crates;
    for (int i = 0; i < 12; ++i)
    {
        Entity* crate = addCrate();
        crate->transform.position.x = 3.0f * static_cast<float>(i);
        breakableOf(*crate).fragmentCount = 20;
        crates.push_back(crate->getId());
    }
    cutPieces();
    std::uint32_t firstPiece = 0;
    for (const std::uint32_t id : crates)
    {
        m_system->breakEntity(id, glm::vec3(0.0f), glm::vec3(0.0f));
        frame();
        ASSERT_FALSE(pieces().empty());
        firstPiece = firstPiece ? firstPiece : pieces().front()->getId();
        EXPECT_LE(pieces().size(), DestructionSystem::MAX_LIVE_PIECES);
    }
    EXPECT_GT(pieces().size(), DestructionSystem::MAX_LIVE_PIECES / 2);
    EXPECT_EQ(m_scene->findEntityById(firstPiece), nullptr) << "the oldest go first";
    EXPECT_EQ(m_system->livePieceCount(), pieces().size());
}

// Broken in the first frame, before its pieces were cut: it breaks when they are.
TEST_F(DestructionTest, ABreakBeforeThePiecesAreCutWaitsForThem)
{
    Entity* crate = addCrate();
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frame(0.0f);
    EXPECT_FALSE(breakableOf(*crate).isFractured());
    cutPieces();
    frame();
    EXPECT_TRUE(breakableOf(*crate).isFractured());
    EXPECT_FALSE(pieces().empty());
}

// A hit then is over by the time they are: the object must not fall apart later
// with nothing touching it.
TEST_F(DestructionTest, AHitBeforeThePiecesAreCutIsForgotten)
{
    HeldWorkers held(m_engine.getJobSystem());
    Entity* crate = addCrate();
    frame(0.0f);
    ASSERT_EQ(breakableOf(*crate).getStatus(), FractureStatus::Preparing);
    CollisionEvent hit;
    hit.entityB = crate->getId();
    hit.point = crate->getWorldPosition();
    hit.normal = glm::vec3(0.0f, 1.0f, 0.0f);
    hit.approachSpeed = 8.0f;
    hit.impulse = 1000.0f;
    m_engine.getEventBus().publish(hit);
    frame(0.0f);

    held.release();
    cutPieces();
    frames(3);
    EXPECT_FALSE(breakableOf(*crate).isFractured()) << "broke by itself";
    m_engine.getEventBus().publish(hit);
    frame();
    EXPECT_TRUE(breakableOf(*crate).isFractured()) << "the same hit breaks it now";
}

// Reading a mesh back and uploading its pieces wait for the GPU, so one object
// does one of them per frame. Each shows as a change of status.
TEST_F(DestructionTest, OneObjectUsesTheGpuPerFrame)
{
    const Entity* const crates[] = {addCrate(), addCrate(), addCrate()};
    FractureStatus before[] = {FractureStatus::NotPrepared, FractureStatus::NotPrepared,
                               FractureStatus::NotPrepared};
    int changes = 0;
    for (int i = 0; i < 5000 && changes < 6; ++i)
    {
        frame(0.0f);
        int inThisFrame = 0;
        for (std::size_t c = 0; c < 3; ++c)
        {
            const FractureStatus now =
                crates[c]->getComponent<BreakableComponent>()->getStatus();
            inThisFrame += now != before[c] ? 1 : 0;
            before[c] = now;
        }
        EXPECT_LE(inThisFrame, 1) << "frame " << i;
        changes += inThisFrame;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(changes, 6) << "each crate is read back once and uploaded once";
}

// The worker still cuts for an object that is gone. The sanitizer build is what
// sees it touch freed memory.
TEST_F(DestructionTest, AnObjectDeletedDuringItsCutIsNotMissed)
{
    {
        HeldWorkers held(m_engine.getJobSystem());
        const int others = BreakableComponent::liveCount();
        Entity* crate = addCrate();
        frame(0.0f);
        ASSERT_EQ(breakableOf(*crate).getStatus(), FractureStatus::Preparing);
        ASSERT_TRUE(m_scene->removeEntity(crate->getId()));
        EXPECT_EQ(BreakableComponent::liveCount(), others);
        frame(0.0f);
    }
    // Cut after the deleted one's.
    Entity* next = addCrate();
    cutPieces();
    EXPECT_EQ(breakableOf(*next).getStatus(), FractureStatus::Ready);
}

// Nothing breaks in the editor's Edit mode.
TEST_F(DestructionTest, NothingBreaksInEditMode)
{
    setPlaying(false);
    Entity* crate = addCrate();
    cutPieces();
    EXPECT_EQ(breakableOf(*crate).getStatus(), FractureStatus::Ready)
        << "the Inspector shows the status in Edit mode";
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    throwBall(8.0f);
    frames(20);
    EXPECT_FALSE(breakableOf(*crate).isFractured());
}

TEST_F(DestructionTest, StopBringsItBackWithoutPieces)
{
    PlaySession session(m_engine.getSceneManager(), m_resources, m_engine.getPhysicsWorld());
    session.attach(m_engine.getEventBus());
    setPlaying(false);
    const std::uint32_t crateId = addCrate()->getId();
    cutPieces();

    setPlaying(true);
    m_system->breakEntity(crateId, glm::vec3(0.0f), glm::vec3(0.0f));
    frames(3);
    ASSERT_TRUE(breakableOf(*m_scene->findEntityById(crateId)).isFractured());
    ASSERT_FALSE(pieces().empty());

    setPlaying(false);
    cutPieces();
    Entity* crate = m_scene->findEntityById(crateId);
    ASSERT_NE(crate, nullptr);
    EXPECT_TRUE(pieces().empty());
    EXPECT_EQ(m_system->livePieceCount(), 0u);
    EXPECT_FALSE(breakableOf(*crate).isFractured());
    EXPECT_TRUE(crate->getComponent<MeshRenderer>()->isEnabled());
    EXPECT_EQ(breakableProblem(*crate), nullptr);

    // And it breaks again on the next Play.
    setPlaying(true);
    m_system->breakEntity(crateId, glm::vec3(0.0f), glm::vec3(0.0f));
    frames(3);
    EXPECT_FALSE(pieces().empty());
}

// A scene saved in the middle of Play holds the whole object and no pieces.
TEST_F(DestructionTest, PiecesAreNeverSaved)
{
    Entity* crate = addCrate();
    breakableOf(*crate).insideMaterial = std::make_shared<Material>();
    cutPieces();
    const std::string before = SceneSerializer::serializeToString(*m_scene, m_resources);
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frames(2);
    ASSERT_FALSE(pieces().empty());
    const auto entities = [](const std::string& text)
    {
        return nlohmann::json::parse(text)["entities"];
    };
    EXPECT_EQ(entities(SceneSerializer::serializeToString(*m_scene, m_resources)),
              entities(before));
}

// Loading another scene while pieces fly and a break waits leaves nothing behind.
TEST_F(DestructionTest, ReplacingTheSceneDropsEverything)
{
    Entity* crate = addCrate();
    cutPieces();
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frame();
    ASSERT_GT(m_system->livePieceCount(), 0u);
    Entity* second = addCrate();
    m_system->breakEntity(second->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    {
        Scene::Replacement replacement(*m_scene);
        m_scene->createEntity("Opened");
    }
    EXPECT_EQ(m_system->livePieceCount(), 0u);
    frames(3);
    EXPECT_EQ(m_scene->getRoot()->getChildren().size(), 1u);
}

// A new size needs new pieces; turning the object does not.
TEST_F(DestructionTest, PiecesFollowTheObjectsSize)
{
    setPlaying(false);
    Entity* crate = addCrate();
    cutPieces();
    const auto total = [&]()
    {
        float volume = 0.0f;
        for (const BreakablePiece& piece : breakableOf(*crate).getPieces())
        {
            volume += piece.volume;
        }
        return volume;
    };
    ASSERT_NEAR(total(), 1.0f, 0.01f);
    const Mesh* first = breakableOf(*crate).getPieces().front().outer.get();

    crate->transform.rotation = glm::vec3(20.0f, 30.0f, 40.0f);
    cutPieces();
    EXPECT_EQ(breakableOf(*crate).getPieces().front().outer.get(), first) << "cut again for a turn";

    crate->transform.scale = glm::vec3(2.0f, 1.0f, 1.0f);
    cutPieces();
    EXPECT_NEAR(total(), 2.0f, 0.02f);
}

// One object is served per frame, so the second one's change waits a frame.
// Changed back meanwhile, it must not wait for ever.
TEST_F(DestructionTest, ASizeChangedAndChangedBackIsCutAgain)
{
    Entity* first = addCrate();
    Entity* second = addCrate();
    cutPieces();
    for (const float size : {2.0f, 1.0f})
    {
        first->transform.scale.x = size;
        second->transform.scale.x = size;
        frame(0.0f);
    }
    cutPieces();
    EXPECT_EQ(breakableOf(*second).getStatus(), FractureStatus::Ready);
}

// What the Inspector shows, and what breaking such an object does: nothing.
TEST_F(DestructionTest, TheReasonItWillNotBreakIsShown)
{
    const auto says = [](const Entity& entity, const std::string& text)
    {
        const char* problem = breakableProblem(entity);
        return problem != nullptr && std::string(problem).find(text) != std::string::npos;
    };
    Entity* crate = addCrate();
    EXPECT_TRUE(says(*crate, "Cutting"));
    cutPieces();
    EXPECT_EQ(breakableProblem(*crate), nullptr);
    breakableOf(*crate).setEnabled(false);
    EXPECT_TRUE(says(*crate, "switched off"));

    Entity* noBody = m_scene->createEntity("No body");
    noBody->addComponent<MeshRenderer>(m_resources.getCubeMesh(), nullptr);
    noBody->addComponent<BreakableComponent>();
    Entity* noMesh = m_scene->createEntity("No mesh");
    noMesh->addComponent<BreakableComponent>();

    // An L of two boxes: dented.
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    m_resources.getCubeMesh()->readGeometry(vertices, indices);
    ASSERT_EQ(indices.size(), 36u);
    const std::size_t corners = vertices.size();
    const std::size_t count = indices.size();
    for (std::size_t i = 0; i < corners; ++i)
    {
        Vertex moved = vertices[i];
        moved.position += glm::vec3(1.0f, 1.0f, 0.0f);
        vertices.push_back(moved);
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        indices.push_back(indices[i] + static_cast<std::uint32_t>(corners));
    }
    auto dented = std::make_shared<Mesh>();
    dented->upload(vertices, indices);
    Entity* concave = addSolid("Concave", glm::vec3(5.0f), glm::vec3(1.0f), BodyMotionType::STATIC);
    concave->getComponent<MeshRenderer>()->setMesh(dented);
    concave->addComponent<BreakableComponent>();
    cutPieces();

    EXPECT_TRUE(says(*noBody, "RigidBody"));
    EXPECT_TRUE(says(*noMesh, "no mesh"));
    EXPECT_TRUE(says(*concave, "not convex"));

    m_system->breakEntity(concave->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frames(2);
    EXPECT_FALSE(breakableOf(*concave).isFractured());
    EXPECT_TRUE(concave->getComponent<MeshRenderer>()->isEnabled());
    EXPECT_TRUE(pieces().empty());
}

TEST_F(DestructionTest, AddComponentAndSaveRoundTrip)
{
    Entity* crate = m_scene->createEntity("Crate");
    ASSERT_TRUE(AddComponent::addByName("Breakable", *crate, m_resources));
    auto* breakable = crate->getComponent<BreakableComponent>();
    ASSERT_NE(breakable, nullptr);
    breakable->breakImpulse = 12.5f;
    breakable->fragmentCount = 17;
    breakable->fragmentLifetime = 3.25f;
    breakable->fragmentMassDensity = 1200.0f;
    breakable->insideMaterial = std::make_shared<Material>();
    breakable->insideMaterial->setType(MaterialType::PBR);
    breakable->insideMaterial->setAlbedo(glm::vec3(0.25f, 0.5f, 0.75f));

    const nlohmann::json saved = EntitySerializer::serializeEntity(*crate, m_resources);
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto* copy = loaded->getComponent<BreakableComponent>();
    ASSERT_NE(copy, nullptr) << "not saved or not loaded";
    EXPECT_FLOAT_EQ(copy->breakImpulse, 12.5f);
    EXPECT_EQ(copy->fragmentCount, 17);
    EXPECT_FLOAT_EQ(copy->fragmentLifetime, 3.25f);
    EXPECT_FLOAT_EQ(copy->fragmentMassDensity, 1200.0f);
    ASSERT_NE(copy->insideMaterial, nullptr);
    EXPECT_EQ(copy->insideMaterial->getAlbedo(), glm::vec3(0.25f, 0.5f, 0.75f));
}

TEST_F(DestructionTest, ABadSceneFileCannotSetAbsurdValues)
{
    Entity* crate = m_scene->createEntity("Crate");
    ASSERT_TRUE(AddComponent::addByName("Breakable", *crate, m_resources));
    nlohmann::json saved = EntitySerializer::serializeEntity(*crate, m_resources);
    nlohmann::json& fields = saved["components"]["Breakable"];
    ASSERT_TRUE(fields.is_object());
    fields = {{"breakImpulse", -5.0}, {"fragmentCount", 2000000000}, {"fragmentLifetime", 1e300},
              {"fragmentMassDensity", -3.0}, {"insideMaterial", 7}};
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto* breakable = loaded->getComponent<BreakableComponent>();
    ASSERT_NE(breakable, nullptr);
    EXPECT_FLOAT_EQ(breakable->breakImpulse, 0.0f);
    EXPECT_EQ(breakable->fragmentCount, BreakableComponent::MAX_PIECES);
    EXPECT_FLOAT_EQ(breakable->fragmentLifetime, 5.0f);
    EXPECT_FLOAT_EQ(breakable->fragmentMassDensity, BreakableComponent::MIN_DENSITY);
    EXPECT_EQ(breakable->insideMaterial, nullptr);
}

TEST_F(DestructionTest, AScriptCanBreakIt)
{
    Entity* crate = addCrate();
    cutPieces();
    NodeTypeRegistry nodes;
    registerActionNodeTypes(nodes);
    ScriptGraph graph;
    const std::uint32_t node = graph.addNode("BreakObject");
    ScriptInstance script;
    script.initialize(graph, crate->getId());
    ScriptContext context(script, nodes, &m_engine);
    context.executeNode(node);  // entity 0 means the script's own
    frame();
    EXPECT_TRUE(breakableOf(*crate).isFractured());
}

// No breakable: nothing walked, nothing allocated. With some, once cut, also none.
TEST_F(DestructionTest, SteadyStateAllocatesNothing)
{
    addSolid("Plain", glm::vec3(0.0f), glm::vec3(1.0f), BodyMotionType::STATIC);
    frames(3);
    const auto allocations = [&]()
    {
        AllocationCounter counter;
        for (int i = 0; i < 60; ++i)
        {
            m_system->update(DT);
        }
        return counter.count();
    };
    EXPECT_EQ(allocations(), 0u) << "with no breakable";
    Entity* crate = addCrate();
    addCrate()->transform.position.x = 4.0f;
    cutPieces();
    EXPECT_EQ(allocations(), 0u) << "with whole breakables";
    m_system->breakEntity(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frame();
    ASSERT_FALSE(pieces().empty());
    EXPECT_EQ(allocations(), 0u) << "with pieces lying about";
}

// The material demo's station: the ball falls and breaks the vase below it.
TEST_F(DestructionTest, TheDemoBallBreaksTheVase)
{
    FoliageManager foliage;
    addBreakablesDemo(*m_scene, m_resources, foliage);
    Entity* vase = named("Breakable Box Vase");
    Entity* column = named("Breakable Column");
    ASSERT_TRUE(vase && column);
    cutPieces();
    for (int i = 0; i < 180 && !breakableOf(*vase).isFractured(); ++i)
    {
        frame();
    }
    EXPECT_TRUE(breakableOf(*vase).isFractured());
    EXPECT_FALSE(pieces().empty());
    EXPECT_EQ(breakableProblem(*column), nullptr) << "the column must be there to break";
}

} // namespace
} // namespace Vestige::Test
