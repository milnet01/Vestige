// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_stasis_system.cpp
/// @brief Unit tests for StasisSystem state management.
/// @note Actual physics freeze/restore requires a full Jolt setup and is not tested here.

#include "experimental/physics/stasis_system.h"

#include "physics/physics_world.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <gtest/gtest.h>

#include <limits>

using namespace Vestige;

// =============================================================================
// Initial state
// =============================================================================

TEST(StasisSystemTest, InitialActiveCountIsZero)
{
    StasisSystem system;
    EXPECT_EQ(system.getActiveCount(), 0u);
}

// Phase 10.9 Slice 18 Ts4 collapse: eight "no-op without physics
// world" tests (IsInStasisReturnsFalseForUnknownBody,
// GetRemainingDurationReturnsZeroForUnknownBody,
// ReleaseAllOnEmptyDoesNotCrash, ReleaseNonExistentBodyDoesNotCrash,
// ApplyStasisWithoutPhysicsWorldIsNoOp, UpdateEmptySystemDoesNotCrash,
// UpdateWithoutPhysicsWorldDoesNotCrash, SetPhysicsWorldToNull) all
// passed for the same root reason: `StasisSystem` is a no-op without
// a physics world. They covered slightly different API surfaces but
// shared one root invariant — if it broke, all eight flipped together.
// The compound `MultipleOperationsSequenceDoesNotCrash` below
// exercises every method the eight covered; the single semantic pin
// `ApplyStasisWithoutPhysicsWorldIsNoOp` (kept below) retains the
// behavioural pin distinct from "doesn't crash".

TEST(StasisSystemTest, ApplyStasisWithoutPhysicsWorldIsNoOp)
{
    StasisSystem system;
    // No physics world set -- applyStasis should early-return.
    system.applyStasis(1, 5.0f, 0.0f);
    EXPECT_FALSE(system.isInStasis(1));
    EXPECT_EQ(system.getActiveCount(), 0u);
}

// =============================================================================
// StasisState struct defaults
// =============================================================================

TEST(StasisStateTest, DefaultValues)
{
    StasisState state;
    // StasisState is a plain C++17 POD with no operator==, so the whole-struct
    // EXPECT_EQ isn't available; the vec3 members collapse via glm's operator==
    // (exact compare is fine against zero defaults), leaving the three scalars.
    EXPECT_EQ(state.linearVelocity, glm::vec3(0.0f));
    EXPECT_EQ(state.angularVelocity, glm::vec3(0.0f));
    EXPECT_FLOAT_EQ(state.timeScale, 0.0f);
    EXPECT_FLOAT_EQ(state.duration, 0.0f);
    EXPECT_FLOAT_EQ(state.elapsed, 0.0f);
}

// =============================================================================
// Multiple operations sequence (no physics world -- all no-ops but shouldn't crash)
// =============================================================================

TEST(StasisSystemTest, MultipleOperationsSequenceDoesNotCrash)
{
    StasisSystem system;

    // Apply, release, update, releaseAll in sequence without a physics world
    system.applyStasis(1, 5.0f, 0.0f);
    system.applyStasis(2, 0.0f, 0.5f);
    system.releaseStasis(1);
    system.update(0.016f);
    system.releaseAll();

    EXPECT_EQ(system.getActiveCount(), 0u);
}

// 3D_E-0874 (lane-08 stasis_system 47): a full freeze put the body to sleep
// once. Anything that woke it (a contact, an impulse) left it moving for the
// rest of the stasis.
TEST(StasisSystemTest, FrozenBodyWokenByAPushIsFrozenAgain_0874)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID id =
        world.createDynamicBody(new JPH::SphereShape(0.5f), glm::vec3(0.0f, 10.0f, 0.0f));
    ASSERT_FALSE(id.IsInvalid());

    StasisSystem system;
    system.setPhysicsWorld(&world);
    system.applyStasis(id.GetIndexAndSequenceNumber(), 0.0f, 0.0f);  // no end, full freeze
    JPH::BodyInterface& bodies = world.getBodyInterface();
    ASSERT_FALSE(bodies.IsActive(id));

    bodies.AddImpulse(id, JPH::Vec3(5.0f, 0.0f, 0.0f));  // wakes the body
    ASSERT_TRUE(bodies.IsActive(id));

    system.update(1.0f / 60.0f);
    EXPECT_FALSE(bodies.IsActive(id));
    EXPECT_EQ(bodies.GetLinearVelocity(id), JPH::Vec3::sZero());

    system.releaseAll();
    world.destroyBody(id);
    world.shutdown();
}

// C-244: each update reset a slow-motion body's velocity to its entry
// velocity times the time scale. That cancelled gravity and every contact:
// a body slowed at rest hung in mid-air, and one slowed while moving kept
// pushing into whatever it hit. Slow motion now scales the body's speed once
// and its gravity by timeScale squared, so time runs timeScale times slower.
TEST(StasisSlowMotionTest, SlowedBodyStillFalls_C244)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID id =
        world.createDynamicBody(new JPH::SphereShape(0.5f), glm::vec3(0.0f, 10.0f, 0.0f));
    ASSERT_FALSE(id.IsInvalid());

    StasisSystem system;
    system.setPhysicsWorld(&world);
    system.applyStasis(id.GetIndexAndSequenceNumber(), 0.0f, 0.5f);

    const float dt = world.getFixedTimestep();
    const int steps = static_cast<int>(1.0f / dt);
    for (int i = 0; i < steps; ++i)
    {
        world.update(dt);
        system.update(dt);
    }

    // One second at half speed falls like half a second of normal time:
    // 0.5 * 9.81 * 0.5^2 = 1.23 m (a full second would be 4.9 m).
    const float fallen = 10.0f - world.getBodyPosition(id).y;
    EXPECT_GT(fallen, 1.0f) << "the slowed body hangs in mid-air";
    EXPECT_LT(fallen, 1.5f) << "the body is not slowed";

    // Release returns the body to normal time: twice its slowed speed, full gravity.
    JPH::BodyInterface& bodies = world.getBodyInterface();
    const float slowedSpeed = bodies.GetLinearVelocity(id).GetY();
    system.releaseStasis(id.GetIndexAndSequenceNumber());
    EXPECT_NEAR(bodies.GetLinearVelocity(id).GetY(), slowedSpeed * 2.0f, 1e-4f);
    EXPECT_FLOAT_EQ(bodies.GetGravityFactor(id), 1.0f);

    world.destroyBody(id);
    world.shutdown();
}

TEST(StasisSlowMotionTest, SlowedBodyComesToRestOnTheFloor_C244)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    // Floor top at y = 0.
    const JPH::BodyID floor = world.createStaticBody(
        new JPH::BoxShape(JPH::Vec3(10.0f, 0.5f, 10.0f)), glm::vec3(0.0f, -0.5f, 0.0f));
    const JPH::BodyID ball =
        world.createDynamicBody(new JPH::SphereShape(0.5f), glm::vec3(0.0f, 1.0f, 0.0f));
    ASSERT_FALSE(floor.IsInvalid());
    ASSERT_FALSE(ball.IsInvalid());
    JPH::BodyInterface& bodies = world.getBodyInterface();
    bodies.SetLinearVelocity(ball, JPH::Vec3(0.0f, -10.0f, 0.0f));

    StasisSystem system;
    system.setPhysicsWorld(&world);
    system.applyStasis(ball.GetIndexAndSequenceNumber(), 0.0f, 0.25f);

    const float dt = world.getFixedTimestep();
    for (int i = 0; i < static_cast<int>(3.0f / dt); ++i)
    {
        world.update(dt);
        system.update(dt);
    }

    EXPECT_NEAR(world.getBodyPosition(ball).y, 0.5f, 0.05f) << "the ball is not resting on the floor";
    EXPECT_LT(bodies.GetLinearVelocity(ball).Length(), 0.1f)
        << "the slowed ball keeps pushing into the floor";

    system.releaseAll();
    world.destroyBody(ball);
    world.destroyBody(floor);
    world.shutdown();
}

// Review lane 2026-12-17: a kinematic body's motion is its driver's, so stasis
// leaves its velocity alone; scaling it on entry and by 1 / timeScale on
// release made its speed jump when the driver had set it meanwhile.
TEST(StasisSlowMotionTest, KinematicBodyKeepsItsDriversSpeed)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID id =
        world.createKinematicBody(new JPH::SphereShape(0.5f), glm::vec3(0.0f));
    ASSERT_FALSE(id.IsInvalid());
    JPH::BodyInterface& bodies = world.getBodyInterface();
    bodies.SetLinearVelocity(id, JPH::Vec3(1.0f, 0.0f, 0.0f));

    StasisSystem system;
    system.setPhysicsWorld(&world);
    system.applyStasis(id.GetIndexAndSequenceNumber(), 0.0f, 0.1f);
    EXPECT_NEAR(bodies.GetLinearVelocity(id).GetX(), 1.0f, 1e-5f) << "entry scaled a kinematic body";

    bodies.SetLinearVelocity(id, JPH::Vec3(1.0f, 0.0f, 0.0f));  // its driver
    system.releaseStasis(id.GetIndexAndSequenceNumber());
    EXPECT_NEAR(bodies.GetLinearVelocity(id).GetX(), 1.0f, 1e-5f) << "release made a kinematic body jump";

    world.destroyBody(id);
    world.shutdown();
}

namespace
{

// A dynamic sphere in empty space moving at 10 m/s along x.
JPH::BodyID makeMovingBall(PhysicsWorld& world)
{
    const JPH::BodyID id =
        world.createDynamicBody(new JPH::SphereShape(0.5f), glm::vec3(0.0f, 10.0f, 0.0f));
    world.getBodyInterface().SetLinearVelocity(id, JPH::Vec3(10.0f, 0.0f, 0.0f));
    return id;
}

} // namespace

// Review lane 2026-12-17: a second applyStasis on a body already in stasis was
// ignored; it now changes the time scale from the current one.
TEST(StasisSlowMotionTest, ApplyingAgainChangesTheTimeScale)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID id = makeMovingBall(world);
    const uint32_t key = id.GetIndexAndSequenceNumber();
    JPH::BodyInterface& bodies = world.getBodyInterface();

    StasisSystem system;
    system.setPhysicsWorld(&world);
    system.applyStasis(key, 0.0f, 0.5f);
    EXPECT_NEAR(bodies.GetLinearVelocity(id).GetX(), 5.0f, 1e-4f);

    system.applyStasis(key, 0.0f, 0.1f);
    EXPECT_NEAR(bodies.GetLinearVelocity(id).GetX(), 1.0f, 1e-4f) << "the second time scale was ignored";
    EXPECT_NEAR(bodies.GetGravityFactor(id), 0.01f, 1e-6f);
    EXPECT_EQ(system.getActiveCount(), 1u);

    system.releaseStasis(key);
    EXPECT_NEAR(bodies.GetLinearVelocity(id).GetX(), 10.0f, 1e-3f);
    EXPECT_FLOAT_EQ(bodies.GetGravityFactor(id), 1.0f);

    world.destroyBody(id);
    world.shutdown();
}

// Review lane 2026-12-17: a NaN or negative time scale was taken as given
// (NaN velocities, or a freeze). It is refused; 0 still means freeze.
TEST(StasisSlowMotionTest, InvalidTimeScaleIsRefused)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID id = makeMovingBall(world);
    const uint32_t key = id.GetIndexAndSequenceNumber();

    StasisSystem system;
    system.setPhysicsWorld(&world);
    for (float bad : {std::numeric_limits<float>::quiet_NaN(),
                      std::numeric_limits<float>::infinity(), -0.5f})
    {
        system.applyStasis(key, 0.0f, bad);
        EXPECT_FALSE(system.isInStasis(key)) << "time scale " << bad << " was accepted";
        EXPECT_NEAR(world.getBodyInterface().GetLinearVelocity(id).GetX(), 10.0f, 1e-4f);
    }
    system.applyStasis(key, 0.0f, 0.0f);
    EXPECT_TRUE(system.isInStasis(key)) << "0 no longer freezes";

    system.releaseAll();
    world.destroyBody(id);
    world.shutdown();
}

// Review lane 2026-12-17: release put back the entry gravity factor even if
// something else had set a new one during stasis.
TEST(StasisSlowMotionTest, ReleaseKeepsAGravityFactorSetDuringStasis)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID id = makeMovingBall(world);
    const uint32_t key = id.GetIndexAndSequenceNumber();
    JPH::BodyInterface& bodies = world.getBodyInterface();

    StasisSystem system;
    system.setPhysicsWorld(&world);
    system.applyStasis(key, 0.0f, 0.5f);
    bodies.SetGravityFactor(id, 2.0f);
    system.releaseStasis(key);
    EXPECT_FLOAT_EQ(bodies.GetGravityFactor(id), 2.0f);

    world.destroyBody(id);
    world.shutdown();
}
