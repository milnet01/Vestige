// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_debug.cpp
/// @brief PhysicsDebugDraw queues collider wireframes only when enabled
///        (3D_E-0640).
///
/// The editor's View > Physics Colliders toggle enables PhysicsDebugDraw,
/// whose draw() queues lines into DebugDraw for the editor overlay pass to
/// flush. The queue is static and only a GL flush clears it, so each case
/// measures how many vertices draw() added rather than the queue's total.

#include "physics_test_helpers.h"
#include "physics/physics_debug.h"
#include "renderer/debug_draw.h"

#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <glm/gtc/quaternion.hpp>

#include <cmath>

#include <gtest/gtest.h>

namespace Vestige::Test
{

using PhysicsDebugDrawTest = Vestige::Testing::PhysicsWorldFixture;

// The fixture's world holds one static body: the floor box. A wire box is
// 12 edges of 2 vertices each.
TEST_F(PhysicsDebugDrawTest, EnabledQueuesOneWireBoxPerStaticBody)
{
    PhysicsDebugDraw physicsDebug;
    physicsDebug.setEnabled(true);

    const size_t before = DebugDraw::getQueuedVertexCount();
    physicsDebug.draw(world);

    EXPECT_EQ(DebugDraw::getQueuedVertexCount() - before, 24u);
}

TEST_F(PhysicsDebugDrawTest, DisabledQueuesNothing)
{
    PhysicsDebugDraw physicsDebug;

    const size_t before = DebugDraw::getQueuedVertexCount();
    physicsDebug.draw(world);

    EXPECT_EQ(DebugDraw::getQueuedVertexCount(), before);
}

// C-488: the box was the shape's local extent placed at the body position,
// so a turned body drew unturned and a shape centred off its body origin
// drew in the wrong place. It is the shape's world-space bounds now.
TEST_F(PhysicsDebugDrawTest, BoxCoversATurnedBody)
{
    JPH::Ref<JPH::Shape> box = new JPH::BoxShape(JPH::Vec3(1.0f, 0.5f, 0.25f));
    const glm::quat yaw45 = glm::angleAxis(glm::radians(45.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const JPH::BodyID id = world.createStaticBody(box, glm::vec3(5.0f, 1.0f, 0.0f), yaw45);

    const JPH::AABox drawn = PhysicsDebugDraw::bodyBox(world.getBodyInterface(), id);
    const float halfXZ = (1.0f + 0.25f) / std::sqrt(2.0f);
    EXPECT_NEAR(drawn.GetExtent().GetX(), halfXZ, 1e-3f);
    EXPECT_NEAR(drawn.GetExtent().GetY(), 0.5f, 1e-3f);
    EXPECT_NEAR(drawn.GetExtent().GetZ(), halfXZ, 1e-3f);
    EXPECT_NEAR(drawn.GetCenter().GetX(), 5.0f, 1e-3f);
    EXPECT_NEAR(drawn.GetCenter().GetY(), 1.0f, 1e-3f);
}

TEST_F(PhysicsDebugDrawTest, BoxCoversAShapeCentredOffTheBodyOrigin)
{
    JPH::Ref<JPH::Shape> box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::Ref<JPH::Shape> raised =
        JPH::RotatedTranslatedShapeSettings(JPH::Vec3(0.0f, 2.0f, 0.0f), JPH::Quat::sIdentity(), box)
            .Create()
            .Get();
    const JPH::BodyID id = world.createStaticBody(raised, glm::vec3(0.0f, 5.0f, 0.0f));

    const JPH::AABox drawn = PhysicsDebugDraw::bodyBox(world.getBodyInterface(), id);
    EXPECT_NEAR(drawn.GetCenter().GetY(), 7.0f, 1e-3f);
    EXPECT_NEAR(drawn.GetExtent().GetY(), 0.5f, 1e-3f);
}

// C-488: physics_debug.h promises every body, but a sleeping (resting)
// dynamic body was skipped, so objects vanished from the overlay as they
// came to rest.
TEST_F(PhysicsDebugDrawTest, RestingDynamicBodyIsStillDrawn)
{
    JPH::Ref<JPH::Shape> ball = new JPH::SphereShape(0.5f);
    const JPH::BodyID id = world.createDynamicBody(ball, glm::vec3(0.0f, 0.5f, 0.0f),
                                                   glm::quat(1, 0, 0, 0), 1.0f);
    for (int frame = 0; frame < 300 && world.getBodyInterface().IsActive(id); ++frame)
    {
        world.update(1.0f / 60.0f);
    }
    ASSERT_FALSE(world.getBodyInterface().IsActive(id)) << "the ball never went to sleep";

    PhysicsDebugDraw physicsDebug;
    physicsDebug.setEnabled(true);
    const size_t before = DebugDraw::getQueuedVertexCount();
    physicsDebug.draw(world);

    EXPECT_EQ(DebugDraw::getQueuedVertexCount() - before, 48u)  // Floor + ball
        << "the resting ball was not drawn";
}

} // namespace Vestige::Test
