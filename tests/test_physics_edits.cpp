// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_edits.cpp
/// @brief 3D_E-1424 and 3D_E-1423: a body and a joint follow edits to their
///        component and moves of their object, and are left alone otherwise.
#include "alloc_counter.h"
#include "core/logger.h"
#include "physics/physics_constraint.h"
#include "physics_scene_fixture.h"

#include <Jolt/Physics/Body/BodyLock.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace Vestige::Testing
{
namespace
{

using PhysicsEditTest = PhysicsSceneFixture;

std::ptrdiff_t loggedProblems(const std::string& text)
{
    const auto entries = Logger::getEntries();
    return std::count_if(entries.begin(), entries.end(), [&text](const LogEntry& entry)
    {
        return entry.level >= LogLevel::Warning && entry.message.find(text) != std::string::npos;
    });
}

// ---------------------------------------------------------------------------
// 3D_E-1761: the game's pause menu
// ---------------------------------------------------------------------------

TEST_F(PhysicsEditTest, AMovingBodyKeepsItsSpeedThroughThePauseMenu_1761)
{
    Entity* ball = addBox("Ball", glm::vec3(0.0f, 50.0f, 0.0f), BodyMotionType::DYNAMIC);
    frame();
    const auto velocity = [this, ball]()
    {
        return world.getBodyInterface().GetLinearVelocity(bodyOf(*ball).getBodyId());
    };
    world.getBodyInterface().SetLinearVelocity(bodyOf(*ball).getBodyId(), JPH::Vec3(5, 0, 0));
    frames(30);
    const JPH::Vec3 before = velocity();
    ASSERT_GT(before.GetX(), 4.0f);
    ASSERT_LT(before.GetY(), -4.0f);
    const glm::vec3 place = world.getBodyPosition(bodyOf(*ball).getBodyId());

    world.setSuspended(true);
    frames(5);
    EXPECT_TRUE(velocity().IsClose(before)) << velocity().GetX() << ", " << velocity().GetY();
    bodyOf(*ball).mass = 7.0f;  // a script's change, which needs a new body
    frames(2);
    EXPECT_TRUE(velocity().IsClose(before)) << velocity().GetX() << ", " << velocity().GetY();
    EXPECT_NEAR(glm::distance(world.getBodyPosition(bodyOf(*ball).getBodyId()), place), 0.0f, 1e-4f)
        << "it moved in a stopped world";

    world.setSuspended(false);
    frame();
    EXPECT_NEAR(velocity().GetX(), before.GetX(), 0.1f);

    // The editor's pause is another matter: there the author's move wins.
    world.setPaused(true);
    frame();
    ball->transform.clearMatrixOverride();
    ball->transform.position = glm::vec3(3.0f, 20.0f, 0.0f);
    frame();
    EXPECT_NEAR(world.getBodyPosition(bodyOf(*ball).getBodyId()).x, 3.0f, 1e-4f);
    EXPECT_TRUE(velocity().IsNearZero());
}

// ---------------------------------------------------------------------------
// 3D_E-1424: settings
// ---------------------------------------------------------------------------

TEST_F(PhysicsEditTest, ANewShapeReachesTheBody)
{
    Entity* wall = addBox("Wall", glm::vec3(0.0f, 0.5f, 0.0f), BodyMotionType::STATIC);
    frame();
    ASSERT_NEAR(heightAt(0.0f), 1.0f, 1e-3f);

    bodyOf(*wall).shapeSize.y = 2.0f;
    frame();
    EXPECT_NEAR(heightAt(0.0f), 2.5f, 1e-3f);
    bodyOf(*wall).shapeType = CollisionShapeType::SPHERE;
    frame();
    EXPECT_NEAR(heightAt(0.0f), 1.0f, 1e-3f);
    EXPECT_EQ(standingAt(0.45f, 0.45f), 0u) << "a ball has no corners";
}

TEST_F(PhysicsEditTest, ANewMotionTypeReachesTheBody)
{
    Entity* box = addBox("Box", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    frame();
    bodyOf(*box).motionType = BodyMotionType::DYNAMIC;
    frames(30);
    EXPECT_LT(box->transform.position.y, 4.5f) << "it does not fall";

    bodyOf(*box).motionType = BodyMotionType::STATIC;
    frames(2);
    const float stopped = heightAt(0.0f);
    frames(10);
    EXPECT_FLOAT_EQ(heightAt(0.0f), stopped);
}

TEST_F(PhysicsEditTest, ANewMassReachesTheBody)
{
    Entity* box = addBox("Box", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    frame();
    bodyOf(*box).mass = 50.0f;
    frame();
    JPH::BodyLockRead lock(world.getSystem()->GetBodyLockInterface(), bodyOf(*box).getBodyId());
    ASSERT_TRUE(lock.Succeeded());
    EXPECT_NEAR(1.0f / lock.GetBody().GetMotionProperties()->GetInverseMass(), 50.0f, 0.01f);
}

TEST_F(PhysicsEditTest, AMovingBodyKeepsItsWayThroughAnEdit)
{
    Entity* box = addBox("Box", glm::vec3(0.0f, 8.0f, 0.0f), BodyMotionType::DYNAMIC);
    frame();
    JPH::BodyInterface& bodies = world.getBodyInterface();
    bodies.SetLinearVelocity(bodyOf(*box).getBodyId(), JPH::Vec3(6.0f, 0.0f, 0.0f));
    frames(10);
    const float x = world.getBodyPosition(bodyOf(*box).getBodyId()).x;

    bodyOf(*box).mass = 50.0f;
    frame();
    const JPH::BodyID body = bodyOf(*box).getBodyId();
    EXPECT_NEAR(world.getBodyPosition(body).x, x + 6.0f * DT, 0.01f);
    EXPECT_NEAR(bodies.GetLinearVelocity(body).GetX(), 6.0f, 0.1f);
}

TEST_F(PhysicsEditTest, SurfaceEditsReachTheBodyThatExists)
{
    for (const BodyMotionType motion :
         {BodyMotionType::STATIC, BodyMotionType::DYNAMIC, BodyMotionType::KINEMATIC})
    {
        Entity* box = addBox("Box", glm::vec3(0.0f, 5.0f, 0.0f), motion);
        RigidBody& body = bodyOf(*box);
        body.friction = 0.7f;
        body.restitution = 0.4f;
        frame();
        const JPH::BodyID id = body.getBodyId();
        const JPH::BodyInterface& bodies = world.getBodyInterface();
        EXPECT_FLOAT_EQ(bodies.GetFriction(id), 0.7f) << static_cast<int>(motion);
        EXPECT_FLOAT_EQ(bodies.GetRestitution(id), 0.4f) << static_cast<int>(motion);

        body.friction = 0.1f;
        body.restitution = 0.9f;
        body.surfaceMaterial = SurfaceMaterial::Metal;
        frame();
        EXPECT_EQ(body.getBodyId(), id) << "not worth a new body";
        EXPECT_FLOAT_EQ(bodies.GetFriction(id), 0.1f) << static_cast<int>(motion);
        EXPECT_FLOAT_EQ(bodies.GetRestitution(id), 0.9f) << static_cast<int>(motion);
        EXPECT_EQ(world.getSurfaceMaterial(id), SurfaceMaterial::Metal);
        EXPECT_EQ(world.getBodyEntity(id), box->getId());
        scene.removeEntity(box->getId());
    }
}

TEST_F(PhysicsEditTest, ABodyThatCannotBeMadeWarnsOnceUntilItIsEdited)
{
    Entity* box = addBox("Thin", glm::vec3(0.0f, 0.5f, 0.0f), BodyMotionType::STATIC,
                         glm::vec3(0.5f, 0.5f, 0.01f));
    Logger::clearEntries();
    frames(10);
    EXPECT_FALSE(bodyOf(*box).hasBody());
    EXPECT_EQ(loggedProblems("no body created"), 1);

    bodyOf(*box).shapeSize.z = 0.02f;  // still too thin
    frames(10);
    EXPECT_EQ(loggedProblems("no body created"), 2);
    bodyOf(*box).shapeSize.z = 0.5f;
    frames(10);
    EXPECT_TRUE(bodyOf(*box).hasBody());
    EXPECT_EQ(loggedProblems("no body created"), 2);
}

TEST(PhysicsEditFullWorldTest, ABodyRefusedByAFullWorldIsMadeOnceThereIsRoom)
{
    PhysicsWorldConfig config;
    config.maxBodies = 1;
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize(config));
    Scene scene("Full");
    Entity* first = scene.createEntity("First");
    first->addComponent<RigidBody>();
    Entity* second = scene.createEntity("Second");
    second->addComponent<RigidBody>();
    Logger::clearEntries();
    for (int i = 0; i < 10; ++i)
    {
        PhysicsSceneSync::step(scene, world);
    }
    EXPECT_FALSE(second->getComponent<RigidBody>()->hasBody());
    EXPECT_EQ(loggedProblems("body limit"), 1);

    scene.removeEntity(first->getId());
    PhysicsSceneSync::step(scene, world);
    EXPECT_TRUE(second->getComponent<RigidBody>()->hasBody());
    world.shutdown();
}

TEST_F(PhysicsEditTest, JointEditsReachTheJointThatExists)
{
    Entity* door = addBox("Door", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    Entity* post = addBox("Post", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    auto* joint = door->addComponent<JointComponent>();
    const auto live = [&]() -> PhysicsConstraint*
    {
        const auto handles = world.getConstraintHandles();
        return handles.size() == 1 ? world.getConstraint(handles[0]) : nullptr;
    };
    frame();
    ASSERT_NE(live(), nullptr);
    const ConstraintHandle first = live()->getHandle();

    joint->limitMin = -30.0f;
    joint->limitMax = 45.0f;
    joint->breakForce = 500000.0f;
    frame();
    ASSERT_NE(live(), nullptr);
    EXPECT_EQ(live()->getHandle(), first) << "a new hinge would call this angle zero";
    EXPECT_FLOAT_EQ(live()->getBreakForce(), 500000.0f);
    ASSERT_NE(live()->asHinge(), nullptr);
    EXPECT_NEAR(live()->asHinge()->GetLimitsMin(), glm::radians(-30.0f), 1e-5f);
    EXPECT_NEAR(live()->asHinge()->GetLimitsMax(), glm::radians(45.0f), 1e-5f);

    joint->limitMin = 10.0f;  // Jolt wants zero between the two
    joint->limitMax = 400.0f;
    frame();
    EXPECT_NEAR(live()->asHinge()->GetLimitsMin(), 0.0f, 1e-5f);
    EXPECT_NEAR(live()->asHinge()->GetLimitsMax(), glm::radians(180.0f), 1e-5f);

    joint->connectedEntityId = post->getId();
    frame();
    ASSERT_NE(live(), nullptr);
    EXPECT_EQ(live()->getBodyB(), bodyOf(*post).getBodyId());

    joint->type = ConstraintType::SLIDER;
    frame();
    ASSERT_NE(live(), nullptr);
    EXPECT_EQ(live()->getType(), ConstraintType::SLIDER);

    joint->connectedEntityId = door->getId();  // no joint to itself
    frame();
    EXPECT_FALSE(joint->isCreated());
    joint->connectedEntityId = 0;
    frame();
    EXPECT_TRUE(joint->isCreated());
    joint->setEnabled(false);
    frame();
    EXPECT_TRUE(world.getConstraintHandles().empty());
}

TEST_F(PhysicsEditTest, AnEditedBodyKeepsItsJoint)
{
    Entity* post = addBox("Post", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    auto* joint = sign->addComponent<JointComponent>();
    joint->type = ConstraintType::FIXED;
    joint->connectedEntityId = post->getId();
    frame();
    for (Entity* edited : {post, sign})
    {
        bodyOf(*edited).shapeSize = glm::vec3(0.3f);
        frames(30);
        EXPECT_TRUE(joint->isCreated());
        EXPECT_NEAR(sign->transform.position.y, 5.0f, 0.05f) << edited->getName();
    }
}

// The joint was made where the object stood first, and pulled it back there.
TEST_F(PhysicsEditTest, AJointFollowsItsObjectWhenItIsMovedInTheEditor)
{
    Entity* post = addBox("Post", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    auto* joint = sign->addComponent<JointComponent>();
    joint->type = ConstraintType::FIXED;
    joint->connectedEntityId = post->getId();
    Entity* lamp = addBox("Lamp", glm::vec3(10.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    lamp->addComponent<JointComponent>()->type = ConstraintType::POINT;
    world.setPaused(true);
    frame();
    sign->transform.position = glm::vec3(3.0f, 7.0f, 2.0f);
    lamp->transform.position = glm::vec3(12.0f, 6.0f, 0.0f);
    frame();
    post->transform.position = glm::vec3(1.0f, 5.0f, 0.0f);
    frame();
    world.setPaused(false);
    frames(60);
    EXPECT_NEAR(glm::distance(sign->transform.position, glm::vec3(3.0f, 7.0f, 2.0f)), 0.0f, 0.05f);
    EXPECT_NEAR(glm::distance(lamp->transform.position, glm::vec3(12.0f, 6.0f, 0.0f)), 0.0f, 0.05f);
}

TEST_F(PhysicsEditTest, UntouchedBodiesAreLeftAloneAndCostNoAllocation)
{
    Entity* wall = addBox("Wall", glm::vec3(0.0f, 0.5f, 0.0f), BodyMotionType::STATIC);
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    sign->addComponent<JointComponent>()->type = ConstraintType::FIXED;
    frames(3);
    const JPH::BodyID bodies[] = {bodyOf(*wall).getBodyId(), bodyOf(*sign).getBodyId()};
    const auto joints = world.getConstraintHandles();

    scene.update(DT);
    std::size_t allocations = 0;
    {
        const ::Vestige::Test::AllocationCounter counter;
        scene.update(DT);
        PhysicsSceneSync::step(scene, world);
        allocations = counter.count();
    }
    EXPECT_EQ(allocations, 0u);
    frames(60);
    EXPECT_EQ(bodyOf(*wall).getBodyId(), bodies[0]);
    EXPECT_EQ(bodyOf(*sign).getBodyId(), bodies[1]);
    EXPECT_EQ(world.getConstraintHandles(), joints);
}

// ---------------------------------------------------------------------------
// 3D_E-1423: moving a fixed object
// ---------------------------------------------------------------------------

TEST_F(PhysicsEditTest, AFixedBodyFollowsItsObject)
{
    for (const bool paused : {false, true})  // a script in Play, the gizmo in Edit mode
    {
        world.setPaused(paused);
        Entity* group = scene.createEntity("Group");
        Entity* wall = group->addChild(std::make_unique<Entity>("Wall"));
        wall->addComponent<RigidBody>()->shapeSize = glm::vec3(2.0f, 1.0f, 0.25f);
        frame();
        ASSERT_EQ(standingAt(1.5f), wall->getId());
        const JPH::BodyID body = bodyOf(*wall).getBodyId();

        wall->transform.position.x = 10.0f;
        frame();
        EXPECT_EQ(standingAt(0.0f), 0u) << "its collider stayed behind";
        EXPECT_EQ(standingAt(11.5f), wall->getId());
        group->transform.position.z = 5.0f;
        wall->transform.rotation.y = 90.0f;
        frame();
        EXPECT_EQ(standingAt(10.0f, 6.5f), wall->getId()) << "its parent's move or its turn is lost";
        EXPECT_EQ(standingAt(11.5f, 5.0f), 0u);
        EXPECT_EQ(bodyOf(*wall).getBodyId(), body) << "a move needs no new body";
        scene.removeEntity(group->getId());
    }
}

TEST_F(PhysicsEditTest, WhatRestsOnAFixedBodyFallsWhenItIsMovedAway)
{
    Entity* shelf = addBox("Shelf", glm::vec3(0.0f, 3.0f, 0.0f), BodyMotionType::STATIC);
    Entity* vase = addBox("Vase", glm::vec3(0.0f, 4.0f, 0.0f), BodyMotionType::DYNAMIC);
    frames(2);
    ASSERT_TRUE(sleeps(bodyOf(*vase).getBodyId()));
    shelf->transform.position.x = 5.0f;
    frames(60);
    EXPECT_LT(world.getBodyPosition(bodyOf(*vase).getBodyId()).y, 2.0f);
}

TEST_F(PhysicsEditTest, WhatIsJointedToAFixedBodyFollowsItsMove)
{
    Entity* post = addBox("Post", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    auto* joint = sign->addComponent<JointComponent>();
    joint->type = ConstraintType::FIXED;
    joint->connectedEntityId = post->getId();
    frames(2);
    ASSERT_TRUE(sleeps(bodyOf(*sign).getBodyId()));
    post->transform.position.y = 5.5f;
    frames(60);
    EXPECT_NEAR(world.getBodyPosition(bodyOf(*sign).getBodyId()).y, 5.5f, 0.05f);
}

} // namespace
} // namespace Vestige::Testing
