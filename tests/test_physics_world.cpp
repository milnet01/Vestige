// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_world.cpp
/// @brief Unit tests for the PhysicsWorld subsystem.
#include "physics/physics_world.h"
#include "physics/jolt_helpers.h"
#include "core/logger.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <limits>
#include <string>
#include <thread>
#include <vector>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Initialization and shutdown
// ---------------------------------------------------------------------------

TEST(PhysicsWorld, InitializeAndShutdown)
{
    PhysicsWorld world;
    EXPECT_FALSE(world.isInitialized());

    EXPECT_TRUE(world.initialize());
    EXPECT_TRUE(world.isInitialized());

    world.shutdown();
    EXPECT_FALSE(world.isInitialized());
}

TEST(PhysicsWorld, DoubleInitializeIsSafe)
{
    PhysicsWorld world;
    EXPECT_TRUE(world.initialize());
    EXPECT_TRUE(world.initialize());  // Should warn but not crash
    world.shutdown();
}

// 3D_E-0874: Jolt's factory is process-wide. Each world made its
// own and deleted it on shutdown, so a second world leaked the first's and
// shutting either down left the other with none.
TEST(PhysicsWorld, ShuttingOneWorldDownKeepsTheOthersFactory)
{
    PhysicsWorld first;
    PhysicsWorld second;
    ASSERT_TRUE(first.initialize());
    ASSERT_TRUE(second.initialize());

    first.shutdown();
    EXPECT_NE(JPH::Factory::sInstance, nullptr) << "the live world lost Jolt's factory";

    second.shutdown();
    EXPECT_EQ(JPH::Factory::sInstance, nullptr) << "the last world left the factory behind";
}

TEST(PhysicsWorld, ShutdownWithoutInitializeIsSafe)
{
    PhysicsWorld world;
    world.shutdown();  // Should be a no-op
}

// ---------------------------------------------------------------------------
// Body creation
// ---------------------------------------------------------------------------

TEST(PhysicsWorld, CreateStaticBody)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyID id = world.createStaticBody(box, glm::vec3(0, 0, 0));
    EXPECT_FALSE(id.IsInvalid());

    glm::vec3 pos = world.getBodyPosition(id);
    EXPECT_NEAR(pos.x, 0.0f, 0.001f);
    EXPECT_NEAR(pos.y, 0.0f, 0.001f);
    EXPECT_NEAR(pos.z, 0.0f, 0.001f);

    world.destroyBody(id);
    world.shutdown();
}

TEST(PhysicsWorld, CreateDynamicBody)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::SphereShape* sphere = new JPH::SphereShape(0.5f);
    JPH::BodyID id = world.createDynamicBody(sphere, glm::vec3(0, 10, 0));
    EXPECT_FALSE(id.IsInvalid());

    // Active body count should be 1
    EXPECT_EQ(world.getActiveBodyCount(), 1u);

    world.destroyBody(id);
    world.shutdown();
}

TEST(PhysicsWorld, CreateKinematicBody)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
    JPH::BodyID id = world.createKinematicBody(box, glm::vec3(5, 0, 0));
    EXPECT_FALSE(id.IsInvalid());

    EXPECT_GE(world.getActiveBodyCount(), 1u);

    // Slice 18 Ts1: pin the motion type explicitly — without this, a
    // static body would also pass the active-count check.
    EXPECT_EQ(world.getBodyMotionType(id), JPH::EMotionType::Kinematic);

    world.destroyBody(id);
    world.shutdown();
}

// ---------------------------------------------------------------------------
// Physics step
// ---------------------------------------------------------------------------

TEST(PhysicsWorld, DynamicBodyFallsUnderGravity)
{
    PhysicsWorld world;
    PhysicsWorldConfig config;
    config.fixedTimestep = 1.0f / 60.0f;
    ASSERT_TRUE(world.initialize(config));

    // Create a floor
    JPH::BoxShape* floor = new JPH::BoxShape(JPH::Vec3(50, 0.5f, 50));
    world.createStaticBody(floor, glm::vec3(0, -0.5f, 0));

    // Create a dynamic sphere above the floor
    JPH::SphereShape* sphere = new JPH::SphereShape(0.25f);
    JPH::BodyID ballId = world.createDynamicBody(sphere, glm::vec3(0, 5, 0));

    float initialY = world.getBodyPosition(ballId).y;
    EXPECT_NEAR(initialY, 5.0f, 0.01f);

    // Step for 1 second (60 steps at 1/60)
    for (int i = 0; i < 60; ++i)
    {
        world.update(1.0f / 60.0f);
    }

    float finalY = world.getBodyPosition(ballId).y;
    // Ball should have fallen significantly (but stopped on the floor)
    EXPECT_LT(finalY, initialY);

    world.shutdown();
}

// 3D_E-1367 INV-1: in the editor's Edit mode the world is paused and no
// body moves, however many frames pass.
TEST(PhysicsWorld, PausedWorldDoesNotStep)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    EXPECT_FALSE(world.isPaused());

    JPH::SphereShape* sphere = new JPH::SphereShape(0.25f);
    JPH::BodyID ballId = world.createDynamicBody(sphere, glm::vec3(0, 5, 0));

    world.setPaused(true);
    for (int i = 0; i < 120; ++i)
    {
        world.update(1.0f / 60.0f);
    }
    EXPECT_NEAR(world.getBodyPosition(ballId).y, 5.0f, 1e-4f) << "a paused world stepped";

    world.setPaused(false);
    for (int i = 0; i < 30; ++i)
    {
        world.update(1.0f / 60.0f);
    }
    EXPECT_LT(world.getBodyPosition(ballId).y, 4.9f) << "resuming did not step";

    world.shutdown();
}

TEST(PhysicsWorld, StaticBodyDoesNotMove)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
    JPH::BodyID id = world.createStaticBody(box, glm::vec3(3, 7, -2));

    // Step physics
    for (int i = 0; i < 60; ++i)
    {
        world.update(1.0f / 60.0f);
    }

    glm::vec3 pos = world.getBodyPosition(id);
    EXPECT_NEAR(pos.x, 3.0f, 0.001f);
    EXPECT_NEAR(pos.y, 7.0f, 0.001f);
    EXPECT_NEAR(pos.z, -2.0f, 0.001f);

    world.shutdown();
}

// ---------------------------------------------------------------------------
// Body manipulation
// ---------------------------------------------------------------------------

TEST(PhysicsWorld, SetKinematicBodyTransform)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyID id = world.createKinematicBody(box, glm::vec3(0, 0, 0));

    world.setBodyTransform(id, glm::vec3(10, 20, 30), glm::quat(1, 0, 0, 0));

    glm::vec3 pos = world.getBodyPosition(id);
    EXPECT_NEAR(pos.x, 10.0f, 0.01f);
    EXPECT_NEAR(pos.y, 20.0f, 0.01f);
    EXPECT_NEAR(pos.z, 30.0f, 0.01f);

    world.shutdown();
}

TEST(PhysicsWorld, ApplyImpulse)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::SphereShape* sphereA = new JPH::SphereShape(0.5f);
    JPH::SphereShape* sphereB = new JPH::SphereShape(0.5f);
    JPH::BodyID impulsed = world.createDynamicBody(sphereA, glm::vec3(0, 5, 0));
    JPH::BodyID control  = world.createDynamicBody(sphereB, glm::vec3(0, 5, 0));

    // Apply a strong horizontal impulse to one body only.
    world.applyImpulse(impulsed, glm::vec3(100, 0, 0));

    // Step several frames so the post-impulse X travel is unambiguous on every
    // toolchain. A single 1/60 s step lands right at the threshold, and the
    // first-step integration differs enough between MSVC and GCC (Jolt SIMD /
    // FP rounding) to straddle it; over many steps the constant-velocity travel
    // dominates and both platforms clear the gap by a wide margin.
    for (int i = 0; i < 30; ++i)
    {
        world.update(1.0f / 60.0f);
    }

    // Slice 18 Ts1: compare the impulsed body against a control that
    // received no impulse. Gravity alone (no impulse) would not produce
    // any horizontal motion, so a body whose X moves significantly past
    // the control's X confirms the impulse landed in the +X direction.
    const float impulsedX = world.getBodyPosition(impulsed).x;
    const float controlX  = world.getBodyPosition(control).x;
    EXPECT_GT(impulsedX - controlX, 0.5f)
        << "impulse along +X should produce a >0.5m X-gap vs the control";

    world.shutdown();
}

TEST(PhysicsWorld, DestroyInvalidBodyIsSafe)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Destroying an invalid body ID should not crash
    world.destroyBody(JPH::BodyID());

    world.shutdown();
}

// ---------------------------------------------------------------------------
// Phase 10.9 Ph2: rayCast (dir, maxDistance, ignoreBody) overload
// ---------------------------------------------------------------------------
// The newer overload separates direction from maxDistance and writes
// the hit distance in world units, removing the `dir * range` then
// `fraction * range` double-scaling pattern at the call site. It also
// takes an optional ignoreBodyId for self-hit exclusion (Phase 11B
// combat / grab need this to skip the player's own collider).

TEST(PhysicsWorldRayCast, Ph2_HitDistanceIsWorldUnits)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Static box centred at (5, 0, 0), half-extents (1, 1, 1) — front
    // face at x = 4. Cast from origin along +X, range 10.
    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
    JPH::BodyID b = world.createStaticBody(box, glm::vec3(5, 0, 0));

    JPH::BodyID hitBody;
    float hitDistance = -1.0f;
    const bool hit = world.rayCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                   10.0f, hitBody, hitDistance);
    EXPECT_TRUE(hit);
    EXPECT_EQ(hitBody, b);
    // Front face is at x = 4; hit distance is in world units, not a
    // fraction. Old API would have set outFraction = 0.4 (= 4 / 10).
    EXPECT_NEAR(hitDistance, 4.0f, 1e-3f);

    world.shutdown();
}

TEST(PhysicsWorldRayCast, Ph2_IgnoreBodyExcludesSelfHit)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* nearBox = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BoxShape* farBox = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyID near_ = world.createStaticBody(nearBox, glm::vec3(2, 0, 0));
    JPH::BodyID far_ = world.createStaticBody(farBox, glm::vec3(8, 0, 0));

    // Without filter, the closer body wins.
    JPH::BodyID hit;
    float distance = 0.0f;
    EXPECT_TRUE(world.rayCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                              20.0f, hit, distance));
    EXPECT_EQ(hit, near_);

    // With ignoreBody = near_, the cast skips it and lands on far_.
    EXPECT_TRUE(world.rayCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                              20.0f, hit, distance, near_));
    EXPECT_EQ(hit, far_);
    EXPECT_GT(distance, 5.0f);  // Front face of far_ at x = 7.5

    world.shutdown();
}

TEST(PhysicsWorldRayCast, Ph2_ZeroOrNegativeRangeMisses)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
    world.createStaticBody(box, glm::vec3(2, 0, 0));

    JPH::BodyID hit;
    float distance = 0.0f;
    EXPECT_FALSE(world.rayCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                               0.0f, hit, distance));
    EXPECT_FALSE(world.rayCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                               -1.0f, hit, distance));

    world.shutdown();
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 7 Ph3: sphereCast (dir, radius, maxDistance, ignoreBody)
// ---------------------------------------------------------------------------
// Mirrors the preferred rayCast shape: direction + range separated, world-
// unit hit distance, optional self-exclude. Pulled forward from Phase 10.8
// CM3 (third-person camera boom-arm wall sweep).

TEST(PhysicsWorldSphereCast, Ph3_HitDistanceIsWorldUnits)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Static box centred at (5, 0, 0), half-extents (1, 1, 1) — front
    // face at x = 4. Sweep a unit sphere from origin along +X, range 10.
    // Sphere centre first contacts the front face at x = 4 - 1 = 3 (the
    // sphere's leading edge touches at x = 4).
    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
    JPH::BodyID b = world.createStaticBody(box, glm::vec3(5, 0, 0));

    JPH::BodyID hitBody;
    float hitDistance = -1.0f;
    const bool hit = world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                      1.0f, 10.0f, hitBody, hitDistance);
    EXPECT_TRUE(hit);
    EXPECT_EQ(hitBody, b);
    // Hit distance is the sphere-centre travel: front face at x = 4,
    // sphere radius 1, so centre-to-contact is 3.0 world units.
    EXPECT_NEAR(hitDistance, 3.0f, 1e-2f);

    world.shutdown();
}

TEST(PhysicsWorldSphereCast, Ph3_IgnoreBodyExcludesSelfHit)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* nearBox = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BoxShape* farBox = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyID near_ = world.createStaticBody(nearBox, glm::vec3(2, 0, 0));
    JPH::BodyID far_  = world.createStaticBody(farBox, glm::vec3(8, 0, 0));

    // Without filter, the closer body wins.
    JPH::BodyID hit;
    float distance = 0.0f;
    EXPECT_TRUE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                 0.25f, 20.0f, hit, distance));
    EXPECT_EQ(hit, near_);

    // With ignoreBody = near_, the cast skips it and lands on far_.
    EXPECT_TRUE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                 0.25f, 20.0f, hit, distance, near_));
    EXPECT_EQ(hit, far_);

    world.shutdown();
}

TEST(PhysicsWorldSphereCast, Ph3_ZeroOrNegativeRangeOrRadiusMisses)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
    world.createStaticBody(box, glm::vec3(2, 0, 0));

    JPH::BodyID hit;
    float distance = 0.0f;
    EXPECT_FALSE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                  0.5f, 0.0f, hit, distance));
    EXPECT_FALSE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                  0.5f, -1.0f, hit, distance));
    EXPECT_FALSE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                  0.0f, 5.0f, hit, distance));
    EXPECT_FALSE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                  -0.5f, 5.0f, hit, distance));

    world.shutdown();
}

TEST(PhysicsWorldSphereCast, Ph3_NoHitReturnsFalse)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    // No bodies at all — sweep into empty space.

    JPH::BodyID hit;
    float distance = 99.0f;
    EXPECT_FALSE(world.sphereCast(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0),
                                  1.0f, 10.0f, hit, distance));

    world.shutdown();
}

// ---------------------------------------------------------------------------
// Coordinate conversion helpers
// ---------------------------------------------------------------------------

TEST(JoltHelpers, Vec3RoundTrip)
{
    glm::vec3 original(1.5f, -2.7f, 3.14f);
    JPH::Vec3 jv = toJolt(original);
    glm::vec3 result = toGlm(jv);

    EXPECT_NEAR(result.x, original.x, 1e-5f);
    EXPECT_NEAR(result.y, original.y, 1e-5f);
    EXPECT_NEAR(result.z, original.z, 1e-5f);
}

TEST(JoltHelpers, QuatRoundTrip)
{
    glm::quat original = glm::angleAxis(glm::radians(45.0f), glm::vec3(0, 1, 0));
    JPH::Quat jq = toJolt(original);
    glm::quat result = toGlm(jq);

    EXPECT_NEAR(result.w, original.w, 1e-5f);
    EXPECT_NEAR(result.x, original.x, 1e-5f);
    EXPECT_NEAR(result.y, original.y, 1e-5f);
    EXPECT_NEAR(result.z, original.z, 1e-5f);
}

// ---------------------------------------------------------------------------
// Guards on bad input (review 2026-12-03: C-250, C-489, C-490)
// ---------------------------------------------------------------------------

namespace
{

size_t countLogged(LogLevel level, const std::string& needle)
{
    size_t n = 0;
    for (const LogEntry& entry : Logger::getEntries())
    {
        if (entry.level == level && entry.message.find(needle) != std::string::npos)
        {
            ++n;
        }
    }
    return n;
}

} // namespace

// C-250: past maxBodies Jolt hands back an invalid BodyID. Each create call
// says so in the log instead of passing the invalid ID on silently.
TEST(PhysicsWorld, CreatingPastTheBodyLimitLogsAnError)
{
    PhysicsWorldConfig config;
    config.maxBodies = 2;
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize(config));

    JPH::Ref<JPH::Shape> box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    ASSERT_FALSE(world.createStaticBody(box, glm::vec3(0.0f)).IsInvalid());
    ASSERT_FALSE(world.createStaticBody(box, glm::vec3(5.0f, 0.0f, 0.0f)).IsInvalid());

    Logger::clearEntries();
    EXPECT_TRUE(world.createStaticBody(box, glm::vec3(10.0f, 0.0f, 0.0f)).IsInvalid());
    EXPECT_TRUE(world.createDynamicBody(box, glm::vec3(15.0f, 0.0f, 0.0f),
                                        glm::quat(1, 0, 0, 0), 1.0f).IsInvalid());
    EXPECT_TRUE(world.createKinematicBody(box, glm::vec3(20.0f, 0.0f, 0.0f)).IsInvalid());
    EXPECT_EQ(countLogged(LogLevel::Error, "body limit"), 3u)
        << "each refused body must be reported";

    world.shutdown();
}

// C-489: a timestep of zero or less made update() loop forever (the
// accumulator never drops below a zero step); a non-finite one never steps.
TEST(PhysicsWorld, NonPositiveOrNonFiniteTimestepIsRefused)
{
    const float steps[] = {0.0f, -1.0f / 60.0f,
                           std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::infinity()};
    for (float step : steps)
    {
        PhysicsWorldConfig config;
        config.fixedTimestep = step;
        PhysicsWorld world;
        EXPECT_FALSE(world.initialize(config)) << "timestep " << step;
        EXPECT_FALSE(world.isInitialized()) << "timestep " << step;
        world.shutdown();
    }
}

// C-489: a NaN frame time poisoned the accumulator, so the world never
// stepped again; a negative one held back the next steps.
TEST(PhysicsWorld, NonFiniteOrNegativeFrameTimeIsIgnored)
{
    const float badFrames[] = {std::numeric_limits<float>::quiet_NaN(),
                               -std::numeric_limits<float>::infinity(), -1.0f};
    for (float bad : badFrames)
    {
        PhysicsWorld world;
        ASSERT_TRUE(world.initialize());
        JPH::Ref<JPH::Shape> ball = new JPH::SphereShape(0.5f);
        const JPH::BodyID id = world.createDynamicBody(ball, glm::vec3(0.0f, 10.0f, 0.0f),
                                                       glm::quat(1, 0, 0, 0), 1.0f);
        world.update(bad);
        world.update(world.getFixedTimestep());  // Exactly one step.

        EXPECT_LT(world.getBodyInterface().GetLinearVelocity(id).GetY(), -0.01f)
            << "the world stopped stepping after a frame time of " << bad;
        world.shutdown();
    }
}

namespace
{

/// A world with one static floor box whose top is at y = 0. A test checks
/// @a ready and @a floor before relying on them.
struct FloorWorld
{
    PhysicsWorld world;
    JPH::BodyID floor;
    bool ready = false;

    FloorWorld()
    {
        ready = world.initialize();
        if (ready)
        {
            JPH::Ref<JPH::Shape> box = new JPH::BoxShape(JPH::Vec3(10.0f, 0.5f, 10.0f));
            floor = world.createStaticBody(box, glm::vec3(0.0f, -0.5f, 0.0f));
        }
    }
    ~FloorWorld() { world.shutdown(); }
};

} // namespace

// C-490 (spec.md: a miss leaves outBodyId invalid): a miss used to leave
// whatever the caller passed in, so a reused ID looked like a hit.
TEST(PhysicsWorldRayCast, MissClearsTheHitBody)
{
    FloorWorld fw;
    ASSERT_TRUE(fw.ready);
    ASSERT_FALSE(fw.floor.IsInvalid());
    const glm::vec3 above(0.0f, 5.0f, 0.0f);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);

    JPH::BodyID out = fw.floor;
    float distance = -1.0f;
    EXPECT_FALSE(fw.world.rayCast(above, up, 10.0f, out, distance));
    EXPECT_TRUE(out.IsInvalid()) << "rayCast(maxDistance)";

    out = fw.floor;
    float fraction = -1.0f;
    EXPECT_FALSE(fw.world.rayCast(above, up * 10.0f, out, fraction));
    EXPECT_TRUE(out.IsInvalid()) << "rayCast(direction)";

    out = fw.floor;
    EXPECT_FALSE(fw.world.sphereCast(above, up, 0.5f, 10.0f, out, distance));
    EXPECT_TRUE(out.IsInvalid()) << "sphereCast";
}

// C-490 (spec.md): a zero-length direction is no cast at all, even from
// inside a body.
TEST(PhysicsWorldRayCast, ZeroLengthDirectionMisses)
{
    FloorWorld fw;
    ASSERT_TRUE(fw.ready);
    ASSERT_FALSE(fw.floor.IsInvalid());
    const glm::vec3 insideFloor(0.0f, -0.5f, 0.0f);
    const glm::vec3 zero(0.0f);

    JPH::BodyID out = fw.floor;
    float distance = -1.0f;
    EXPECT_FALSE(fw.world.rayCast(insideFloor, zero, 10.0f, out, distance));
    EXPECT_TRUE(out.IsInvalid()) << "rayCast(maxDistance)";

    out = fw.floor;
    float fraction = -1.0f;
    EXPECT_FALSE(fw.world.rayCast(insideFloor, zero, out, fraction));
    EXPECT_TRUE(out.IsInvalid()) << "rayCast(direction)";

    out = fw.floor;
    EXPECT_FALSE(fw.world.sphereCast(insideFloor, zero, 0.5f, 10.0f, out, distance));
    EXPECT_TRUE(out.IsInvalid()) << "sphereCast";
}

// 3D_E-1498: the errors of a step that has more contacts than the world's
// limits were dropped, so objects sank into each other without a word.
TEST(PhysicsWorld, TooManyContactsAreLoggedOncePerKind_1498)
{
    // Boxes in a row on the floor, each touching its neighbours.
    const auto logsOf = [](const PhysicsWorldConfig& config)
    {
        PhysicsWorld world;
        EXPECT_TRUE(world.initialize(config));
        JPH::Ref<JPH::Shape> floor = new JPH::BoxShape(JPH::Vec3(200.0f, 0.5f, 10.0f));
        world.createStaticBody(floor, glm::vec3(0.0f, -0.5f, 0.0f));
        JPH::Ref<JPH::Shape> box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
        for (int i = 0; i < 200; ++i)
        {
            world.createDynamicBody(box, glm::vec3(static_cast<float>(i) - 100.0f, 0.5f, 0.0f));
        }
        Logger::clearEntries();
        for (int i = 0; i < 20; ++i)
        {
            world.update(world.getFixedTimestep());
        }
        world.shutdown();
    };

    PhysicsWorldConfig tiny;
    tiny.maxBodyPairs = 4;
    tiny.maxContactConstraints = 4;
    logsOf(tiny);
    EXPECT_EQ(countLogged(LogLevel::Error, "(maxBodyPairs)"), 1u);
    EXPECT_LE(countLogged(LogLevel::Error, "contacts solved (maxContactConstraints)"), 1u);
    EXPECT_LE(countLogged(LogLevel::Error, "contacts kept (maxContactConstraints)"), 1u);

    // Room for the pairs, but not for where they touch. Both come out of one
    // store, which threads would empty in any order, so one thread.
    PhysicsWorldConfig fewKept;
    fewKept.threadCount = 0;
    fewKept.maxBodyPairs = 8;
    fewKept.maxContactConstraints = 4;
    logsOf(fewKept);
    EXPECT_EQ(countLogged(LogLevel::Error, "contacts kept (maxContactConstraints)"), 1u);

    PhysicsWorldConfig fewContacts;
    fewContacts.maxContactConstraints = 4;
    logsOf(fewContacts);
    EXPECT_EQ(countLogged(LogLevel::Error, "contacts solved (maxContactConstraints)"), 1u);

    logsOf(PhysicsWorldConfig{});
    EXPECT_EQ(countLogged(LogLevel::Error, "touch at once"), 0u) << "at the default limits";
}

// 3D_E-1498: what a heap as large as the body limit needs.
TEST(PhysicsWorld, TheContactLimitsFitTheBodyLimit_1498)
{
    const PhysicsWorldConfig config;
    EXPECT_GE(config.maxBodyPairs, 4u * config.maxBodies);
    EXPECT_GE(config.maxContactConstraints, 3u * config.maxBodies);
}

namespace
{

/// A 1 kg ball in a world without gravity.
struct PushedBall
{
    PhysicsWorld world;
    JPH::BodyID ball;

    PushedBall()
    {
        EXPECT_TRUE(world.initialize());
        world.getSystem()->SetGravity(JPH::Vec3::sZero());
        ball = world.createDynamicBody(new JPH::SphereShape(0.5f), glm::vec3(0.0f));
    }
    ~PushedBall() { world.shutdown(); }

    float speed() { return world.getBodyInterface().GetLinearVelocity(ball).GetX(); }
};

} // namespace

// 3D_E-1499: a frame without a step left its force to pile up on the next one's,
// and only the first of a frame's steps had any.
TEST(PhysicsWorld, APushEveryFrameIsAsStrongAtAnyFrameRate_1499)
{
    for (const int framesPerSecond : {30, 60, 144})
    {
        PushedBall pushed;
        for (int i = 0; i < framesPerSecond; ++i)
        {
            pushed.world.applyForce(pushed.ball, glm::vec3(10.0f, 0.0f, 0.0f));
            pushed.world.update(1.0f / static_cast<float>(framesPerSecond));
        }
        // 10 N on 1 kg for a second, less the ball's damping; one step is 0.17.
        EXPECT_NEAR(pushed.speed(), 9.75f, 0.4f) << framesPerSecond << " FPS";
    }
}

TEST(PhysicsWorld, ForcesOfOneFrameAddUpAndEndWithIt_1499)
{
    PushedBall pushed;
    const float step = pushed.world.getFixedTimestep();
    pushed.world.applyForce(pushed.ball, glm::vec3(60.0f, 0.0f, 0.0f));
    pushed.world.applyForce(pushed.ball, glm::vec3(60.0f, 0.0f, 0.0f));
    pushed.world.update(0.5f * step);  // No step: the push waits.
    EXPECT_EQ(pushed.speed(), 0.0f);
    pushed.world.update(step);
    EXPECT_NEAR(pushed.speed(), 1.0f, 0.01f) << "120 N for half a step";
    pushed.world.update(step);
    EXPECT_NEAR(pushed.speed(), 1.0f, 0.01f) << "nobody pushes any more";

    pushed.world.applyForce(pushed.ball, glm::vec3(60.0f, 0.0f, 0.0f));
    pushed.world.setPaused(true);
    pushed.world.update(step);
    pushed.world.setPaused(false);
    pushed.world.update(step);
    EXPECT_NEAR(pushed.speed(), 1.0f, 0.01f) << "a push from before Edit mode";
}

// 3D_E-1499: a frame that ran two steps gave a push of one frame twice over.
TEST(PhysicsWorld, APushOfOneFrameLastsThatFrame_1499)
{
    for (const float frameTime : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f, 1.0f / 240.0f})
    {
        PushedBall pushed;
        pushed.world.applyForce(pushed.ball, glm::vec3(600.0f, 0.0f, 0.0f));
        for (int i = 0; i < 5; ++i)
        {
            pushed.world.update(frameTime);
        }
        EXPECT_NEAR(pushed.speed(), 600.0f * frameTime, 0.02f * 600.0f * frameTime)
            << 1.0f / frameTime << " FPS";
    }
}

// 3D_E-1499: above 60 FPS a force that waited for a step was replaced by the
// next frame's, however weak that was.
TEST(PhysicsWorld, AWeakPushDoesNotReplaceAStrongOne_1499)
{
    PushedBall pushed;
    const float frameTime = 0.25f * pushed.world.getFixedTimestep();
    pushed.world.applyForce(pushed.ball, glm::vec3(600.0f, 0.0f, 0.0f));
    for (int i = 0; i < 5; ++i)
    {
        pushed.world.update(frameTime);
        pushed.world.applyForce(pushed.ball, glm::vec3(0.1f, 0.0f, 0.0f));
    }
    EXPECT_NEAR(pushed.speed(), 600.0f * frameTime, 0.05f);
}

TEST(PhysicsWorld, APushWaitsWhileTheGameIsPaused_1499)
{
    PushedBall pushed;
    const float step = pushed.world.getFixedTimestep();
    pushed.world.applyForce(pushed.ball, glm::vec3(60.0f, 0.0f, 0.0f));
    pushed.world.update(0.5f * step);  // Half of it waits for a step,
    pushed.world.applyForce(pushed.ball, glm::vec3(60.0f, 0.0f, 0.0f));  // all of this one.
    pushed.world.setSuspended(true);
    for (int i = 0; i < 10; ++i)
    {
        pushed.world.update(step);
        pushed.world.applyForce(pushed.ball, glm::vec3(60.0f, 0.0f, 0.0f));  // No time passes.
    }
    pushed.world.setSuspended(false);
    EXPECT_EQ(pushed.speed(), 0.0f);
    pushed.world.update(step);
    pushed.world.update(step);
    EXPECT_NEAR(pushed.speed(), 1.5f, 0.02f);
}

// 3D_E-1499: a step got the push of every frame since the step before, so a
// steady one came in bursts, and a joint that holds it broke.
TEST(PhysicsWorld, ASteadyPushIsAsStrongOnEveryStep_1499)
{
    constexpr float PUSH = 600.0f;
    for (const int framesPerSecond : {30, 60, 70, 144})
    {
        SCOPED_TRACE(framesPerSecond);
        PushedBall pushed;
        constexpr float MASS = 100.0f;
        const JPH::BodyID crate = pushed.world.createDynamicBody(
            new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f)), glm::vec3(0.0f, 10.0f, 0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), MASS);
        const JPH::BodyID held = pushed.world.createDynamicBody(
            new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f)), glm::vec3(0.0f, 20.0f, 0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), MASS);
        const ConstraintHandle joint = pushed.world.addFixedConstraint(JPH::BodyID(), held);
        pushed.world.getConstraint(joint)->setBreakForce(1000.0f);
        {
            const JPH::BodyLockWrite lock(pushed.world.getSystem()->GetBodyLockInterface(), crate);
            ASSERT_TRUE(lock.Succeeded());
            lock.GetBody().GetMotionProperties()->SetLinearDamping(0.0f);
        }

        // The push starts late in a step, which gets that much of it.
        pushed.world.update(0.9f * pushed.world.getFixedTimestep());
        std::vector<float> newtons;
        float speed = 0.0f;
        for (int i = 0; i < framesPerSecond; ++i)
        {
            pushed.world.applyForce(crate, glm::vec3(PUSH, 0.0f, 0.0f));
            pushed.world.applyForce(held, glm::vec3(PUSH, 0.0f, 0.0f));
            pushed.world.update(1.0f / static_cast<float>(framesPerSecond), [&](float step)
            {
                const float now = pushed.world.getBodyInterface().GetLinearVelocity(crate).GetX();
                newtons.push_back((now - speed) * MASS / step);
                speed = now;
                pushed.world.checkBreakableConstraints(step);
            });
        }
        ASSERT_GT(newtons.size(), 50u);
        EXPECT_NEAR(newtons.front(), 0.1f * PUSH, 1.0f);
        EXPECT_NEAR(*std::min_element(newtons.begin() + 1, newtons.end()), PUSH, 1.0f);
        EXPECT_NEAR(*std::max_element(newtons.begin() + 1, newtons.end()), PUSH, 1.0f);
        EXPECT_TRUE(pushed.world.getConstraint(joint)->isEnabled()) << "the joint broke";
    }
}

// 3D_E-1499: the world lives through four steps of a very long frame, and so
// does a push.
TEST(PhysicsWorld, APushOfAVeryLongFrameLastsAsLongAsTheWorldRuns_1499)
{
    PushedBall pushed;
    const float step = pushed.world.getFixedTimestep();
    pushed.world.applyForce(pushed.ball, glm::vec3(600.0f, 0.0f, 0.0f));
    pushed.world.update(1.0f);
    pushed.world.update(step);
    pushed.world.update(step);
    EXPECT_NEAR(pushed.speed(), 600.0f * 4.0f * step, 0.4f);
}

// Jobs the calling thread ran itself stay in Jolt's pool until a worker clears
// them. A worker that gets no processor time let the pool run empty, and a Debug
// build stopped there although Jolt waits and goes on.
TEST(PhysicsWorld, AnEmptyJobPoolIsWaitedForNotFatal)
{
    PhysicsWorld world;  // sets the engine's handler for Jolt's assertions
    ASSERT_TRUE(world.initialize());

    constexpr JPH::uint POOL_SIZE = 16;
    constexpr int JOB_COUNT = 64;
    JPH::JobSystemThreadPool pool(POOL_SIZE, 1, 1);
    std::atomic<bool> isWorkerHeld{false};
    std::atomic<bool> mayWorkerGoOn{false};
    const JPH::JobHandle holding = pool.CreateJob("hold", JPH::Color::sRed, [&]
    {
        isWorkerHeld = true;
        while (!mayWorkerGoOn) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    while (!isWorkerHeld) std::this_thread::yield();

    std::atomic<int> ran{0};
    std::thread release([&]
    {
        // Until the pool has had time to run empty.
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        EXPECT_LT(ran, JOB_COUNT) << "the pool never ran empty";
        mayWorkerGoOn = true;
    });
    JPH::JobSystem::Barrier* barrier = pool.CreateBarrier();
    for (int i = 0; i < JOB_COUNT; ++i)
    {
        barrier->AddJob(pool.CreateJob("count", JPH::Color::sGreen, [&] { ++ran; }));
        pool.WaitForJobs(barrier);
    }
    pool.DestroyBarrier(barrier);
    release.join();
    EXPECT_EQ(ran, JOB_COUNT);
}
