// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_motion_matching_system.cpp
/// @brief Motion matching, clip events and footsteps of characters, run through an engine.
#include "audio_device_helpers.h"
#include "character_test_fixture.h"

#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "animation/motion_matching_component.h"
#include "animation/skeleton_pose.h"
#include "core/demo_walker.h"
#include "core/logger.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "environment/foliage_manager.h"
#include "physics/ground_probe.h"
#include "scene/joint_space.h"
#include "systems/audio_system.h"
#include "systems/footstep_system.h"
#include "utils/entity_serializer.h"
#include "utils/gltf_loader.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <random>

namespace Vestige::Test
{
namespace
{

class MotionMatchingSystemTest : public CharacterTest
{
protected:
    /// Our biped with a Motion Matching component, and matching.
    MotionMatchingComponent* addWalker(std::vector<MotionRoutePoint> route = {})
    {
        Entity* figure = addBiped();
        if (!figure)
        {
            return nullptr;
        }
        auto* walker = figure->addComponent<MotionMatchingComponent>();
        walker->route = std::move(route);
        EXPECT_TRUE(framesUntil(2000, [&]() { return walker->isMatching(); }))
            << (walker->problem() ? walker->problem() : "its database was never ready");
        return walker;
    }

    static std::string clipOf(const Entity& entity)
    {
        const auto& animator = *entity.getComponent<SkeletonAnimator>();
        return animator.getClip(animator.getActiveClipIndex())->getName();
    }

    static glm::vec3 facingOf(const Entity& entity)
    {
        return glm::normalize(glm::vec3(entity.getWorldMatrix()[2]));
    }

    /// Counts the footsteps that are published until it goes.
    struct StepCounter
    {
        explicit StepCounter(EventBus& events) : bus(events)
        {
            id = bus.subscribe<AnimationClipEvent>([this](const AnimationClipEvent& event)
            {
                names.emplace_back(event.name);
                speeds.push_back(event.speed);
            });
        }
        ~StepCounter() { bus.unsubscribe(id); }
        StepCounter(const StepCounter&) = delete;
        StepCounter& operator=(const StepCounter&) = delete;

        EventBus& bus;
        SubscriptionId id = 0;
        std::vector<std::string> names;
        std::vector<float> speeds;
    };
};

TEST_F(MotionMatchingSystemTest, ItWalksItsRouteAndStops)
{
    MotionMatchingComponent* walker = addWalker({{{0.0f, 3.0f}, 1.2f}, {{2.0f, 3.0f}, 1.2f}});
    ASSERT_NE(walker, nullptr);
    walker->loopRoute = false;
    Entity& figure = *walker->getOwner();
    frames(90);
    EXPECT_GT(figure.getWorldPosition().z, 0.5f);
    EXPECT_NEAR(figure.getWorldPosition().x, 0.0f, 0.05f);
    EXPECT_EQ(clipOf(figure).substr(0, 4) == "idle", false) << "it glides";
    EXPECT_NEAR(walker->getGroundSpeed(), 1.2f, 0.1f);

    ASSERT_TRUE(framesUntil(600, [&]() { return walker->isRouteDone(); }));
    frames(90);
    // Left of where it faced at first is +X.
    EXPECT_NEAR(figure.getWorldPosition().x, 2.0f, 0.06f);
    EXPECT_NEAR(figure.getWorldPosition().z, 3.0f, 0.06f);
    EXPECT_GT(facingOf(figure).x, 0.95f) << "it does not face the way it went";
    EXPECT_EQ(clipOf(figure), "idle");
}

TEST_F(MotionMatchingSystemTest, ItsClipSuitsItsSpeed)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    ASSERT_TRUE(m_walkers->walk(figure.getId(), glm::vec2(0.0f, 1.0f), 1.2f));
    frames(120);
    EXPECT_TRUE(clipOf(figure) == "walk" || clipOf(figure) == "strafe_fwd") << clipOf(figure);
    ASSERT_TRUE(m_walkers->walk(figure.getId(), glm::vec2(1.0f, 0.0f), 3.0f));
    frames(120);
    EXPECT_EQ(clipOf(figure), "run");
    EXPECT_GT(facingOf(figure).x, 0.99f);
    ASSERT_TRUE(m_walkers->walk(figure.getId(), glm::vec2(0.0f), 0.0f));
    frames(120);
    EXPECT_EQ(clipOf(figure), "idle");
    EXPECT_FALSE(m_walkers->walk(m_scene->createEntity("Crate")->getId(), glm::vec2(1.0f), 1.0f));
}

// No clip is this slow. The nearest in speed is the one that stands.
TEST_F(MotionMatchingSystemTest, ASlowWalkStillSteps)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    walker->walk(glm::vec2(0.0f, 1.0f), 0.4f);
    frames(20);
    for (int i = 0; i < 90; ++i)
    {
        frame();
        ASSERT_NE(clipOf(*walker->getOwner()), "idle") << "it glides, frame " << i;
    }
}

// The fixed box a mesh without a body gets would stay behind and block others.
TEST_F(MotionMatchingSystemTest, ItStandsWhereItStoodAndLeavesNoBoxes)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    frames(60);
    EXPECT_LT(glm::length(walker->getOwner()->getWorldPosition()), 1e-3f);
    EXPECT_EQ(countBodies(findRenderer(*walker->getOwner())->getOwner()->getId()), 0);
}

// A planted foot stays where it is while the body passes over it, and no joint
// jumps when clips change.
TEST_F(MotionMatchingSystemTest, FeetHoldTheGroundAndNothingJumps)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    const char* const joints[] = {"pelvis", "head", "foot_L", "foot_R", "forearm_L", "forearm_R"};
    std::map<std::string, glm::vec3> last;
    const auto run = [&](int count, float& slide, float& fastest)
    {
        slide = 0.0f;
        fastest = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            frame();
            float lowestFootSpeed = std::numeric_limits<float>::max();
            for (const char* joint : joints)
            {
                const glm::vec3 now = drawnJoint(figure, joint);
                if (last.count(joint) != 0)
                {
                    const float speed = glm::distance(now, last[joint]) / DT;
                    fastest = std::max(fastest, speed);
                    if (std::string(joint).substr(0, 4) == "foot")
                    {
                        lowestFootSpeed = std::min(lowestFootSpeed, speed);
                    }
                }
                last[joint] = now;
            }
            slide += last.empty() ? 0.0f : lowestFootSpeed / static_cast<float>(count);
        }
    };
    float slide = 0.0f;
    float fastest = 0.0f;
    run(2, slide, fastest);
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    run(120, slide, fastest);
    RecordProperty("startFastest", std::to_string(fastest));
    EXPECT_LT(fastest, 6.0f) << "a joint jumped as it set off";
    run(120, slide, fastest);
    EXPECT_LT(slide, 0.35f) << "its feet slide";
    EXPECT_LT(fastest, 6.0f);
    EXPECT_GT(walker->getMatcher().getFramesSinceTransition(), 100)
        << "it jumps about in a clip that suits it";
    // Faster than the clip's own 1.2 m/s, the clip plays faster with it.
    walker->walk(glm::vec2(0.0f, 1.0f), 1.8f);
    run(60, slide, fastest);
    run(120, slide, fastest);
    EXPECT_LT(slide, 0.35f) << "its feet slide in a faster walk";
    walker->walk(glm::vec2(1.0f, 0.0f), 1.2f);
    run(120, slide, fastest);
    EXPECT_LT(fastest, 7.0f) << "a joint jumped in the turn";
    walker->walk(glm::vec2(0.0f), 0.0f);
    run(120, slide, fastest);
    EXPECT_LT(fastest, 6.0f) << "a joint jumped as it stopped";
}

TEST_F(MotionMatchingSystemTest, CharactersOfOneModelShareADatabase)
{
    MotionMatchingComponent* first = addWalker();
    MotionMatchingComponent* second = addWalker();
    ASSERT_TRUE(first && second);
    EXPECT_EQ(first->getDatabase(), second->getDatabase());
    MotionMatchingComponent* other = addWalker();
    ASSERT_NE(other, nullptr);
    other->excludedClips = {"run"};
    ASSERT_TRUE(framesUntil(2000, [&]()
    {
        return other->isMatching() && other->getDatabase() != first->getDatabase();
    }));
    other->walk(glm::vec2(0.0f, 1.0f), 3.0f);
    for (int i = 0; i < 90; ++i)
    {
        frame();
        ASSERT_NE(clipOf(*other->getOwner()), "run");
    }
    EXPECT_EQ(first->getDatabase(), second->getDatabase());
}

TEST_F(MotionMatchingSystemTest, ItKeepsToTheGround)
{
    Entity* ramp = m_scene->createEntity("Ramp");
    ramp->transform.position = glm::vec3(0.0f, 0.0f, 4.0f);
    ramp->transform.rotation = glm::vec3(-15.0f, 0.0f, 0.0f);
    ramp->addComponent<RigidBody>()->shapeSize = glm::vec3(2.0f, 0.1f, 3.0f);
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    ASSERT_NEAR(figure.getWorldPosition().y, 0.0f, 1e-3f);
    walker->walk(glm::vec2(0.0f, 1.0f), 1.5f);
    bool climbed = false;
    for (int i = 0; i < 330; ++i)
    {
        frame();
        const glm::vec3 at = figure.getWorldPosition();
        // The ramp's top surface, where it is above the floor.
        const float slope = std::tan(glm::radians(15.0f));
        const float top = 0.1f / std::cos(glm::radians(15.0f)) + (at.z - 4.0f) * slope;
        if (at.z > 4.0f && at.z < 6.5f)
        {
            climbed = true;
            EXPECT_NEAR(at.y, top, 0.05f) << "at z " << at.z;
        }
    }
    EXPECT_TRUE(climbed);
    EXPECT_GT(figure.getWorldPosition().z, 7.2f);
    EXPECT_NEAR(figure.getWorldPosition().y, 0.0f, 0.02f) << "it stayed up after the ramp";
}

// It goes through what stands in its way, and stays on the floor meanwhile.
TEST_F(MotionMatchingSystemTest, NothingItWalksThroughLiftsIt)
{
    const auto stand = [&](const glm::vec3& position, const glm::vec3& halfSize)
    {
        Entity* wall = m_scene->createEntity("Wall");
        wall->transform.position = position;
        wall->addComponent<RigidBody>()->shapeSize = halfSize;
    };
    stand(glm::vec3(0.0f, 1.0f, 1.0f), glm::vec3(1.0f, 1.0f, 0.05f));  // thin
    stand(glm::vec3(0.0f, 1.0f, 3.0f), glm::vec3(1.0f, 1.0f, 0.5f));   // thick
    Entity* other = addCharacter("bonedry_biped.glb", glm::vec3(0.1f, 0.0f, 5.0f));
    ASSERT_NE(other, nullptr);  // one foot is in the way
    other->getComponent<SkeletonAnimator>()->play("idle");
    other->addComponent<RagdollComponent>();
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    // A body on a child, as a held thing has: it goes along, and is no ground.
    Entity* held = figure.addChild(std::make_unique<Entity>("Held"));
    held->transform.position = glm::vec3(0.0f, 0.1f, 0.0f);
    auto* body = held->addComponent<RigidBody>();
    body->motionType = BodyMotionType::KINEMATIC;
    body->shapeSize = glm::vec3(0.3f, 0.05f, 0.3f);
    walker->walk(glm::vec2(0.0f, 1.0f), 1.5f);
    float highest = 0.0f;
    float highestAt = 0.0f;
    for (int i = 0; i < 300; ++i)
    {
        frame();
        const glm::vec3 at = figure.getWorldPosition();
        if (at.y > highest)
        {
            highest = at.y;
            highestAt = at.z;
        }
    }
    EXPECT_LT(highest, 0.01f) << "it rose at z " << highestAt;
    EXPECT_GT(figure.getWorldPosition().z, 6.0f);
}

// Whatever the parent does to it, it turns to where it is told to go, and goes.
TEST_F(MotionMatchingSystemTest, ItWalksUnderAnyParent)
{
    struct Case
    {
        const char* name;
        glm::vec3 rotation;
        glm::vec3 parentScale;
        glm::vec3 scale;
        float turnPerFrame;  ///< Of the parent, degrees.
    };
    const Case cases[] = {
        {"moved", {0.0f, 0.0f, 0.0f}, glm::vec3(1.0f), glm::vec3(1.0f), 0.0f},
        {"turned", {0.0f, 70.0f, 0.0f}, glm::vec3(1.0f), glm::vec3(1.0f), 0.0f},
        {"leaning", {20.0f, 30.0f, 15.0f}, glm::vec3(1.0f), glm::vec3(1.0f), 0.0f},
        {"scaled", {0.0f, 30.0f, 0.0f}, glm::vec3(2.0f), glm::vec3(1.0f), 0.0f},
        {"stretched", {0.0f, 30.0f, 0.0f}, glm::vec3(1.0f, 1.0f, 2.0f), glm::vec3(1.0f), 0.0f},
        {"back to front", {0.0f, 0.0f, 0.0f}, glm::vec3(1.0f), glm::vec3(1.0f, 1.0f, -1.0f), 0.0f},
        {"turning", {0.0f, 0.0f, 0.0f}, glm::vec3(1.0f), glm::vec3(1.0f), 0.2f},
        {"big", {0.0f, 0.0f, 0.0f}, glm::vec3(1.0f), glm::vec3(2.0f), 0.0f}};
    for (const Case& c : cases)
    {
        SCOPED_TRACE(c.name);
        Entity* parent = m_scene->createEntity("Parent");
        parent->transform.position = glm::vec3(1.0f, 0.0f, 0.5f);
        parent->transform.rotation = c.rotation;
        parent->transform.scale = c.parentScale;
        const auto model = m_resources.loadModel("models/bonedry_biped.glb");
        ASSERT_NE(model, nullptr);
        Entity* figure = model->instantiate(*m_scene, parent, "Character");
        figure->transform.scale = c.scale;
        figure->getComponent<SkeletonAnimator>()->play("idle");
        auto* walker = figure->addComponent<MotionMatchingComponent>();
        ASSERT_TRUE(framesUntil(2000, [&]() { return walker->isMatching(); }));
        const glm::vec3 from = figure->getWorldPosition();
        const glm::vec2 wish = glm::normalize(glm::vec2(1.0f, 1.0f));
        walker->walk(wish, 1.2f);
        for (int i = 0; i < 180; ++i)
        {
            parent->transform.rotation.y += c.turnPerFrame;
            frame();
        }
        const glm::vec3 way = figure->getWorldPosition() - from;
        const glm::vec3 facing = facingOf(*figure);
        EXPECT_NEAR(walker->getGroundSpeed(), 1.2f, 0.1f);
        EXPECT_NEAR(glm::length(glm::vec2(way.x, way.z)), 1.2f * 3.0f, 0.6f);
        const float wayAhead = glm::dot(glm::normalize(glm::vec2(way.x, way.z)), wish);
        const float facingAhead = glm::dot(glm::normalize(glm::vec2(facing.x, facing.z)), wish);
        // Under a turning parent it steers back all the time, a little late.
        const bool isCarried = c.turnPerFrame != 0.0f;
        EXPECT_GT(wayAhead, isCarried ? 0.9f : 0.95f);
        EXPECT_GT(facingAhead, isCarried ? 0.99f : 0.999f);
        EXPECT_NEAR(glm::length(glm::vec3(figure->getWorldMatrix()[1])),
                    c.scale.y * c.parentScale.y, 1e-3f);
        m_scene->removeEntity(parent->getId());
        frame();
    }
}

// A part placed by a matrix, such as a model's root, can be a mirror image.
TEST_F(MotionMatchingSystemTest, AMirrorImageStaysOne)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    figure.transform.setLocalMatrix(glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f)));
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(60);
    EXPECT_GT(figure.getWorldPosition().z, 0.5f);
    EXPECT_NEAR(glm::determinant(glm::mat3(figure.getWorldMatrix())), -1.0f, 1e-3f);
}

TEST_F(MotionMatchingSystemTest, AFloorOfTrianglesIsGroundEitherWayUp)
{
    for (const bool upsideDown : {false, true})
    {
        Entity* sheet = m_scene->createEntity("Sheet");
        sheet->transform.position = glm::vec3(5.0f, 0.3f, 0.0f);
        auto* body = sheet->addComponent<RigidBody>();
        body->shapeType = CollisionShapeType::MESH;
        body->collisionVertices = {{-1.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 1.0f},
                                   {1.0f, 0.0f, 1.0f}, {1.0f, 0.0f, -1.0f}};
        body->collisionIndices = upsideDown ? std::vector<std::uint32_t>{0, 2, 1, 0, 3, 2}
                                            : std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3};
        frames(2);
        const auto ground = findGround(m_engine.getPhysicsWorld(), glm::vec3(5.0f, 1.0f, 0.2f), 2.0f, nullptr);
        ASSERT_TRUE(ground.has_value());
        EXPECT_NEAR(ground->height, 0.3f, 1e-3f) << "upside down: " << upsideDown;
        m_scene->removeEntity(sheet->getId());
        frame();
    }
}

// It is inside a solid made of triangles: that is beside it, not under it.
TEST_F(MotionMatchingSystemTest, AClosedMeshItStandsInIsNoGround)
{
    struct Slab
    {
        float bottom;
        float top;
    };
    for (const Slab slab : {Slab{0.2f, 2.0f}, Slab{0.35f, 0.45f}})
    {
        Entity* block = m_scene->createEntity("Block");
        block->transform.position = glm::vec3(5.0f, 0.0f, 0.0f);
        block->transform.scale = glm::vec3(-1.0f, 1.0f, 1.0f);  // its shape takes no scale
        auto* body = block->addComponent<RigidBody>();
        body->shapeType = CollisionShapeType::MESH;
        for (int corner = 0; corner < 8; ++corner)
        {
            body->collisionVertices.emplace_back((corner & 1) ? 1.0f : -1.0f,
                                                 (corner & 2) ? slab.top : slab.bottom,
                                                 (corner & 4) ? 1.0f : -1.0f);
        }
        body->collisionIndices = {0, 1, 5, 0, 5, 4,  2, 6, 7, 2, 7, 3,  0, 2, 3, 0, 3, 1,
                                  4, 5, 7, 4, 7, 6,  0, 4, 6, 0, 6, 2,  1, 3, 7, 1, 7, 5};
        frames(2);
        ASSERT_EQ(countBodies(block->getId()), 1);
        const PhysicsWorld& world = m_engine.getPhysicsWorld();
        const auto inside = findGround(world, glm::vec3(5.2f, 0.4f, 0.1f), 1.9f, nullptr);
        ASSERT_TRUE(inside.has_value());
        EXPECT_NEAR(inside->height, 0.0f, 1e-3f) << "its underside is at " << slab.bottom;
        const auto above = findGround(world, glm::vec3(5.2f, 2.5f, 0.1f), 2.4f, nullptr);
        ASSERT_TRUE(above.has_value());
        EXPECT_NEAR(above->height, slab.top, 1e-3f);
        m_scene->removeEntity(block->getId());
        frame();
    }
}

struct SlopeCase
{
    float degrees;
    float speed;
};

class SteepSlopeTest : public MotionMatchingSystemTest, public ::testing::WithParamInterface<SlopeCase>
{
};

INSTANTIATE_TEST_SUITE_P(Slopes, SteepSlopeTest,
                         ::testing::Values(SlopeCase{35.0f, 9.0f}, SlopeCase{50.0f, 6.0f}));

TEST_P(SteepSlopeTest, ARunnerDoesNotSinkIn)
{
    const float slope = glm::radians(GetParam().degrees);
    Entity* ramp = m_scene->createEntity("Ramp");
    ramp->transform.position = glm::vec3(0.0f, 0.0f, 8.0f);
    ramp->transform.rotation = glm::vec3(-GetParam().degrees, 0.0f, 0.0f);
    ramp->addComponent<RigidBody>()->shapeSize = glm::vec3(2.0f, 0.1f, 6.0f);
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    walker->walk(glm::vec2(0.0f, 1.0f), GetParam().speed);
    bool climbed = false;
    for (int i = 0; i < 180; ++i)
    {
        frame();
        const glm::vec3 at = figure.getWorldPosition();
        if (at.z > 9.0f && at.z < 7.8f + 6.0f * std::cos(slope))
        {
            climbed = true;
            EXPECT_NEAR(at.y, 0.1f / std::cos(slope) + (at.z - 8.0f) * std::tan(slope), 0.2f)
                << "at z " << at.z;
        }
    }
    EXPECT_TRUE(climbed);
}

TEST_F(MotionMatchingSystemTest, ASquashedParentGivesItNoPlace)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    m_scene->getRoot()->transform.scale = glm::vec3(0.0f, 1.0f, 1.0f);
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(5);
    const glm::vec3 at = figure.transform.position;
    EXPECT_TRUE(std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z));
}

TEST_F(MotionMatchingSystemTest, WalkersCrossEachOther)
{
    MotionMatchingComponent* first = addWalker();
    MotionMatchingComponent* second = addWalker();
    ASSERT_TRUE(first && second);
    second->getOwner()->transform.position = glm::vec3(0.0f, 0.0f, 4.0f);
    frames(2);
    first->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    second->walk(glm::vec2(0.0f, -1.0f), 1.2f);
    for (int i = 0; i < 210; ++i)
    {
        frame();
        ASSERT_LT(first->getOwner()->getWorldPosition().y, 0.01f);
        ASSERT_LT(second->getOwner()->getWorldPosition().y, 0.01f);
    }
    EXPECT_GT(first->getOwner()->getWorldPosition().z, 3.5f);
    EXPECT_LT(second->getOwner()->getWorldPosition().z, 0.5f);
}

// The longest frame the engine passes on.
TEST_F(MotionMatchingSystemTest, ALongFrameDoesNotThrowIt)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(90);
    frame(0.25f);
    float z = figure.getWorldPosition().z;  // each frame shows where the last one took it
    for (int i = 0; i < 8; ++i)
    {
        frame(0.25f);
        EXPECT_NEAR(figure.getWorldPosition().z - z, 0.3f, 0.03f);
        z = figure.getWorldPosition().z;
        EXPECT_NEAR(figure.getWorldPosition().y, 0.0f, 0.01f);
        EXPECT_GT(facingOf(figure).z, 0.99f);
        EXPECT_NE(clipOf(figure), "idle");
    }
}

// The point is reached from the side, and at a run.
TEST_F(MotionMatchingSystemTest, ItStopsAtTheLastPointAfterACurve)
{
    const std::vector<MotionRoutePoint> routes[] = {
        {{{0.0f, 3.0f}, 3.0f}, {{1.5f, 3.0f}, 3.0f}},
        {{{0.0f, 2.0f}, 3.0f}, {{0.6f, 1.6f}, 3.0f}},
        {{{0.0f, 2.0f}, 1.2f}, {{0.4f, 2.0f}, 1.2f}},
        {{{0.0f, 4.0f}, 8.0f}, {{2.0f, 2.0f}, 8.0f}}};
    for (const auto& route : routes)
    {
        MotionMatchingComponent* walker = addWalker(route);
        ASSERT_NE(walker, nullptr);
        walker->loopRoute = false;
        Entity& figure = *walker->getOwner();
        SCOPED_TRACE("to " + std::to_string(route.back().offset.x));
        EXPECT_TRUE(framesUntil(900, [&]() { return walker->isRouteDone(); })) << "it never gets there";
        frames(120);
        EXPECT_NEAR(figure.getWorldPosition().x, route.back().offset.x, 0.08f);
        EXPECT_NEAR(figure.getWorldPosition().z, route.back().offset.y, 0.08f);
        m_scene->removeEntity(figure.getId());
        frame();
    }
}

// However fast it runs, and however long its frames are, it stands at the last
// point in the end, and not long after it could have.
TEST_F(MotionMatchingSystemTest, EveryRouteEnds)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    walker->loopRoute = false;
    std::mt19937 random(5u);
    const auto between = [&](float low, float high)
    {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    struct Case
    {
        std::vector<MotionRoutePoint> route;
        float frameRate;
        bool isEven;
    };
    std::vector<Case> cases = {{{{{0.0f, 1.542f}, 8.0f}, {{1.364f, 0.514f}, 8.0f}}, 30.0f, true},
                               {{{{0.0f, 1.542f}, 12.0f}, {{1.364f, 0.514f}, 12.0f}}, 60.0f, true},
                               {{{{0.0f, 1.271f}, 20.0f}}, 30.0f, true}};
    const float frameRates[] = {20.0f, 30.0f, 60.0f, 144.0f};
    for (int i = 0; i < 240; ++i)
    {
        Case c{{}, frameRates[i % 4], (i / 4) % 2 == 0};
        const float speed = 0.3f * std::pow(MotionMatchingComponent::MAX_SPEED / 0.3f, between(0.0f, 1.0f));
        for (int p = 0; p <= i % 3; ++p)
        {
            c.route.push_back({{between(-5.0f, 5.0f), between(-5.0f, 5.0f)}, speed});
        }
        cases.push_back(std::move(c));
    }
    // Straight there and back: told to stop, it is for a moment as good as still.
    for (int i = 0; i < 60; ++i)
    {
        const float back = 3.5f + 0.025f * static_cast<float>(i);
        cases.push_back({{{{0.0f, 6.0f}, 8.0f}, {{0.0f, back}, 8.0f}}, 144.0f, true});
    }
    MotionDatabaseCache cache;
    float farthestOff = 0.0f;
    float longestWait = 0.0f;
    for (const Case& c : cases)
    {
        walker->reset();
        walker->route = c.route;
        ASSERT_TRUE(walker->prepare(cache, m_engine.getJobSystem()));
        const float speed = c.route.front().speed;
        float allowed = 2.0f;  // seconds, and one more for each point
        glm::vec2 from(0.0f);
        for (const MotionRoutePoint& point : c.route)
        {
            allowed += 1.0f + glm::length(point.offset - from) / speed;
            from = point.offset;
        }
        glm::vec3 at(0.0f);
        float yaw = 0.0f;
        float seconds = 0.0f;
        float slowestTravel = 0.0f;
        while (!walker->isRouteDone() && seconds < allowed)
        {
            const float dt = (c.isEven ? 1.0f : between(0.4f, 1.8f)) / c.frameRate;
            const auto move = walker->advance(dt, at, yaw, 1.0f, true);
            at += glm::vec3(move.travel.x, 0.0f, move.travel.y);
            yaw = move.yaw;
            seconds += dt;
            slowestTravel = glm::length(move.travel);
        }
        const float off = glm::length(glm::vec2(at.x, at.z) - from);
        const std::string name = std::to_string(c.route.size()) + " points at " + std::to_string(speed)
                               + " m/s, " + std::to_string(c.frameRate) + " fps, even " + (c.isEven ? "1" : "0");
        ASSERT_TRUE(walker->isRouteDone()) << name << ": " << off << " m off after " << seconds << " s";
        EXPECT_LT(off, 0.05f) << name;
        EXPECT_EQ(slowestTravel, 0.0f) << name << ": it says it is there while it still moves";
        farthestOff = std::max(farthestOff, off);
        longestWait = std::max(longestWait, seconds - (allowed - 2.0f - static_cast<float>(c.route.size())));
    }
    std::cout << "[ ROUTES   ] " << cases.size() << " routes, at most " << farthestOff << " m off and "
              << longestWait << " s longer than the way itself" << std::endl;
}

TEST_F(MotionMatchingSystemTest, NothingMovesInEditMode)
{
    setPlaying(false);
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    auto* walker = figure->addComponent<MotionMatchingComponent>();
    walker->route = {{{0.0f, 5.0f}, 1.2f}};
    frames(30);
    EXPECT_FALSE(walker->isMatching());
    EXPECT_EQ(walker->getDatabase(), nullptr) << "it built a database";
    EXPECT_LT(glm::length(figure->getWorldPosition()), 1e-6f);
}

TEST_F(MotionMatchingSystemTest, StopPutsItBack)
{
    PlaySession session(m_engine.getSceneManager(), m_resources, m_engine.getPhysicsWorld());
    session.attach(m_engine.getEventBus());
    setPlaying(false);
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    const std::uint32_t id = figure->getId();
    figure->addComponent<MotionMatchingComponent>()->route = {{{0.0f, 5.0f}, 1.2f}};
    figure->getComponent<SkeletonAnimator>()->setSpeed(0.5f);
    setPlaying(true);
    ASSERT_TRUE(framesUntil(2000, [&]()
    {
        return m_scene->findEntityById(id)->getWorldPosition().z > 0.5f;
    }));
    setPlaying(false);
    frames(3);
    figure = m_scene->findEntityById(id);
    ASSERT_NE(figure, nullptr);
    EXPECT_LT(glm::length(figure->getWorldPosition()), 1e-4f);
    const AnimatorPlayback playback = figure->getComponent<SkeletonAnimator>()->getPlayback();
    EXPECT_EQ(playback.clip, "idle");
    EXPECT_EQ(playback.rootMotionMode, RootMotionMode::IGNORE);
    EXPECT_FLOAT_EQ(playback.speed, 0.5f);
    EXPECT_EQ(figure->getComponent<MotionMatchingComponent>()->route.size(), 1u);
}

// Without a saved copy to restore, and when it is switched off in Play.
TEST_F(MotionMatchingSystemTest, ItHandsTheAnimatorBack)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    auto& animator = *walker->getOwner()->getComponent<SkeletonAnimator>();
    const auto isItsOwn = [&]()
    {
        return !animator.isDriven() && animator.getRootMotionMode() == RootMotionMode::IGNORE
            && animator.getSpeed() == 1.0f;
    };
    walker->walk(glm::vec2(0.0f, 1.0f), 1.5f);
    frames(60);
    ASSERT_TRUE(animator.isDriven());
    walker->setEnabled(false);
    frame();
    EXPECT_TRUE(isItsOwn());
    EXPECT_EQ(clipOf(*walker->getOwner()), "idle") << "it walks on the spot";
    walker->setEnabled(true);
    frames(2);
    ASSERT_TRUE(animator.isDriven()) << "its database was kept";
    setPlaying(false);
    EXPECT_TRUE(isItsOwn());
}

TEST_F(MotionMatchingSystemTest, ItPutsBackTheClipItFound)
{
    Entity* figure = addBiped("run");
    ASSERT_NE(figure, nullptr);
    auto& animator = *figure->getComponent<SkeletonAnimator>();
    AnimatorPlayback before = animator.getPlayback();
    before.time = 0.4f;
    before.playing = false;
    before.looping = false;
    animator.setPlayback(before);
    auto* walker = figure->addComponent<MotionMatchingComponent>();
    ASSERT_TRUE(framesUntil(2000, [&]() { return walker->isMatching(); }));
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(60);
    ASSERT_NE(clipOf(*figure), "run");
    walker->setEnabled(false);
    frame();
    EXPECT_EQ(animator.getPlayback(), before);
    EXPECT_FALSE(animator.isDriven());

    // A clip that something else has played since is left alone.
    walker->setEnabled(true);
    frames(2);
    ASSERT_TRUE(walker->isMatching());
    animator.play("strafe_back");
    walker->setEnabled(false);
    frame();
    EXPECT_EQ(clipOf(*figure), "strafe_back");
    EXPECT_EQ(animator.getRootMotionMode(), RootMotionMode::IGNORE);
}

TEST_F(MotionMatchingSystemTest, TakenOffInPlayItHandsTheAnimatorBack)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(60);
    auto& animator = *figure.getComponent<SkeletonAnimator>();
    ASSERT_TRUE(animator.isDriven());
    figure.removeComponent<MotionMatchingComponent>();
    EXPECT_FALSE(animator.isDriven());
    EXPECT_EQ(animator.getRootMotionMode(), RootMotionMode::IGNORE);
    EXPECT_EQ(clipOf(figure), "idle");
    frames(10);

    // The animator can go first too, and a character with both.
    walker = addWalker();
    ASSERT_NE(walker, nullptr);
    walker->getOwner()->removeComponent<SkeletonAnimator>();
    walker->getOwner()->removeComponent<MotionMatchingComponent>();
    walker = addWalker();
    ASSERT_NE(walker, nullptr);
    m_scene->removeEntity(walker->getOwner()->getId());
    frames(2);
}

TEST_F(MotionMatchingSystemTest, ItFallsAndGoesOnFromWhereItGotUp)
{
    MotionMatchingComponent* walker = addWalker({{{0.0f, 8.0f}, 1.2f}});
    ASSERT_NE(walker, nullptr);
    walker->loopRoute = false;
    Entity& figure = *walker->getOwner();
    auto* ragdoll = figure.addComponent<RagdollComponent>();
    ragdoll->getUpDelay = 0.3f;
    frames(120);
    m_ragdolls->goLimp(figure.getId(), drawnJoint(figure, "chest"), glm::vec3(120.0f, 0.0f, 0.0f));
    frames(3);
    ASSERT_TRUE(ragdoll->isLimp());
    const glm::vec3 fell = figure.getWorldPosition();
    frames(20);
    EXPECT_LT(drawnJoint(figure, "head").y, 1.5f) << "motion matching holds it up";
    EXPECT_EQ(walker->getGroundSpeed(), 0.0f) << "it walks on while it falls";
    ASSERT_TRUE(framesUntil(1500, [&]()
    {
        return ragdoll->getPhase() == RagdollPhase::GETTING_UP;
    }));
    const glm::vec3 lay = figure.getWorldPosition();
    EXPECT_LT(glm::distance(lay, fell), 2.5f);
    while (ragdoll->getPhase() == RagdollPhase::GETTING_UP)
    {
        frame();
    }
    EXPECT_LT(glm::distance(figure.getWorldPosition(), lay), 0.1f) << "it walked while getting up";
    ASSERT_TRUE(framesUntil(900, [&]() { return walker->isRouteDone(); }));
    frames(60);
    EXPECT_NEAR(figure.getWorldPosition().z, 8.0f, 0.06f);
    EXPECT_NEAR(figure.getWorldPosition().x, 0.0f, 0.06f);
    EXPECT_NEAR(figure.getWorldPosition().y, 0.0f, 0.03f);
}

/// Which way a joint of an animator's pose faces, in model space, when at rest
/// it faces the character's front, +Z.
static glm::vec3 faceOf(const SkeletonAnimator& animator, std::size_t joint)
{
    std::vector<glm::mat4> bind;
    bindPoseInModelSpace(*animator.getSkeleton(), bind);
    const glm::vec4 forward = glm::inverse(bind[joint]) * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
    return glm::normalize(glm::vec3(animator.getJointGlobalTransforms()[joint] * forward));
}

// 3D_E-1450: the rig's head joint has its -Z at the side of the face.
TEST_F(MotionMatchingSystemTest, LookAtTurnsTheFaceToTheTarget_1450)
{
    Entity* biped = addBiped();
    ASSERT_NE(biped, nullptr);
    const auto& skeleton = biped->getComponent<SkeletonAnimator>()->getSkeleton();
    std::vector<glm::mat4> bind;
    bindPoseInModelSpace(*skeleton, bind);
    const int joint = skeleton->findJoint("head");
    ASSERT_GE(joint, 0);
    const auto head = static_cast<std::size_t>(joint);
    const glm::vec3 eyes(bind[head][3]);

    // A clip that moves nothing holds the bind pose.
    Entity figure("Figure");
    auto* animator = figure.addComponent<SkeletonAnimator>();
    animator->setSkeleton(skeleton);
    animator->addClip(std::make_shared<AnimationClip>());
    animator->playIndex(0);
    auto* ik = figure.addComponent<IKComponent>();
    ik->mode = IKComponent::Mode::LOOK_AT;
    ik->startJoint = "head";

    ik->targetPosition = eyes + glm::vec3(0.0f, 0.0f, 3.0f);
    animator->update(1.0f / 60.0f);
    const glm::mat4 ahead = animator->getJointGlobalTransforms()[head];
    for (int axis = 0; axis < 3; ++axis)
    {
        EXPECT_LT(glm::distance(ahead[axis], bind[head][axis]), 1e-3f)
            << "looking ahead, the head turned; axis " << axis;
    }

    ik->targetPosition = eyes + glm::vec3(2.0f, 0.0f, 2.0f);
    animator->update(1.0f / 60.0f);
    EXPECT_GT(glm::dot(faceOf(*animator, head), glm::normalize(glm::vec3(1.0f, 0.0f, 1.0f))),
              0.999f);
}

TEST_F(MotionMatchingSystemTest, IkReachesItsTargetWhileItWalks)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    auto* ik = figure.addComponent<IKComponent>();
    ik->mode = IKComponent::Mode::LOOK_AT;
    ik->startJoint = "head";
    ik->maxAngleDeg = 180.0f;
    ik->targetPosition = glm::vec3(3.0f, 1.0f, 3.0f);
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    for (int i = 0; i < 200; ++i)
    {
        frame();
        if (i > 2)
        {
            const auto& animator = *figure.getComponent<SkeletonAnimator>();
            const auto head = static_cast<std::size_t>(animator.getSkeleton()->findJoint("head"));
            const glm::mat4 world = figure.getWorldMatrix() * animator.getJointGlobalTransforms()[head];
            const glm::vec3 toTarget =
                glm::normalize(ik->targetPosition - glm::vec3(world[3]));
            // The pose was made for where the entity is drawn.
            const glm::vec3 face =
                glm::normalize(glm::mat3(figure.getWorldMatrix()) * faceOf(animator, head));
            ASSERT_GT(glm::dot(face, toTarget), 0.99f) << "frame " << i;
        }
    }
}

TEST_F(MotionMatchingSystemTest, APausedAnimatorPausesTheWalk)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(90);
    auto& animator = *figure.getComponent<SkeletonAnimator>();
    animator.setPaused(true);
    frame();
    const glm::vec3 stopped = figure.getWorldPosition();
    const std::vector<glm::mat4> pose = animator.getJointGlobalTransforms();
    frames(60);
    EXPECT_LT(glm::distance(figure.getWorldPosition(), stopped), 0.03f);
    EXPECT_EQ(animator.getJointGlobalTransforms(), pose);
    animator.setPaused(false);
    frames(60);
    EXPECT_GT(figure.getWorldPosition().z, stopped.z + 0.8f);
}

TEST_F(MotionMatchingSystemTest, AFaceKeepsItsExpression)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    auto& animator = *walker->getOwner()->getComponent<SkeletonAnimator>();
    animator.setMorphTargetCount(2);
    animator.setMorphWeight(1, 0.7f);
    frames(2);
    ASSERT_EQ(animator.getMorphWeights(), (std::vector<float>{0.0f, 0.7f}));
    walker->setEnabled(false);
    frame();
    ASSERT_FALSE(walker->isMatching());
    EXPECT_EQ(animator.getMorphWeights(), (std::vector<float>{0.0f, 0.7f}));
    EXPECT_EQ(animator.getPrevMorphWeights().size(), 2u);
}

TEST_F(MotionMatchingSystemTest, AnAnimatorSwitchedOffStopsTheWalk)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(90);
    figure.getComponent<SkeletonAnimator>()->setEnabled(false);
    frame();
    const glm::vec3 stopped = figure.getWorldPosition();
    frames(60);
    EXPECT_LT(glm::distance(figure.getWorldPosition(), stopped), 0.03f) << "it glides, stock-still";
    figure.getComponent<SkeletonAnimator>()->setEnabled(true);
    frames(60);
    EXPECT_GT(figure.getWorldPosition().z, stopped.z + 0.8f);
}

// Motion matching goes before a state machine, and hands over to it.
TEST_F(MotionMatchingSystemTest, AStateMachineWaitsForItToLetGo)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    auto* machine = figure.addComponent<AnimationStateMachineComponent>();
    AnimState state;
    state.name = "Back";
    const auto& clips = figure.getComponent<SkeletonAnimator>()->getClips();
    state.clipIndex = static_cast<int>(std::distance(
        clips.begin(), std::find_if(clips.begin(), clips.end(),
                                    [](const auto& clip) { return clip->getName() == "strafe_back"; })));
    machine->states = {state};
    for (int i = 0; i < 60; ++i)
    {
        frame();
        ASSERT_NE(clipOf(figure), "strafe_back");
    }
    walker->setEnabled(false);
    frames(3);
    EXPECT_EQ(clipOf(figure), "strafe_back");
}

// Something else plays a clip on it: motion matching takes over again at once.
TEST_F(MotionMatchingSystemTest, AClipPlayedOverItDoesNotStay)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    Entity& figure = *walker->getOwner();
    frames(30);
    figure.getComponent<SkeletonAnimator>()->play("strafe_back");
    frames(3);
    EXPECT_EQ(clipOf(figure), "idle");
}

TEST_F(MotionMatchingSystemTest, AFrameAllocatesNothing)
{
    EXPECT_EQ(allocationsPerSecond(), 0u) << "with nobody about";
    MotionMatchingComponent* walker =
        addWalker({{{0.0f, 3.0f}, 1.2f}, {{3.0f, 3.0f}, 3.0f}, {{0.0f, 0.0f}, 1.2f}});
    ASSERT_NE(walker, nullptr);
    walker->getOwner()->addComponent<RagdollComponent>();
    frames(900);  // more than a round: every clip it uses has been blended to
    EXPECT_EQ(allocationsPerSecond(), 0u) << "walking";
}

// --- What it cannot drive ---

TEST_F(MotionMatchingSystemTest, ItSaysWhyItWillNotWalk)
{
    Entity* crate = m_scene->createEntity("Crate");
    auto* onCrate = crate->addComponent<MotionMatchingComponent>();
    EXPECT_NE(onCrate->problem(), nullptr);
    Entity* fox = addCharacter("Fox.glb", glm::vec3(3.0f, 0.0f, 0.0f));
    ASSERT_NE(fox, nullptr);
    auto* onFox = fox->addComponent<MotionMatchingComponent>();
    onFox->route = {{{0.0f, 5.0f}, 1.0f}};
    EXPECT_NE(onFox->problem(), nullptr);
    Entity* biped = addBiped();
    ASSERT_NE(biped, nullptr);
    auto* onBiped = biped->addComponent<MotionMatchingComponent>();
    EXPECT_EQ(onBiped->problem(), nullptr);
    for (const auto& clip : biped->getComponent<SkeletonAnimator>()->getClips())
    {
        onBiped->excludedClips.push_back(clip->getName());
    }
    EXPECT_NE(onBiped->problem(), nullptr) << "it has no clip left";
    frames(30);
    EXPECT_FALSE(onCrate->isMatching() || onFox->isMatching() || onBiped->isMatching());
    EXPECT_NEAR(fox->getWorldPosition().z, 0.0f, 1e-5f);
}

// 3D_E-1482: a model may hold its skeleton in centimetres, below a node that makes
// it metres. The character walks as fast, and steps the same.
TEST_F(MotionMatchingSystemTest, AFigureInCentimetresWalksLikeOneInMetres_1482)
{
    std::map<std::string, float> playbackSpeed;
    std::map<std::string, float> way;
    for (const std::string unit : {"metres", "centimetres"})
    {
        Entity* figure = addBiped();
        ASSERT_NE(figure, nullptr);
        if (unit == "centimetres")
        {
            findPosedMesh(*figure)->transform.setLocalMatrix(
                glm::scale(glm::mat4(1.0f), glm::vec3(0.01f)));
            auto* animator = figure->getComponent<SkeletonAnimator>();
            auto skeleton = std::make_shared<Skeleton>(*animator->getSkeleton());
            for (Joint& joint : skeleton->m_joints)
            {
                joint.localBindTransform[3] *= glm::vec4(100.0f, 100.0f, 100.0f, 1.0f);
                joint.inverseBindMatrix[3] *= glm::vec4(100.0f, 100.0f, 100.0f, 1.0f);
            }
            std::vector<std::shared_ptr<AnimationClip>> clips;
            for (const auto& clip : animator->getClips())
            {
                clips.push_back(std::make_shared<AnimationClip>(*clip));
                for (AnimationChannel& channel : clips.back()->m_channels)
                {
                    if (channel.targetPath == AnimTargetPath::TRANSLATION)
                    {
                        for (float& value : channel.values)
                        {
                            value *= 100.0f;
                        }
                    }
                }
            }
            animator->setModel("", skeleton, clips);
            animator->play("idle");
        }
        auto* walker = figure->addComponent<MotionMatchingComponent>();
        ASSERT_EQ(walker->problem(), nullptr) << walker->problem();
        ASSERT_TRUE(framesUntil(2000, [&]() { return walker->isMatching(); }));
        walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
        frames(120);
        way[unit] = figure->getWorldPosition().z;
        playbackSpeed[unit] = figure->getComponent<SkeletonAnimator>()->getSpeed();
        EXPECT_NE(clipOf(*figure).substr(0, 4), "idle") << unit << ": it glides";
        EXPECT_NEAR(walker->getGroundSpeed(), 1.2f, 0.05f) << unit;
        figure->setActive(false);
    }
    EXPECT_NEAR(way["centimetres"], way["metres"], 0.02f);
    EXPECT_NEAR(playbackSpeed["centimetres"], playbackSpeed["metres"], 0.02f);
}

// The mesh may lie on its side though the skeleton by itself stands.
TEST_F(MotionMatchingSystemTest, AFigureItsModelLaysDownDoesNotWalk_1482)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    auto* walker = figure->addComponent<MotionMatchingComponent>();
    ASSERT_EQ(walker->problem(), nullptr);
    Entity* mesh = findPosedMesh(*figure);
    const glm::mat4 upright = mesh->transform.getLocalMatrix();
    mesh->transform.setLocalMatrix(
        glm::rotate(upright, glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
    EXPECT_NE(walker->problem(), nullptr);
    mesh->transform.setLocalMatrix(upright);
    EXPECT_EQ(walker->problem(), nullptr);
}

// One bad key spoils one clip; a bad key in each leaves nothing to walk with.
TEST_F(MotionMatchingSystemTest, ItSaysWhenNoClipCanBeUsed)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    for (const auto& clip : figure->getComponent<SkeletonAnimator>()->getClips())
    {
        for (AnimationChannel& channel : clip->m_channels)
        {
            channel.values.back() = std::numeric_limits<float>::quiet_NaN();
        }
    }
    auto* walker = figure->addComponent<MotionMatchingComponent>();
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    EXPECT_EQ(walker->problem(), nullptr);
    ASSERT_TRUE(framesUntil(2000, [&]() { return walker->problem() != nullptr; }));
    frames(30);
    EXPECT_FALSE(walker->isMatching());
    EXPECT_LT(glm::length(figure->getWorldPosition()), 1e-6f) << "it glides";
}

TEST_F(MotionMatchingSystemTest, ABadWishMakesItStand)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    walker->walk(glm::vec2(nan, 1.0f), 1.0f);
    frames(10);
    walker->walk(glm::vec2(0.0f, 1.0f), nan);
    frames(10);
    walker->walk(glm::vec2(1.0e30f, 1.0e30f), 1.0f);
    frames(10);
    EXPECT_LT(glm::length(walker->getOwner()->getWorldPosition()), 1e-3f);
}

// --- Saving ---

TEST_F(MotionMatchingSystemTest, SettingsAreSavedAndCopied)
{
    Entity* figure = m_scene->createEntity("Figure");
    ASSERT_TRUE(AddComponent::addByName("MotionMatching", *figure, m_resources));
    auto* walker = figure->getComponent<MotionMatchingComponent>();
    ASSERT_NE(walker, nullptr);
    walker->route = {{{1.5f, -2.0f}, 0.75f}, {{0.0f, 4.0f}, 3.0f}};
    walker->loopRoute = false;
    walker->excludedClips = {"run", "wave"};
    const nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto copy = walker->clone();
    for (const MotionMatchingComponent* other :
         {static_cast<const MotionMatchingComponent*>(loaded->getComponent<MotionMatchingComponent>()),
          dynamic_cast<const MotionMatchingComponent*>(copy.get())})
    {
        ASSERT_NE(other, nullptr);
        EXPECT_EQ(other->route, walker->route);
        EXPECT_FALSE(other->loopRoute);
        EXPECT_EQ(other->excludedClips, walker->excludedClips);
    }
}

TEST_F(MotionMatchingSystemTest, ABadSceneFileCannotSetAbsurdValues)
{
    Entity* figure = m_scene->createEntity("Figure");
    ASSERT_TRUE(AddComponent::addByName("MotionMatching", *figure, m_resources));
    nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);
    nlohmann::json& fields = saved["components"]["MotionMatching"];
    ASSERT_TRUE(fields.is_object());
    nlohmann::json route = nlohmann::json::array();
    route.push_back({{"offset", {1e9, -1e9}}, {"speed", 1e9}});
    route.push_back({{"offset", {1.0, "left"}}});
    route.push_back({{"offset", {1.0}}});
    route.push_back("home");
    route.push_back({{"offset", {1e300, 0.0}}});
    route.push_back({{"offset", {1.0, 2.0}}, {"speed", "fast"}});
    for (int i = 0; i < 400; ++i)
    {
        route.push_back({{"offset", {0.0, 1.0}}, {"speed", -3.0}});
    }
    fields = {{"route", route}, {"loopRoute", 1}, {"excludedClips", {1, "run", nullptr}}};
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto* walker = loaded->getComponent<MotionMatchingComponent>();
    ASSERT_NE(walker, nullptr);
    using C = MotionMatchingComponent;
    ASSERT_EQ(walker->route.size(), C::MAX_ROUTE_POINTS);
    EXPECT_EQ(walker->route[0].offset, glm::vec2(C::MAX_OFFSET, -C::MAX_OFFSET));
    EXPECT_FLOAT_EQ(walker->route[0].speed, C::MAX_SPEED);
    EXPECT_EQ(walker->route[1].offset, glm::vec2(1.0f, 2.0f)) << "a bad point was kept";
    EXPECT_FLOAT_EQ(walker->route[1].speed, MotionRoutePoint{}.speed);
    EXPECT_FLOAT_EQ(walker->route[2].speed, 0.0f);
    EXPECT_TRUE(walker->loopRoute);
    EXPECT_EQ(walker->excludedClips, std::vector<std::string>{"run"});
}

// --- Clip events ---

TEST_F(MotionMatchingSystemTest, AWalkPublishesItsFootstepsInTurn)
{
    Entity* figure = addBiped("walk");
    ASSERT_NE(figure, nullptr);
    figure->getComponent<SkeletonAnimator>()->setCurrentTime(0.0f);
    StepCounter steps(m_engine.getEventBus());
    frames(135);  // three rounds of 0.75 s
    const std::vector<std::string> expected = {"footstep_R", "footstep_L", "footstep_R",
                                               "footstep_L", "footstep_R", "footstep_L"};
    EXPECT_EQ(steps.names, expected);
    ASSERT_FALSE(steps.speeds.empty());
    EXPECT_NEAR(steps.speeds.front(), 1.2f, 0.05f);
}

TEST_F(MotionMatchingSystemTest, AMatchedWalkStepsWithBothFeet)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    walker->walk(glm::vec2(0.0f, 1.0f), 1.2f);
    frames(60);
    StepCounter steps(m_engine.getEventBus());
    frames(600);  // ten seconds: 26 or 27 steps
    EXPECT_NEAR(static_cast<double>(steps.names.size()), 26.7, 1.5);
    for (std::size_t i = 1; i < steps.names.size(); ++i)
    {
        EXPECT_NE(steps.names[i], steps.names[i - 1]) << "the same foot twice, step " << i;
    }
}

TEST_F(MotionMatchingSystemTest, ALimpCharacterMakesNoSteps)
{
    Entity* figure = addBiped("walk");
    ASSERT_NE(figure, nullptr);
    figure->addComponent<RagdollComponent>()->getsUp = false;
    frames(5);
    m_ragdolls->goLimp(figure->getId(), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f));
    frames(2);
    ASSERT_TRUE(figure->getComponent<RagdollComponent>()->isLimp());
    StepCounter steps(m_engine.getEventBus());
    frames(90);
    EXPECT_TRUE(steps.names.empty());
}

TEST_F(MotionMatchingSystemTest, AFootstepSoundsLikeTheGroundUnderIt)
{
    Entity* plate = m_scene->createEntity("Plate");
    plate->transform.position = glm::vec3(5.0f, 0.05f, 0.0f);
    auto* body = plate->addComponent<RigidBody>();
    body->shapeSize = glm::vec3(1.0f, 0.05f, 1.0f);
    body->surfaceMaterial = SurfaceMaterial::Metal;
    frames(2);
    AnimationClipEvent event;
    event.name = "footstep_L";
    event.position = glm::vec3(5.0f, 0.1f, 0.0f);
    event.speed = 2.0f;
    const PhysicsWorld& world = m_engine.getPhysicsWorld();
    auto step = footstepOf(event, world, nullptr);
    ASSERT_TRUE(step.has_value());
    EXPECT_EQ(step->surface, SurfaceMaterial::Metal);
    EXPECT_FLOAT_EQ(step->speed, 2.0f);
    EXPECT_EQ(step->position, event.position);
    event.entityId = plate->getId();
    step = footstepOf(event, world, m_scene);  // its own body is not its ground
    ASSERT_TRUE(step.has_value());
    EXPECT_NE(step->surface, SurfaceMaterial::Metal);
    event.speed = 0.0f;  // a clip that walks on the spot is heard all the same
    EXPECT_GT(footstepOf(event, world, nullptr)->speed, 0.5f);
    event.name = "clap";
    EXPECT_FALSE(footstepOf(event, world, nullptr).has_value());
}

// What it carries is on a child, and lies between the ray's start and the ground.
TEST_F(MotionMatchingSystemTest, ACharacterHearsTheGroundAndNotItself)
{
    Entity* plate = m_scene->createEntity("Plate");
    plate->transform.position = glm::vec3(0.0f, -0.04f, 0.0f);
    auto* body = plate->addComponent<RigidBody>();
    body->shapeSize = glm::vec3(1.0f, 0.05f, 1.0f);
    body->surfaceMaterial = SurfaceMaterial::Metal;
    Entity* figure = addBiped("walk");
    ASSERT_NE(figure, nullptr);
    Entity* held = figure->addChild(std::make_unique<Entity>("Held"));
    held->transform.position = glm::vec3(0.0f, 0.2f, 0.0f);
    auto* heldBody = held->addComponent<RigidBody>();
    heldBody->motionType = BodyMotionType::KINEMATIC;
    heldBody->shapeSize = glm::vec3(0.3f, 0.05f, 0.3f);
    heldBody->surfaceMaterial = SurfaceMaterial::Wood;
    std::optional<ClipFootstep> step;
    std::optional<ClipFootstep> stepOfNobody;
    const SubscriptionId id = m_engine.getEventBus().subscribe<AnimationClipEvent>(
        [&](const AnimationClipEvent& event)
        {
            step = footstepOf(event, m_engine.getPhysicsWorld(), m_scene);
            stepOfNobody = footstepOf(event, m_engine.getPhysicsWorld(), nullptr);
        });
    EXPECT_TRUE(framesUntil(200, [&]() { return step.has_value(); }));
    m_engine.getEventBus().unsubscribe(id);
    ASSERT_TRUE(step && stepOfNobody);
    EXPECT_EQ(stepOfNobody->surface, SurfaceMaterial::Wood) << "so this shows nothing";
    EXPECT_EQ(step->surface, SurfaceMaterial::Metal);
}

#ifndef _WIN32
/// The footstep system on a silent sound device.
class ClipFootstepTest : public MotionMatchingSystemTest
{
protected:
    void SetUp() override
    {
        MotionMatchingSystemTest::SetUp();
        if (IsSkipped())
        {
            return;
        }
        SystemRegistry& systems = m_engine.getSystemRegistry();
        auto* audio = systems.registerSystem<AudioSystem>();
        TestAudio::withNullAudioDriver([&]() { return audio->initialize(m_engine); });
        ASSERT_TRUE(systems.registerSystem<FootstepSystem>()->initialize(m_engine));
        setPlaying(true);
        m_audio = &audio->getAudioEngine();
        if (!m_audio->isAvailable())
        {
            GTEST_SKIP() << "no OpenAL device could be opened";
        }
        m_audio->updateListener(glm::vec3(0.0f, 1.7f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f),
                                glm::vec3(0.0f, 1.0f, 0.0f));
    }

    void publish(std::string_view name, const glm::vec3& position)
    {
        AnimationClipEvent event;
        event.name = name;
        event.position = position;
        event.speed = 1.2f;
        m_engine.getEventBus().publish(event);
    }

    bool isHeard() const
    {
        return m_audio->busesWithLivePlayback(0.0f)[static_cast<std::size_t>(AudioBus::Sfx)];
    }

    AudioEngine* m_audio = nullptr;
};

TEST_F(ClipFootstepTest, AStepOfAClipIsHeard)
{
    publish("clap", glm::vec3(0.0f));
    EXPECT_FALSE(isHeard());
    publish("footstep_L", glm::vec3(60.0f, 0.0f, 0.0f));
    EXPECT_FALSE(isHeard()) << "too far off";
    setPlaying(false);
    publish("footstep_L", glm::vec3(0.0f));
    EXPECT_FALSE(isHeard()) << "in Edit mode";
    setPlaying(true);
    publish("footstep_L", glm::vec3(0.0f));
    EXPECT_TRUE(isHeard());
}

TEST_F(ClipFootstepTest, ACrowdLeavesRoomForThePlayersSteps)
{
    for (int i = 0; i < AudioEngine::MAX_SOURCES + AudioEngine::STRIKE_SOURCES; ++i)
    {
        publish("footstep_L", glm::vec3(0.0f));
    }
    EXPECT_NE(m_audio->playSynth(SurfaceMaterial::Default, 1.2f, glm::vec3(0.0f)), 0u);
}
#endif

// --- Who listens, and who stops passing events ---

TEST_F(MotionMatchingSystemTest, AnEventIsPublishedOnce)
{
    Entity* stopped = addBiped("walk");
    Entity* other = addBiped("walk");
    ASSERT_TRUE(stopped && other);
    stopped->getComponent<SkeletonAnimator>()->setCurrentTime(0.0f);
    int steps = 0;
    const SubscriptionId id = m_engine.getEventBus().subscribe<AnimationClipEvent>(
        [&](const AnimationClipEvent& event) { steps += event.entityId == stopped->getId() ? 1 : 0; });
    ASSERT_TRUE(framesUntil(200, [&]() { return steps == 1; }));
    stopped->getComponent<SkeletonAnimator>()->setEnabled(false);
    frames(120);
    EXPECT_EQ(steps, 1) << "the last step of one that is switched off is heard with the other's";
    m_engine.getEventBus().unsubscribe(id);
}

TEST_F(MotionMatchingSystemTest, AListenerMayRemoveTheCharacter)
{
    // Nobody else holds these clips, so they go with the character.
    const auto clipWith = [](const std::string& name, const std::vector<std::string>& events)
    {
        auto clip = std::make_shared<AnimationClip>();
        clip->m_name = name;
        AnimationChannel place;
        place.jointIndex = 0;
        place.targetPath = AnimTargetPath::TRANSLATION;
        place.timestamps = {0.0f, 1.0f};
        place.values = {0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f};
        clip->m_channels = {place};
        clip->computeDuration();
        for (const std::string& event : events)
        {
            clip->m_events.push_back({0.01f, event, event, "a value that is too long to keep in place"});
        }
        return clip;
    };
    auto skeleton = std::make_shared<Skeleton>();
    skeleton->m_joints.resize(1);
    skeleton->m_joints[0].name = "Root";
    skeleton->m_rootJoints = {0};
    Entity* figure = m_scene->createEntity("Figure");
    auto* animator = figure->addComponent<SkeletonAnimator>();
    animator->setModel("", skeleton,
                       {clipWith("first", {"one event with a long name", "another with a long name"}),
                        clipWith("second", {})});
    animator->playIndex(0);

    EventBus& bus = m_engine.getEventBus();
    std::vector<std::string> heard;
    int before = 0;
    SubscriptionId leaving = 0;
    leaving = bus.subscribe<AnimationClipEvent>([&](const AnimationClipEvent&)
    {
        ++before;
        bus.unsubscribe(leaving);
    });
    const SubscriptionId staying = bus.subscribe<AnimationClipEvent>([&](const AnimationClipEvent& event)
    {
        if (figure)
        {
            m_scene->removeEntity(figure->getId());
            figure = nullptr;
        }
        heard.emplace_back(event.name);
        EXPECT_EQ(event.value, "a value that is too long to keep in place");
    });
    animator->update(0.1f);
    animator->playIndex(1);  // the events are still the first clip's
    m_clipEvents->update(DT);
    bus.unsubscribe(staying);
    EXPECT_EQ(heard, (std::vector<std::string>{"one event with a long name", "another with a long name"}));
    EXPECT_EQ(before, 1) << "it was called after it had unsubscribed";
}

// Faster, slower and turning, for twenty seconds. A gait change may shorten or
// stretch one step, but not repeat or lose one.
TEST_F(MotionMatchingSystemTest, StepsKeepTimeThroughEverySpeed)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    struct Step
    {
        int frame;
        std::string name;
        std::string clip;
        float speed;
    };
    std::vector<Step> steps;
    int now = 0;
    const SubscriptionId id = m_engine.getEventBus().subscribe<AnimationClipEvent>(
        [&](const AnimationClipEvent& event)
        {
            steps.push_back({now, std::string(event.name), clipOf(*walker->getOwner()), event.speed});
        });
    const float speeds[] = {0.8f, 3.0f, 1.2f};
    const auto direct = [&](int frame)
    {
        const float angle = 0.01f * static_cast<float>(frame);
        walker->walk(glm::vec2(std::sin(angle), std::cos(angle)), speeds[frame / 100 % 3]);
    };
    for (; now < 1200; ++now)
    {
        direct(now);
        frame();
    }
    m_engine.getEventBus().unsubscribe(id);
    ASSERT_GT(steps.size(), 40u);
    std::string all;
    for (const Step& step : steps)
    {
        all += "\n" + std::to_string(step.frame) + " " + step.name + " " + step.clip + " "
             + std::to_string(step.speed);
    }
    for (std::size_t i = 1; i < steps.size(); ++i)
    {
        EXPECT_NE(steps[i].name, steps[i - 1].name) << "the same foot twice, step " << i;
        const int gap = steps[i].frame - steps[i - 1].frame;
        EXPECT_GE(gap, 8) << "step " << i;
        EXPECT_LE(gap, 45) << "step " << i;
    }
    if (HasFailure())
    {
        std::cout << all << std::endl;
    }
}

// A .glb whose animation carries @a events, made from our biped's.
class ClipEventFileTest : public MotionMatchingSystemTest
{
protected:
    /// The first clip of a copy of the biped with its extras replaced.
    std::shared_ptr<AnimationClip> loadWith(const nlohmann::json& extras)
    {
        return loadChanged([&](nlohmann::json& gltf, char*)
        {
            gltf["animations"][0]["extras"] = extras;
        });
    }

    /// The first clip of a copy of the biped that @a change was given to change:
    /// its JSON, and the start of its binary buffer.
    template <typename Change>
    std::shared_ptr<AnimationClip> loadChanged(Change change)
    {
        const std::string source = std::string(VESTIGE_SOURCE_ROOT) + "/assets/models/bonedry_biped.glb";
        std::ifstream in(source, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto word = [&](std::size_t at)
        {
            std::uint32_t value = 0;
            std::memcpy(&value, bytes.data() + at, sizeof value);
            return value;
        };
        if (bytes.size() < 20)
        {
            return nullptr;
        }
        const std::size_t length = word(12);
        nlohmann::json gltf = nlohmann::json::parse(bytes.begin() + 20,
                                                    bytes.begin() + 20 + static_cast<long>(length));
        change(gltf, bytes.data() + 20 + length + 8);
        std::string text = gltf.dump();
        text.resize((text.size() + 3) / 4 * 4, ' ');
        std::vector<char> out(bytes.begin(), bytes.begin() + 20);
        out.insert(out.end(), text.begin(), text.end());
        out.insert(out.end(), bytes.begin() + 20 + static_cast<long>(length), bytes.end());
        const auto put = [&](std::size_t at, std::size_t value)
        {
            const auto narrow = static_cast<std::uint32_t>(value);
            std::memcpy(out.data() + at, &narrow, sizeof narrow);
        };
        put(8, out.size());
        put(12, text.size());
        const auto path = std::filesystem::temp_directory_path()
            / ("vestige_clip_events_" + Testing::vestigeTestStamp() + ".glb");
        std::ofstream(path, std::ios::binary).write(out.data(), static_cast<long>(out.size()));
        const auto model = GltfLoader::load(path.string(), m_resources);
        std::filesystem::remove(path);
        return model && !model->m_animationClips.empty() ? model->m_animationClips.front() : nullptr;
    }

    static nlohmann::json eventsOf(const nlohmann::json& list)
    {
        return {{"bonedry", {{"events", list}}}};
    }
};

TEST_F(ClipEventFileTest, AChannelWithABadKeyIsLeftOut)
{
    std::size_t channels = 0;
    Logger::clearEntries();
    const auto clip = loadChanged([&](nlohmann::json& gltf, char* binary)
    {
        nlohmann::json& idle = gltf["animations"][0];
        channels = idle["channels"].size();
        for (std::size_t i = 0; i < channels; ++i)
        {
            const nlohmann::json channel = idle["channels"][i];
            if (channel["target"]["path"] != "rotation"
                || gltf["nodes"][channel["target"]["node"].get<std::size_t>()]["name"] != "head")
            {
                continue;
            }
            const nlohmann::json sampler = idle["samplers"][channel["sampler"].get<std::size_t>()];
            nlohmann::json keys = gltf["accessors"][sampler["output"].get<std::size_t>()];
            const float bad = std::numeric_limits<float>::quiet_NaN();
            std::memcpy(binary + gltf["bufferViews"][keys["bufferView"].get<std::size_t>()]["byteOffset"]
                                     .get<std::size_t>() + 29 * sizeof bad, &bad, sizeof bad);
            // The same numbers, read as the weights of one blend shape.
            keys["type"] = "SCALAR";
            gltf["accessors"].push_back(keys);
            idle["samplers"].push_back({{"input", sampler["input"]},
                                        {"output", gltf["accessors"].size() - 1}});
            idle["channels"].push_back({{"sampler", idle["samplers"].size() - 1},
                                        {"target", {{"node", 17}, {"path", "weights"}}}});
            return;
        }
        FAIL() << "the biped's head has no rotation keys";
    });
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(clip->getName(), "idle");
    EXPECT_EQ(clip->m_channels.size(), channels - 1);
    for (const AnimationChannel& channel : clip->m_channels)
    {
        EXPECT_TRUE(channel.hasUsableKeys());
        EXPECT_NE(channel.targetPath, AnimTargetPath::WEIGHTS);
    }
    const auto entries = Logger::getEntries();
    const auto isLogged = [&](const std::string& text)
    {
        return std::any_of(entries.begin(), entries.end(), [&](const LogEntry& entry)
        {
            return entry.message.find(text) != std::string::npos;
        });
    };
    EXPECT_TRUE(isLogged("animation \"idle\" does not move joint \"head\" (rotation)"));
    EXPECT_TRUE(isLogged("animation \"idle\" does not move the blend shapes (weights)"));
}

// What a blend shape rests at is written on the mesh, not in the animation
// (3D_E-1101).
TEST_F(ClipEventFileTest, AWeightsChannelKnowsItsMeshsRestWeights_1101)
{
    const auto clip = loadChanged([](nlohmann::json& gltf, char*)
    {
        nlohmann::json& nodes = gltf["nodes"];
        const auto node = std::find_if(nodes.begin(), nodes.end(),
            [](const nlohmann::json& n) { return n.contains("mesh"); });
        ASSERT_NE(node, nodes.end());
        gltf["meshes"][(*node)["mesh"].get<std::size_t>()]["weights"] = {0.25, 0.5};
        nlohmann::json& idle = gltf["animations"][0];
        nlohmann::json keys = gltf["accessors"][idle["samplers"][0]["output"].get<std::size_t>()];
        keys["type"] = "SCALAR";
        gltf["accessors"].push_back(keys);
        idle["samplers"].push_back({{"input", idle["samplers"][0]["input"]},
                                    {"output", gltf["accessors"].size() - 1}});
        idle["channels"].push_back({{"sampler", idle["samplers"].size() - 1},
                                    {"target", {{"node", node - nodes.begin()},
                                                {"path", "weights"}}}});
    });
    ASSERT_NE(clip, nullptr);
    const auto weights = std::find_if(clip->m_channels.begin(), clip->m_channels.end(),
        [](const AnimationChannel& c) { return c.targetPath == AnimTargetPath::WEIGHTS; });
    ASSERT_NE(weights, clip->m_channels.end());
    EXPECT_EQ(weights->restWeights, (std::vector<float>{0.25f, 0.5f}));
}

TEST_F(ClipEventFileTest, EventsAreReadInOrder)
{
    const auto clip = loadWith(eventsOf({{{"name", "footstep_L"}, {"time", 0.5}, {"value", "walk"}},
                                         {{"name", "clap"}, {"time", 0}}}));
    ASSERT_NE(clip, nullptr);
    ASSERT_EQ(clip->m_events.size(), 2u);
    EXPECT_EQ(clip->m_events[0].name, "clap");
    EXPECT_EQ(clip->m_events[0].mirroredName, "clap");
    EXPECT_EQ(clip->m_events[1].name, "footstep_L");
    EXPECT_EQ(clip->m_events[1].mirroredName, "footstep_R");
    EXPECT_FLOAT_EQ(clip->m_events[1].time, 0.5f);
    EXPECT_EQ(clip->m_events[1].value, "walk");
}

TEST_F(ClipEventFileTest, BadEventsAreLeftOut)
{
    const std::string endless(100000, 'x');
    nlohmann::json list = {
        {{"name", "late"}, {"time", 1e9}},     {{"name", "early"}, {"time", -0.1}},
        {{"name", "huge"}, {"time", 1e300}},   {{"name", "word"}, {"time", "soon"}},
        {{"name", 7}, {"time", 0.1}},          {{"name", ""}, {"time", 0.1}},
        {{"name", endless}, {"time", 0.1}},    {{"time", 0.1}},
        {{"name", "nowhen"}},                  "footstep_L",
        nullptr,                               {{"name", "good"}, {"time", 0.1}, {"value", 3}}};
    const auto isLogged = [](const std::string& text)
    {
        const auto entries = Logger::getEntries();
        return std::any_of(entries.begin(), entries.end(), [&](const LogEntry& entry)
        {
            return entry.message.find(text) != std::string::npos;
        });
    };
    list.push_back({{"name", "wordy"}, {"time", 0.1}, {"value", endless}});
    Logger::clearEntries();
    const auto clip = loadWith(eventsOf(list));
    ASSERT_NE(clip, nullptr);
    ASSERT_EQ(clip->m_events.size(), 2u);
    EXPECT_EQ(clip->m_events[1].name, "wordy");
    EXPECT_EQ(clip->m_events[1].value, "");
    EXPECT_TRUE(isLogged("10 event(s) of an animation were left out: no name, one longer than 64"));
    EXPECT_TRUE(isLogged("1 event(s) of an animation lost their value"));
    EXPECT_FALSE(isLogged("in one animation"));
    EXPECT_EQ(clip->m_events[0].name, "good");
    EXPECT_EQ(clip->m_events[0].value, "");

    list = nlohmann::json::array();
    for (int i = 0; i < 5000; ++i)
    {
        list.push_back({{"name", "step"}, {"time", 0.1}});
    }
    Logger::clearEntries();
    const auto many = loadWith(eventsOf(list));
    ASSERT_NE(many, nullptr);
    EXPECT_TRUE(isLogged("4744 event(s) of an animation were left out: more than 256"));
    EXPECT_FALSE(isLogged("no name"));
    EXPECT_EQ(many->m_events.size(), 256u);
    const nlohmann::json shapes[] = {nullptr, 3, nlohmann::json::array({1}), {{"bonedry", 1}},
                                     {{"bonedry", {{"events", 1}}}}, eventsOf(nlohmann::json::object())};
    for (const nlohmann::json& extras : shapes)
    {
        const auto none = loadWith(extras);
        ASSERT_NE(none, nullptr) << extras.dump();
        EXPECT_TRUE(none->m_events.empty()) << extras.dump();
    }
}

// A mirrored match must turn no part of the mesh round: the biped's pelvis
// points sideways, so its mirror image is not a pelvis at rest.
TEST_F(MotionMatchingSystemTest, AMirroredFrameFacesTheSameWay)
{
    MotionMatchingComponent* walker = addWalker();
    ASSERT_NE(walker, nullptr);
    const MotionDatabase& db = *walker->getDatabase()->database;
    int mirrored = 0;
    for (int f = 0; f < db.getFrameCount(); ++f)
    {
        mirrored += db.getFrameInfo(f).mirrored ? 1 : 0;
        ASSERT_LT(std::abs(db.rootHeading(db.getPose(f).rotations[0])), 0.4f) << "frame " << f;
    }
    EXPECT_EQ(mirrored * 2, db.getFrameCount());
}

// The material demo's station: a figure that walks round and round, and runs.
TEST_F(MotionMatchingSystemTest, TheDemoWalksRoundItsLoop)
{
    FoliageManager foliage;
    addWalkerDemo(*m_scene, m_resources, foliage);
    m_scene->update(0.0f);
    Entity* figure = nullptr;
    for (const auto& child : m_scene->getRoot()->getChildren())
    {
        figure = child->getName() == "Figure (walks a loop)" ? child.get() : figure;
    }
    ASSERT_NE(figure, nullptr) << "assets/models/bonedry_biped.glb is missing";
    const auto* walker = figure->getComponent<MotionMatchingComponent>();
    ASSERT_NE(walker, nullptr);
    ASSERT_TRUE(framesUntil(2000, [&]() { return walker->isMatching(); }));
    bool ran = false;
    bool walked = false;
    int runsAtAWalk = 0;
    glm::vec2 low(1e9f);
    glm::vec2 high(-1e9f);
    for (int i = 0; i < 1500; ++i)
    {
        frame();
        const glm::vec3 at = figure->getWorldPosition();
        low = glm::min(low, glm::vec2(at.x, at.z));
        high = glm::max(high, glm::vec2(at.x, at.z));
        const bool runs = clipOf(*figure) == "run";
        ran = ran || (runs && walker->getGroundSpeed() > 2.2f);
        runsAtAWalk += runs && walker->getGroundSpeed() < 1.5f ? 1 : 0;
        walked = walked || clipOf(*figure) == "walk" || clipOf(*figure) == "strafe_fwd";
    }
    EXPECT_TRUE(ran);
    EXPECT_TRUE(walked);
    EXPECT_LT(runsAtAWalk, 75) << "of 1500 frames";
    EXPECT_GT(high.x - low.x, 4.5f);
    EXPECT_GT(high.y - low.y, 3.0f);
    // Clear of the talking head behind it and the pool beside it.
    EXPECT_GT(low.x, 7.5f);
    EXPECT_LT(high.x, 15.0f);
    EXPECT_GT(low.y, -7.0f);
    EXPECT_LT(high.y, -1.0f);
}

} // namespace
} // namespace Vestige::Test
