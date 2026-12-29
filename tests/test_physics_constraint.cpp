// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_constraint.cpp
/// @brief Unit tests for the PhysicsConstraint system.
#include "physics/physics_world.h"
#include "physics/physics_constraint.h"
#include "physics_test_helpers.h"
#include "core/logger.h"

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace Vestige;

// ---------------------------------------------------------------------------
// /test-audit 2026-05-17 Ts19-D4: world+floor scaffolding extracted to
// PhysicsWorldFixture; this fixture adds the two dynamic boxes the
// constraint tests need.
// ---------------------------------------------------------------------------

class PhysicsConstraintTest : public ::Vestige::Testing::PhysicsWorldFixture
{
protected:
    void SetUp() override
    {
        PhysicsWorldFixture::SetUp();
        JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
        bodyA = world.createDynamicBody(box, glm::vec3(0, 2, 0), glm::quat(1, 0, 0, 0), 1.0f);
        bodyB = world.createDynamicBody(box, glm::vec3(2, 2, 0), glm::quat(1, 0, 0, 0), 1.0f);
    }

    void step(int frames = 1)
    {
        for (int i = 0; i < frames; ++i)
        {
            world.update(1.0f / 60.0f);
        }
    }

    JPH::BodyID bodyA;
    JPH::BodyID bodyB;
};

// ---------------------------------------------------------------------------
// Hinge constraint
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, HingeCreationAndLimits)
{
    glm::vec3 pivot(1.0f, 2.0f, 0.0f);
    glm::vec3 axis(0, 1, 0);
    glm::vec3 normal(1, 0, 0);

    ConstraintHandle handle = world.addHingeConstraint(
        bodyA, bodyB, pivot, axis, normal, -90.0f, 90.0f);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_EQ(pc->getType(), ConstraintType::HINGE);
    EXPECT_TRUE(pc->isEnabled());
    EXPECT_EQ(pc->getBodyA(), bodyA);
    EXPECT_EQ(pc->getBodyB(), bodyB);

    // Hinge accessor should work
    EXPECT_NE(pc->asHinge(), nullptr);
    // Wrong type accessors should return nullptr
    EXPECT_EQ(pc->asFixed(), nullptr);
    EXPECT_EQ(pc->asDistance(), nullptr);
}

TEST_F(PhysicsConstraintTest, HingeMotorVelocity)
{
    glm::vec3 pivot(1.0f, 2.0f, 0.0f);
    glm::vec3 axis(0, 1, 0);
    glm::vec3 normal(1, 0, 0);

    ConstraintHandle handle = world.addHingeConstraint(
        bodyA, bodyB, pivot, axis, normal, -180.0f, 180.0f);

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);

    JPH::HingeConstraint* hinge = pc->asHinge();
    ASSERT_NE(hinge, nullptr);

    // Set velocity motor
    hinge->SetMotorState(JPH::EMotorState::Velocity);
    hinge->SetTargetAngularVelocity(1.0f);  // 1 rad/s

    // Simulate — should rotate
    step(60);

    // Verify the motor is still active
    EXPECT_EQ(hinge->GetMotorState(), JPH::EMotorState::Velocity);

    // One second at 1 rad/s turns B about one radian about the hinge axis
    // (world Y) relative to A, and about no other axis.
    const glm::quat relative = glm::inverse(world.getBodyRotation(bodyA))
                             * world.getBodyRotation(bodyB);
    const float angleAboutY = 2.0f * std::atan2(relative.y, relative.w);
    EXPECT_NEAR(angleAboutY, 1.0f, 0.15f);
    EXPECT_NEAR(relative.x, 0.0f, 0.02f);
    EXPECT_NEAR(relative.z, 0.0f, 0.02f);
}

// ---------------------------------------------------------------------------
// Fixed constraint
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, FixedConstraintWeld)
{
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_EQ(pc->getType(), ConstraintType::FIXED);
    EXPECT_NE(pc->asFixed(), nullptr);

    // Record initial distance between bodies
    glm::vec3 posA0 = world.getBodyPosition(bodyA);
    glm::vec3 posB0 = world.getBodyPosition(bodyB);
    float dist0 = glm::length(posA0 - posB0);

    // Kick B alone upward. Free, it would rise while A falls; welded, the
    // pair moves as one body and A is carried along.
    world.applyImpulse(bodyB, glm::vec3(0.0f, 8.0f, 0.0f));
    step(30);

    glm::vec3 posA1 = world.getBodyPosition(bodyA);
    glm::vec3 posB1 = world.getBodyPosition(bodyB);
    float dist1 = glm::length(posA1 - posB1);

    EXPECT_NEAR(dist0, dist1, 0.05f);
    // A alone would have fallen 1.2 m in half a second; the weld holds it up.
    EXPECT_GT(posA1.y, posA0.y - 0.6f);
}

// ---------------------------------------------------------------------------
// Distance constraint
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, DistanceConstraintRigid)
{
    glm::vec3 ptA(0, 2, 0);
    glm::vec3 ptB(2, 2, 0);

    ConstraintHandle handle = world.addDistanceConstraint(
        bodyA, bodyB, ptA, ptB);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_EQ(pc->getType(), ConstraintType::DISTANCE);
    EXPECT_NE(pc->asDistance(), nullptr);

    // Record initial distance
    float initialDist = glm::length(ptA - ptB);

    // Pull B away from A: free, it would travel 3 m in half a second.
    world.applyImpulse(bodyB, glm::vec3(6.0f, 0.0f, 0.0f));
    step(30);

    glm::vec3 posA = world.getBodyPosition(bodyA);
    glm::vec3 posB = world.getBodyPosition(bodyB);
    float finalDist = glm::length(posA - posB);

    // The rigid constraint drags A along at the same distance.
    EXPECT_NEAR(initialDist, finalDist, 0.05f);
    EXPECT_GT(posA.x, 0.5f) << "A was not pulled along";
}

TEST_F(PhysicsConstraintTest, DistanceConstraintSpring)
{
    glm::vec3 ptA(0, 2, 0);
    glm::vec3 ptB(2, 2, 0);

    ConstraintHandle handle = world.addDistanceConstraint(
        bodyA, bodyB, ptA, ptB, -1.0f, -1.0f, 2.0f, 0.5f);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);

    // Spring should allow some stretching. Just verify it was created.
    EXPECT_NE(pc->asDistance(), nullptr);
}

// ---------------------------------------------------------------------------
// Point constraint
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, PointConstraintSwing)
{
    glm::vec3 pivot(1.0f, 2.0f, 0.0f);

    ConstraintHandle handle = world.addPointConstraint(bodyA, bodyB, pivot);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_EQ(pc->getType(), ConstraintType::POINT);
    EXPECT_NE(pc->asPoint(), nullptr);

    // Kick B sideways so the pair swings about the pivot.
    world.applyImpulse(bodyB, glm::vec3(0.0f, 0.0f, 4.0f));
    step(60);

    // The pivot is 1 m along +X from A's centre and 1 m along -X from B's,
    // in each body's own frame; those two points must still meet.
    const glm::vec3 pivotOnA = world.getBodyPosition(bodyA)
                             + world.getBodyRotation(bodyA) * glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 pivotOnB = world.getBodyPosition(bodyB)
                             + world.getBodyRotation(bodyB) * glm::vec3(-1.0f, 0.0f, 0.0f);
    EXPECT_LT(glm::length(pivotOnA - pivotOnB), 0.05f);
    EXPECT_GT(world.getBodyPosition(bodyB).z, 0.1f) << "fixture: B did not swing";
}

// ---------------------------------------------------------------------------
// Slider constraint
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, SliderConstraintLimits)
{
    glm::vec3 slideAxis(1, 0, 0);

    ConstraintHandle handle = world.addSliderConstraint(
        bodyA, bodyB, slideAxis, -1.0f, 1.0f);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_EQ(pc->getType(), ConstraintType::SLIDER);
    EXPECT_NE(pc->asSlider(), nullptr);

    // Shove B along the slide axis: an impulse of 4 on 1 kg is 4 m/s, so free
    // it would travel 4 m in the one second stepped here. The slider keeps B
    // on A's slide axis and its travel within the +-1 m limits (B also
    // bounces back off the +1 stop as A is dragged along, so record the
    // extremes rather than the end). The offset is read in A's frame, where
    // the slide axis stays X however A turns.
    world.applyImpulse(bodyB, glm::vec3(4.0f, 0.0f, 0.0f));
    float furthest = 0.0f;
    float nearest = 1e9f;
    float worstDrift = 0.0f;
    for (int f = 0; f < 60; ++f)
    {
        step(1);
        const glm::vec3 offset = glm::inverse(world.getBodyRotation(bodyA))
            * (world.getBodyPosition(bodyB) - world.getBodyPosition(bodyA));
        furthest = std::max(furthest, offset.x);
        nearest = std::min(nearest, offset.x);
        worstDrift = std::max({worstDrift, std::abs(offset.y), std::abs(offset.z)});
    }
    EXPECT_GT(furthest, 2.5f) << "B did not slide";
    EXPECT_LT(furthest, 3.2f) << "B slid past the +1 m limit (0.2 m of solver give allowed)";
    EXPECT_GT(nearest, 0.9f) << "B slid past the -1 m limit";
    EXPECT_LT(worstDrift, 0.05f) << "B left the slide axis";
}

// ---------------------------------------------------------------------------
// World attachment (body-to-world)
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, WorldAttachment)
{
    // Attach bodyB to the world with a point constraint
    glm::vec3 pivot(2.0f, 2.0f, 0.0f);

    ConstraintHandle handle = world.addPointConstraint(
        JPH::BodyID(), bodyB, pivot);

    ASSERT_TRUE(handle.isValid());

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);

    // BodyA should be invalid (world anchor)
    EXPECT_TRUE(pc->getBodyA().IsInvalid());
    EXPECT_EQ(pc->getBodyB(), bodyB);

    // Simulate — bodyB should stay near the pivot (held by constraint)
    step(120);

    glm::vec3 posB = world.getBodyPosition(bodyB);

    // The pivot is B's centre, so the constraint holds B there. Unheld, it
    // would rest on the floor at 0.5.
    EXPECT_NEAR(posB.y, 2.0f, 0.05f);
}

// ---------------------------------------------------------------------------
// Breaking constraints
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, BreakableConstraint)
{
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);

    // Set a very low break force so gravity alone breaks it
    pc->setBreakForce(0.01f);

    // Simulate — should break quickly due to gravity pulling both bodies
    for (int i = 0; i < 60; ++i)
    {
        world.update(1.0f / 60.0f);
        world.checkBreakableConstraints(1.0f / 60.0f);
    }

    // Constraint should be disabled now
    pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_FALSE(pc->isEnabled());
}

// Any break force at all makes a joint breakable, not broken: a strong one holds
// where the weak one above gives way.
TEST_F(PhysicsConstraintTest, StrongBreakableConstraintHolds)
{
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);
    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    pc->setBreakForce(1.0e6f);

    for (int i = 0; i < 60; ++i)
    {
        world.update(1.0f / 60.0f);
        world.checkBreakableConstraints(1.0f / 60.0f);
    }

    pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_TRUE(pc->isEnabled());
    EXPECT_NEAR(glm::distance(world.getBodyPosition(bodyA), world.getBodyPosition(bodyB)),
                2.0f, 0.05f);
}

TEST_F(PhysicsConstraintTest, UnbreakableConstraintStaysEnabled)
{
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_FLOAT_EQ(pc->getBreakForce(), 0.0f);  // Default = unbreakable

    // Simulate
    for (int i = 0; i < 60; ++i)
    {
        world.update(1.0f / 60.0f);
        world.checkBreakableConstraints(1.0f / 60.0f);
    }

    EXPECT_TRUE(pc->isEnabled());
}

// ---------------------------------------------------------------------------
// Constraint removal
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, RemoveConstraint)
{
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);
    ASSERT_TRUE(handle.isValid());
    EXPECT_NE(world.getConstraint(handle), nullptr);

    world.removeConstraint(handle);

    // Handle should now be stale
    EXPECT_EQ(world.getConstraint(handle), nullptr);
}

TEST_F(PhysicsConstraintTest, DestroyBodyRemovesConstraints)
{
    ConstraintHandle h1 = world.addFixedConstraint(bodyA, bodyB);
    ConstraintHandle h2 = world.addPointConstraint(bodyA, bodyB, glm::vec3(1, 2, 0));

    ASSERT_NE(world.getConstraint(h1), nullptr);
    ASSERT_NE(world.getConstraint(h2), nullptr);

    // Destroying bodyA should remove both constraints
    world.destroyBody(bodyA);

    EXPECT_EQ(world.getConstraint(h1), nullptr);
    EXPECT_EQ(world.getConstraint(h2), nullptr);
}

// ---------------------------------------------------------------------------
// Handle validation
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, HandleValidation)
{
    // Default handle is invalid
    ConstraintHandle invalid;
    EXPECT_FALSE(invalid.isValid());
    EXPECT_EQ(world.getConstraint(invalid), nullptr);

    // Valid handle works
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);
    EXPECT_TRUE(handle.isValid());
    EXPECT_NE(world.getConstraint(handle), nullptr);

    // Stale handle (after removal) returns nullptr
    world.removeConstraint(handle);
    EXPECT_EQ(world.getConstraint(handle), nullptr);
}

// A handle whose generation does not match its slot is stale: every lookup
// refuses it, and removing through it leaves the constraint in place.
TEST_F(PhysicsConstraintTest, WrongGenerationHandleIsRefused)
{
    const ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);
    ASSERT_TRUE(handle.isValid());

    ConstraintHandle wrong = handle;
    wrong.generation = handle.generation + 1;
    EXPECT_EQ(world.getConstraint(wrong), nullptr);
    const PhysicsWorld& constWorld = world;
    EXPECT_EQ(constWorld.getConstraint(wrong), nullptr);

    world.removeConstraint(wrong);
    EXPECT_NE(world.getConstraint(handle), nullptr);
    EXPECT_EQ(world.getConstraintHandles().size(), 1u);
}

TEST_F(PhysicsConstraintTest, EnableDisableConstraint)
{
    ConstraintHandle handle = world.addFixedConstraint(bodyA, bodyB);

    PhysicsConstraint* pc = world.getConstraint(handle);
    ASSERT_NE(pc, nullptr);
    EXPECT_TRUE(pc->isEnabled());

    pc->setEnabled(false);
    EXPECT_FALSE(pc->isEnabled());

    pc->setEnabled(true);
    EXPECT_TRUE(pc->isEnabled());
}

// ---------------------------------------------------------------------------
// Raycast
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, RayCastHitsBody)
{
    // Let bodies settle on the floor first
    step(120);

    // Cast ray downward from above bodyA
    glm::vec3 posA = world.getBodyPosition(bodyA);
    glm::vec3 origin = posA + glm::vec3(0, 5, 0);
    glm::vec3 direction(0, -10, 0);

    JPH::BodyID hitBody;
    float fraction = 0.0f;
    bool hit = world.rayCast(origin, direction, hitBody, fraction);

    // Should hit something (either bodyA or the floor)
    EXPECT_TRUE(hit);
    EXPECT_GT(fraction, 0.0f);
    EXPECT_LT(fraction, 1.0f);
}

TEST_F(PhysicsConstraintTest, RayCastMissesInEmptyDirection)
{
    // Cast ray into empty space (high up, pointing further up)
    glm::vec3 origin(0, 100, 0);
    glm::vec3 direction(0, 10, 0);

    JPH::BodyID hitBody;
    float fraction = 0.0f;
    bool hit = world.rayCast(origin, direction, hitBody, fraction);

    EXPECT_FALSE(hit);
}

// ---------------------------------------------------------------------------
// Impulse at point
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, ImpulseAtPointCreatesTorque)
{
    glm::vec3 posBefore = world.getBodyPosition(bodyB);

    // Apply impulse off-center to create spin
    glm::vec3 impulsePoint = posBefore + glm::vec3(0.5f, 0, 0);
    world.applyImpulseAtPoint(bodyB, glm::vec3(0, 0, 5), impulsePoint);

    // Angular impulse r x J = (0.5,0,0) x (0,0,5) = (0,-2.5,0). The unit box
    // of mass 1 has inertia 1/6 about each axis, so it spins at -15 rad/s
    // about Y and not at all about X or Z.
    const JPH::Vec3 spin = world.getBodyInterface().GetAngularVelocity(bodyB);
    EXPECT_NEAR(spin.GetY(), -15.0f, 0.1f);
    EXPECT_NEAR(spin.GetX(), 0.0f, 1e-3f);
    EXPECT_NEAR(spin.GetZ(), 0.0f, 1e-3f);

    step(30);

    glm::vec3 posAfter = world.getBodyPosition(bodyB);

    // Body should have moved measurably in Z, not just floating-point
    // noise away from the start position.
    EXPECT_GT(std::abs(posAfter.z - posBefore.z), 0.01f);
}

// ---------------------------------------------------------------------------
// Multiple constraints on same body
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, MultipleConstraintsOnSameBody)
{
    // Create a third body
    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyID bodyC = world.createDynamicBody(box, glm::vec3(4, 2, 0));

    ConstraintHandle h1 = world.addFixedConstraint(bodyA, bodyB);
    ConstraintHandle h2 = world.addFixedConstraint(bodyB, bodyC);

    ASSERT_NE(world.getConstraint(h1), nullptr);
    ASSERT_NE(world.getConstraint(h2), nullptr);

    // Destroying bodyB should remove both constraints
    world.destroyBody(bodyB);

    EXPECT_EQ(world.getConstraint(h1), nullptr);
    EXPECT_EQ(world.getConstraint(h2), nullptr);
}

// ---------------------------------------------------------------------------
// Constraint handles list
// ---------------------------------------------------------------------------

TEST_F(PhysicsConstraintTest, GetConstraintHandles)
{
    EXPECT_TRUE(world.getConstraintHandles().empty());

    ConstraintHandle h1 = world.addFixedConstraint(bodyA, bodyB);
    ConstraintHandle h2 = world.addPointConstraint(bodyA, bodyB, glm::vec3(1, 2, 0));

    auto handles = world.getConstraintHandles();
    EXPECT_EQ(handles.size(), 2u);

    world.removeConstraint(h1);
    handles = world.getConstraintHandles();
    EXPECT_EQ(handles.size(), 1u);

    world.removeConstraint(h2);
    handles = world.getConstraintHandles();
    EXPECT_TRUE(handles.empty());
}

// ---------------------------------------------------------------------------
// Phase 10.9 Ph6: Deterministic iteration order
// ---------------------------------------------------------------------------
// Hash-dependent iteration order over m_constraints would let
// break-order tests and Phase 11A replay diverge between runs (or
// across stdlib versions). std::map orders by index, which matches
// insertion order because indices grow monotonically. Pin that the
// reported handles are sorted by index across two independent worlds
// built from the same script.
TEST(PhysicsConstraintIterationOrder, Ph6_DeterministicAcrossWorlds)
{
    auto buildAndCollect = []() {
        PhysicsWorld w;
        EXPECT_TRUE(w.initialize());
        JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
        JPH::BodyID a = w.createDynamicBody(box, glm::vec3(0, 2, 0));
        JPH::BodyID b = w.createDynamicBody(box, glm::vec3(2, 2, 0));
        JPH::BodyID c = w.createDynamicBody(box, glm::vec3(4, 2, 0));
        // Insert in a fixed sequence — the resulting handle list must
        // come back in the same order every time.
        w.addFixedConstraint(a, b);
        w.addPointConstraint(b, c, glm::vec3(3, 2, 0));
        w.addFixedConstraint(a, c);
        std::vector<uint32_t> indices;
        for (const auto& h : w.getConstraintHandles())
        {
            indices.push_back(h.index);
        }
        w.shutdown();
        return indices;
    };

    const auto run1 = buildAndCollect();
    const auto run2 = buildAndCollect();
    ASSERT_EQ(run1.size(), 3u);
    EXPECT_EQ(run1, run2);
    // Indices must be sorted ascending — that is the determinism contract.
    for (size_t i = 1; i < run1.size(); ++i)
    {
        EXPECT_LT(run1[i - 1], run1[i])
            << "Ph6: constraint iteration must be ordered by index, "
               "not hash bucket";
    }
}

// ---------------------------------------------------------------------------
// Phase 10.9 Ph7: Hughes-Möller slider basis
// ---------------------------------------------------------------------------
// The previous code path picked an `up` reference via a world-Y
// dot-product comparison and fell back to world-X above a 0.99
// threshold. Two scenes with identical geometry rotated through that
// threshold produced different normals — so the slider solved
// differently for the rotated copy. Hughes-Möller orthonormalize
// removes the world-axis dependency: the basis is a function of the
// slide-axis components only.

TEST(SliderNormalAxis, Ph7_OrthogonalAndUnitForArbitraryAxes)
{
    const glm::vec3 axes[] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {1.0f, 1.0f, 0.0f},
        {1.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 1.0f},
        {1.0f, 1.0f, 1.0f},
        {0.7f, 0.2f, -0.5f},
        {-0.3f, -0.6f, 0.9f},
    };
    for (const glm::vec3& a : axes)
    {
        const glm::vec3 n = PhysicsWorld::computeSliderNormalAxis(a);
        const glm::vec3 ahat = glm::normalize(a);
        EXPECT_NEAR(glm::length(n), 1.0f, 1e-5f) << "axis " << a.x << "," << a.y << "," << a.z;
        EXPECT_NEAR(glm::dot(n, ahat), 0.0f, 1e-5f) << "axis " << a.x << "," << a.y << "," << a.z;
    }
}

// The original world-Y comparison flipped the basis when an axis
// crossed the 0.99 threshold against world-Y. Hughes-Möller's branch
// boundary is `min(|x|,|y|,|z|)` — a property of the axis vector
// itself — so a small axis perturbation near world-Y does not flip
// the basis through the world-X fallback the way the old code did.
TEST(SliderNormalAxis, Ph7_StableNearWorldYFallbackThreshold)
{
    // Axis just below the old 0.99 threshold against Y (y = 0.985).
    const glm::vec3 a1(std::sqrt(1.0f - 0.985f * 0.985f), 0.985f, 0.0f);
    // Axis just above the old threshold against Y (y = 0.995).
    const glm::vec3 a2(std::sqrt(1.0f - 0.995f * 0.995f), 0.995f, 0.0f);
    const glm::vec3 n1 = PhysicsWorld::computeSliderNormalAxis(a1);
    const glm::vec3 n2 = PhysicsWorld::computeSliderNormalAxis(a2);
    // Both axes have z (zero) as the smallest-magnitude component, so
    // Hughes-Möller takes the same branch and the normals are close.
    // The old world-Y comparison crossed with Y for a1 and with X for a2,
    // giving opposite normals.
    EXPECT_GT(glm::dot(n1, n2), 0.99f)
        << "Ph7: small axis perturbation near world-Y must not flip "
           "the slider basis through a world-axis-fallback boundary";
}

// The basis must be reproducible: identical axis input always yields
// the same normal output, never depending on global state or RNG.
TEST(SliderNormalAxis, Ph7_DeterministicSameInputSameOutput)
{
    const glm::vec3 a(0.3f, 0.7f, -0.6f);
    const glm::vec3 n1 = PhysicsWorld::computeSliderNormalAxis(a);
    const glm::vec3 n2 = PhysicsWorld::computeSliderNormalAxis(a);
    EXPECT_EQ(n1, n2);
}

// Ph6 follow-on: removing then adding does not collapse generations
// onto a stale index. Today indices grow monotonically (no reuse), so
// a fresh handle gets a *new* index — confirm the contract.
TEST(PhysicsConstraintIterationOrder, Ph6_NoIndexReuseAfterRemove)
{
    PhysicsWorld w;
    ASSERT_TRUE(w.initialize());
    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    JPH::BodyID a = w.createDynamicBody(box, glm::vec3(0, 2, 0));
    JPH::BodyID b = w.createDynamicBody(box, glm::vec3(2, 2, 0));

    ConstraintHandle h1 = w.addFixedConstraint(a, b);
    w.removeConstraint(h1);
    ConstraintHandle h2 = w.addFixedConstraint(a, b);

    EXPECT_NE(h1.index, h2.index)
        << "Ph6: indices should grow monotonically — recycling them "
           "without bumping a per-slot generation would let a stale "
           "handle silently resolve to the new constraint";
    // Per-slot generation: every fresh slot starts at 1 (no global
    // counter incrementing across allocations).
    EXPECT_EQ(h2.generation, 1u);

    w.shutdown();
}

// C-491 (spec.md: a refused constraint logs a warning): a constraint with no
// valid second body, or whose body could not be locked, came back empty with
// nothing in the log, so a joint that never appeared left no trace.
TEST_F(PhysicsConstraintTest, RefusedConstraintLogsAWarning)
{
    auto warnings = []()
    {
        size_t n = 0;
        for (const LogEntry& entry : Logger::getEntries())
        {
            if (entry.level == LogLevel::Warning
                && entry.message.find("constraint") != std::string::npos)
            {
                ++n;
            }
        }
        return n;
    };

    Logger::clearEntries();
    const ConstraintHandle noBody = world.addPointConstraint(
        JPH::BodyID(), JPH::BodyID(), glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_FALSE(noBody.isValid());
    EXPECT_EQ(warnings(), 1u) << "no valid second body";

    JPH::BoxShape* box = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
    const JPH::BodyID gone = world.createDynamicBody(box, glm::vec3(0.0f, 2.0f, 0.0f),
                                                     glm::quat(1, 0, 0, 0), 1.0f);
    world.destroyBody(gone);
    Logger::clearEntries();
    const ConstraintHandle stale = world.addPointConstraint(
        JPH::BodyID(), gone, glm::vec3(0.0f, 2.0f, 0.0f));
    EXPECT_FALSE(stale.isValid());
    EXPECT_EQ(warnings(), 1u) << "the body could not be locked";

    Logger::clearEntries();
    const ConstraintHandle staleA = world.addPointConstraint(
        gone, floorId, glm::vec3(0.0f, 2.0f, 0.0f));
    EXPECT_FALSE(staleA.isValid());
    EXPECT_EQ(warnings(), 1u) << "the pair could not be locked";
}
