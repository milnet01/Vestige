// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_contact_event.cpp
/// @brief Collision-event bus tests (AX4 S3): a real dropped body produces one
///        Enter CollisionEvent carrying the body pair + point + approach speed;
///        a resting contact does not machine-gun the bus; removing a body
///        emits the paired Exit event.
#include "physics/physics_world.h"
#include "physics/contact_event.h"
#include "physics/ground_probe.h"
#include "physics/rigid_body.h"
#include "core/event_bus.h"
#include "scene/entity.h"

#include <gtest/gtest.h>

#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

/// Drives the world forward @a frames steps at 60 Hz.
void step(PhysicsWorld& world, int frames)
{
    for (int i = 0; i < frames; ++i)
    {
        world.update(1.0f / 60.0f);
    }
}

/// Sets @a floor up as a static floor whose top sits at Y=@a top, tagged Stone.
/// Takes the entity by reference — Entity is non-copyable/non-movable.
void setupFloor(Entity& floor, PhysicsWorld& world, float top = 0.0f)
{
    floor.transform.position = glm::vec3(0.0f, top - 0.5f, 0.0f);
    auto* rb = floor.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::STATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(50.0f, 0.5f, 50.0f);
    rb->surfaceMaterial = SurfaceMaterial::Stone;
    floor.update(0.0f);
    rb->createBody(world);
}

}  // namespace

TEST(ContactEvent, DroppedBodyFiresOneEnterEvent)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    EventBus bus;
    world.setEventBus(bus);

    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) { events.push_back(e); });

    Entity floor("Floor");
    setupFloor(floor, world);

    Entity ball("Ball");
    ball.transform.position = glm::vec3(0.0f, 3.0f, 0.0f);
    auto* ballRb = ball.addComponent<RigidBody>();
    ballRb->motionType = BodyMotionType::DYNAMIC;
    ballRb->shapeType = CollisionShapeType::BOX;
    ballRb->shapeSize = glm::vec3(0.5f);
    ballRb->surfaceMaterial = SurfaceMaterial::Metal;
    ball.update(0.0f);
    ballRb->createBody(world);

    step(world, 180);  // ~3 s — long enough to fall, hit, and settle.

    ASSERT_FALSE(events.empty()) << "a 3 m drop must produce an impact event";

    // The first Enter must carry the ball/floor pair + a real approach speed.
    const CollisionEvent& first = events.front();
    EXPECT_TRUE(first.isEnter);
    EXPECT_GE(first.approachSpeed, kMinImpactSpeed);

    const EntityId a = first.entityA;
    const EntityId b = first.entityB;
    const bool pairMatches =
        (a == ball.getId() && b == floor.getId()) ||
        (a == floor.getId() && b == ball.getId());
    EXPECT_TRUE(pairMatches) << "event must name the colliding entities";

    // Contact is at the floor surface (Y≈0) with a roughly vertical normal.
    EXPECT_NEAR(first.point.y, 0.0f, 0.6f);
    EXPECT_GT(std::abs(first.normal.y), 0.5f);

    // Threshold + throttle keep the count bounded — a settling box must not
    // machine-gun the bus into hundreds of events.
    const int enterCount = static_cast<int>(
        std::count_if(events.begin(), events.end(),
                      [](const CollisionEvent& e) { return e.isEnter; }));
    EXPECT_LE(enterCount, 10) << "resting/jittering contact must not spam";

    world.shutdown();
}

TEST(ContactEvent, RestingContactDoesNotKeepFiring)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    EventBus bus;
    world.setEventBus(bus);

    int enterCount = 0;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) {
        if (e.isEnter) ++enterCount;
    });

    Entity floor("Floor");
    setupFloor(floor, world);

    Entity box("Box");
    box.transform.position = glm::vec3(0.0f, 0.55f, 0.0f);  // barely above floor
    auto* rb = box.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.5f);
    box.update(0.0f);
    rb->createBody(world);

    step(world, 120);  // 2 s — let it settle.
    const int afterSettle = enterCount;
    step(world, 120);  // 2 s more — fully at rest now.
    const int delta = enterCount - afterSettle;

    EXPECT_LE(delta, 1) << "a body at rest must stop generating Enter events";

    world.shutdown();
}

/// The first contact of a box set down at @p height with @p velocity, on the
/// floor at Y=0. The box is 1 m and 2000 kg.
static CollisionEvent firstTouch(float height, float velocity)
{
    PhysicsWorld world;
    EXPECT_TRUE(world.initialize());
    EventBus bus;
    world.setEventBus(bus);
    std::vector<CollisionEvent> enters;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e)
    {
        if (e.isEnter)
        {
            enters.push_back(e);
        }
    });
    Entity floor("Floor");
    setupFloor(floor, world);
    Entity box("Box");
    box.transform.position = glm::vec3(0.0f, height, 0.0f);
    auto* rb = box.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeSize = glm::vec3(0.5f);
    rb->mass = 2000.0f;
    box.update(0.0f);
    rb->createBody(world);
    world.getBodyInterface().SetLinearVelocity(rb->getBodyId(), JPH::Vec3(0.0f, velocity, 0.0f));
    step(world, 5);
    EXPECT_FALSE(enters.empty()) << "it never touched the floor";
    const CollisionEvent first = enters.empty() ? CollisionEvent() : enters.front();
    world.shutdown();
    return first;
}

// Jolt reports a contact after adding the step's gravity, so a body that only
// rests came in at 0.16 m/s: 327 N*s for this one.
TEST(ContactEvent, RestingIsNotAHit)
{
    const CollisionEvent touch = firstTouch(0.5f, 0.0f);
    EXPECT_LT(touch.approachSpeed, 0.01f);
    EXPECT_LT(touch.impulse, 20.0f);
}

// A real hit is measured at the speed the body came in with.
TEST(ContactEvent, AHitIsMeasuredWithoutTheStepsGravity)
{
    const CollisionEvent touch = firstTouch(0.51f, -3.0f);
    EXPECT_NEAR(touch.approachSpeed, 3.0f, 0.02f);
    EXPECT_NEAR(touch.impulse, 6000.0f, 40.0f);
}

// The floor was made first, so the box is the entity with the higher id.
TEST(ContactEvent, OnlyTheBodyThatMovesBringsSpeedToAHit)
{
    const CollisionEvent touch = firstTouch(0.51f, -3.0f);
    const bool boxIsA = touch.entityA > touch.entityB;
    EXPECT_NEAR(boxIsA ? touch.ownSpeedA : touch.ownSpeedB, 3.0f, 0.02f);
    EXPECT_EQ(boxIsA ? touch.ownSpeedB : touch.ownSpeedA, 0.0f);
}

TEST(ContactEvent, RemovingBodyEmitsExit)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    EventBus bus;
    world.setEventBus(bus);

    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&](const CollisionEvent& e) { events.push_back(e); });

    Entity floor("Floor");
    setupFloor(floor, world);

    Entity ball("Ball");
    ball.transform.position = glm::vec3(0.0f, 0.55f, 0.0f);  // just above the floor
    auto* ballRb = ball.addComponent<RigidBody>();
    ballRb->motionType = BodyMotionType::DYNAMIC;
    ballRb->shapeType = CollisionShapeType::BOX;
    ballRb->shapeSize = glm::vec3(0.5f);
    ballRb->restitution = 0.0f;  // no bounce — keep the contact stable
    ball.update(0.0f);
    ballRb->createBody(world);

    // Step only until the contact is established (it is then freshly cached and
    // active), so the Exit test isn't perturbed by settle/sleep churn.
    bool entered = false;
    for (int i = 0; i < 60 && !entered; ++i)
    {
        world.update(1.0f / 60.0f);
        entered = std::any_of(events.begin(), events.end(),
                              [](const CollisionEvent& e) { return e.isEnter; });
    }
    ASSERT_TRUE(entered) << "precondition: the ball must have entered contact";

    ballRb->destroyBody();  // removes the body → OnContactRemoved next step.
    events.clear();
    step(world, 2);

    ASSERT_FALSE(events.empty()) << "removing a contacting body must emit Exit";
    // cppcheck-suppress containerOutOfBounds  ; FP: events.clear() above then repopulated via the bus callback during step(); ASSERT_FALSE already guards emptiness
    const CollisionEvent& exit = events.front();
    EXPECT_FALSE(exit.isEnter);
    const bool pairMatches =
        (exit.entityA == ball.getId() && exit.entityB == floor.getId()) ||
        (exit.entityA == floor.getId() && exit.entityB == ball.getId());
    EXPECT_TRUE(pairMatches);

    world.shutdown();
}

TEST(ContactEvent, NoEventBusDoesNotCrash)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    // Deliberately no setEventBus — contacts must still drain (bounded) and
    // must not crash.
    Entity floor("Floor");
    setupFloor(floor, world);

    Entity ball("Ball");
    ball.transform.position = glm::vec3(0.0f, 2.0f, 0.0f);
    auto* ballRb = ball.addComponent<RigidBody>();
    ballRb->motionType = BodyMotionType::DYNAMIC;
    ballRb->shapeType = CollisionShapeType::BOX;
    ballRb->shapeSize = glm::vec3(0.5f);
    ball.update(0.0f);
    ballRb->createBody(world);

    step(world, 120);  // must not crash with no bus attached.
    SUCCEED();

    world.shutdown();
}

// 3D_E-1546: a ragdoll is one entity with a body per limb.
TEST(ContactEvent, AnObjectOfManyBodiesVisitsASensorOnce_1546)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    EventBus bus;
    world.setEventBus(bus);
    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&events](const CollisionEvent& e) { events.push_back(e); });

    const JPH::Ref<JPH::BoxShape> shape = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyCreationSettings zone(shape, JPH::RVec3::sZero(), JPH::Quat::sIdentity(),
                                   JPH::EMotionType::Static, ObjectLayers::STATIC);
    zone.mIsSensor = true;
    world.setBodyTags(world.createBody(zone), 1, SurfaceMaterial::Default);
    // One above the other, a little apart, so they enter and leave in turn.
    for (const float height : {2.0f, 3.2f})
    {
        world.setBodyTags(world.createDynamicBody(shape, glm::vec3(0.0f, height, 0.0f)), 2,
                          SurfaceMaterial::Default);
    }
    step(world, 120);

    ASSERT_EQ(events.size(), 2u);
    EXPECT_TRUE(events[0].isEnter);
    EXPECT_FALSE(events[1].isEnter);
    EXPECT_EQ(std::max(events[1].entityA, events[1].entityB), 2u);
    world.shutdown();
}

// 3D_E-1546: a shape test per sleeper per frame made a full zone expensive.
TEST(ContactEvent, ASleeperInASensorIsTestedAgainOnlyWhenSomethingChanged_1546)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::Ref<JPH::BoxShape> shape = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyCreationSettings zone(shape, JPH::RVec3::sZero(), JPH::Quat::sIdentity(),
                                   JPH::EMotionType::Static, ObjectLayers::STATIC);
    zone.mIsSensor = true;
    const JPH::BodyID zoneId = world.createBody(zone);
    const JPH::BodyID boxId = world.createDynamicBody(shape, glm::vec3(0.0f));

    // What Jolt tells of a box that enters and then falls asleep.
    ContactEventListener listener;
    {
        const JPH::BodyID ids[] = {zoneId, boxId};
        const JPH::BodyLockMultiRead lock(world.getSystem()->GetBodyLockInterface(), ids, 2);
        JPH::ContactManifold manifold;
        manifold.mBaseOffset = JPH::RVec3::sZero();
        manifold.mWorldSpaceNormal = JPH::Vec3::sAxisY();
        manifold.mRelativeContactPointsOn1.push_back(JPH::Vec3::sZero());
        manifold.mRelativeContactPointsOn2.push_back(JPH::Vec3::sZero());
        JPH::ContactSettings settings;
        listener.OnContactAdded(*lock.GetBody(0), *lock.GetBody(1), manifold, settings);
        listener.OnContactRemoved(JPH::SubShapeIDPair(zoneId, manifold.mSubShapeID1,
                                                      boxId, manifold.mSubShapeID2));
    }

    ContactEventListener::BodyPose box;
    box.shape = shape;
    bool isTouching = true;
    int tests = 0;
    // Returns the shape tests of a drain.
    const auto drain = [&]
    {
        tests = 0;
        return listener.takeDrained(
            [](const glm::vec3&) { return std::optional<ContactEventListener::Ground>(); },
            [](JPH::BodyID) { return true; },
            [&](JPH::BodyID id)
            {
                ContactEventListener::BodyPose still;
                still.shape = shape;
                return id == boxId ? box : still;
            },
            [&](JPH::BodyID, JPH::BodyID) { ++tests; return isTouching; }).size();
    };
    EXPECT_EQ(drain(), 1u) << "the Enter";
    EXPECT_EQ(tests, 1) << "just asleep";
    EXPECT_EQ(drain(), 0u);
    EXPECT_EQ(tests, 0) << "asleep where it was";

    box.position = JPH::RVec3(0.1f, 0.0f, 0.0f);
    drain();
    EXPECT_EQ(tests, 1) << "moved";
    box.rotation = JPH::Quat::sRotation(JPH::Vec3::sAxisY(), 0.5f);
    drain();
    EXPECT_EQ(tests, 1) << "turned";
    const JPH::Ref<JPH::BoxShape> smaller = new JPH::BoxShape(JPH::Vec3(0.2f, 0.2f, 0.2f));
    box.shape = smaller;
    drain();
    EXPECT_EQ(tests, 1) << "another shape";
    box.isAwake = true;
    drain();
    EXPECT_EQ(tests, 1) << "awake";
    box.isAwake = false;
    EXPECT_EQ(drain(), 0u);
    EXPECT_EQ(tests, 0) << "asleep again";

    box.position = JPH::RVec3(5.0f, 0.0f, 0.0f);
    isTouching = false;
    EXPECT_EQ(drain(), 1u) << "the Exit";
    world.shutdown();
}

// 3D_E-1546: nothing moves in a frame without a step, so it asks about no
// overlaps, and what ended one is told with the next step.
TEST(ContactEvent, AFrameWithoutAStepLooksAtNoSensors_1546)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    EventBus bus;
    world.setEventBus(bus);
    int events = 0;
    bus.subscribe<CollisionEvent>([&events](const CollisionEvent&) { ++events; });
    const JPH::Ref<JPH::BoxShape> shape = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyCreationSettings zone(shape, JPH::RVec3::sZero(), JPH::Quat::sIdentity(),
                                   JPH::EMotionType::Static, ObjectLayers::STATIC);
    zone.mIsSensor = true;
    world.createBody(zone);
    const JPH::BodyID box = world.createDynamicBody(shape, glm::vec3(0.0f));
    step(world, 2);
    ASSERT_EQ(events, 1);

    world.destroyBody(box);
    world.update(0.25f / 60.0f);
    EXPECT_EQ(events, 1);
    step(world, 1);
    EXPECT_EQ(events, 2);
    world.shutdown();
}

// --- 3D_E-1791: the stand-in ground gives way to a floor at its height -------

namespace
{

/// The plane that Engine lays under every scene at y = 0, here at @a height.
void setupStandIn(PhysicsWorld& world, float height = 0.0f)
{
    const JPH::Ref<JPH::BoxShape> plane = new JPH::BoxShape(JPH::Vec3(500.0f, 0.5f, 500.0f));
    world.setStandInGround(world.createStaticBody(plane.GetPtr(), glm::vec3(0.0f, height - 0.5f, 0.0f)));
}

/// Drops a box on @a world with its underside at @a height and returns what the
/// bus heard, up to and including its removal.
std::vector<CollisionEvent> dropABox(PhysicsWorld& world, float height = 1.25f)
{
    EventBus bus;
    world.setEventBus(bus);
    std::vector<CollisionEvent> events;
    bus.subscribe<CollisionEvent>([&events](const CollisionEvent& e) { events.push_back(e); });
    const JPH::Ref<JPH::BoxShape> shape = new JPH::BoxShape(JPH::Vec3(0.25f, 0.25f, 0.25f));
    const JPH::BodyID box = world.createDynamicBody(shape.GetPtr(), glm::vec3(0.0f, height + 0.25f, 0.0f));
    step(world, 120);
    world.destroyBody(box);
    step(world, 2);
    return events;
}

}  // namespace

TEST(StandInGround, ABoxOnAFloorAtItsHeightHitsTheFloorOnly)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    setupStandIn(world);
    Entity floor("Floor");
    setupFloor(floor, world);

    const std::vector<CollisionEvent> events = dropABox(world);
    int enters = 0;
    int exits = 0;
    for (const CollisionEvent& e : events)
    {
        enters += e.isEnter ? 1 : 0;
        exits += e.isEnter ? 0 : 1;
        EXPECT_TRUE(e.entityA == floor.getId() || e.entityB == floor.getId()) << "not on the floor";
        EXPECT_TRUE(!e.isEnter || e.matA == SurfaceMaterial::Stone || e.matB == SurfaceMaterial::Stone);
    }
    EXPECT_GE(enters, 1);
    EXPECT_EQ(enters, exits) << "each Enter has its Exit";
    world.shutdown();
}

// The box meets the stand-in a step before a floor just below it, and only the
// first contact has the speed of the fall: without it a breakable box held.
TEST(StandInGround, ABoxHitsAFloorJustBelowItAsHardAsWithoutIt)
{
    const auto drop = [](float top, float height, bool standIn, EntityId& floorId)
    {
        PhysicsWorld world;
        EXPECT_TRUE(world.initialize());
        if (standIn) setupStandIn(world);
        Entity floor("Floor");
        setupFloor(floor, world, top);
        floorId = floor.getId();
        const std::vector<CollisionEvent> events = dropABox(world, height);
        world.shutdown();
        return events;
    };
    const auto hardest = [](const std::vector<CollisionEvent>& events)
    {
        CollisionEvent most;
        for (const CollisionEvent& e : events)
        {
            if (e.isEnter && e.approachSpeed > most.approachSpeed) most = e;
        }
        return most;
    };
    for (const float top : {0.0f, -0.005f, -0.01f, -0.015f, -0.019f})
    {
        for (float height = 0.05f; height < 4.0f; height += 0.083f)
        {
            SCOPED_TRACE("floor at " + std::to_string(top) + ", drop from " + std::to_string(height));
            EntityId floorId = 0;
            const std::vector<CollisionEvent> without = drop(top, height, false, floorId);
            const std::vector<CollisionEvent> with = drop(top, height, true, floorId);
            const CollisionEvent expected = hardest(without);
            const CollisionEvent actual = hardest(with);
            // A step of gravity more or less: the stand-in is up to 1.5 cm nearer.
            EXPECT_NEAR(actual.approachSpeed, expected.approachSpeed, 0.35f);
            EXPECT_NEAR(actual.impulse / expected.impulse,
                        actual.approachSpeed / expected.approachSpeed, 0.01f);
            long enters = 0;
            long hard = 0;
            for (const CollisionEvent& e : with)
            {
                enters += e.isEnter ? 1 : 0;
                hard += e.isEnter && e.approachSpeed > 0.6f * expected.approachSpeed ? 1 : 0;
                EXPECT_TRUE(e.entityA == floorId || e.entityB == floorId) << "not on the floor";
                EXPECT_TRUE(!e.isEnter || e.matA == SurfaceMaterial::Stone
                            || e.matB == SurfaceMaterial::Stone);
            }
            EXPECT_EQ(hard, 1) << "one hit, told once";
            EXPECT_EQ(static_cast<long>(with.size()), 2 * enters) << "each Enter has its Exit";
        }
    }
}

TEST(StandInGround, WithoutAFloorItIsHit)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    setupStandIn(world);
    const std::vector<CollisionEvent> events = dropABox(world);
    ASSERT_FALSE(events.empty());
    EXPECT_TRUE(events.front().isEnter);
    EXPECT_GT(events.front().approachSpeed, 1.0f);
    EXPECT_FALSE(events.back().isEnter);
    world.shutdown();
}

TEST(StandInGround, AFootStandsOnTheFloorAtItsHeight)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    setupStandIn(world, 0.01f);  // so a ray meets it first, and not by chance
    const glm::vec3 above(0.0f, 0.5f, 0.0f);
    const auto bare = findGround(world, above, 1.5f, nullptr);
    ASSERT_TRUE(bare.has_value());
    EXPECT_EQ(bare->body, world.getStandInGround());

    Entity floor("Floor");
    setupFloor(floor, world);
    const auto ground = findGround(world, above, 1.5f, nullptr);
    ASSERT_TRUE(ground.has_value());
    EXPECT_EQ(world.getSurfaceMaterial(ground->body), SurfaceMaterial::Stone);
    EXPECT_NEAR(ground->height, 0.0f, 0.01f);
    world.shutdown();
}
