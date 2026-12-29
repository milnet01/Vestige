// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ik_solver.cpp
/// @brief Unit tests for inverse kinematics solvers.
#include "animation/ik_solver.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Two-Bone IK Tests
// ---------------------------------------------------------------------------

/// @brief Helper: create a straight vertical chain (start=origin, mid=up, end=further up).
static TwoBoneIKRequest makeVerticalChain(const glm::vec3& target)
{
    TwoBoneIKRequest req;
    req.startPos = glm::vec3(0.0f, 0.0f, 0.0f);
    req.midPos   = glm::vec3(0.0f, 1.0f, 0.0f);
    req.endPos   = glm::vec3(0.0f, 2.0f, 0.0f);
    req.startGlobalRot = glm::quat(1, 0, 0, 0);
    req.midGlobalRot   = glm::quat(1, 0, 0, 0);
    req.startLocalRot  = glm::quat(1, 0, 0, 0);
    req.midLocalRot    = glm::quat(1, 0, 0, 0);
    req.target = target;
    req.poleVector = glm::vec3(0.0f, 0.0f, 1.0f);
    req.weight = 1.0f;
    return req;
}

/// @brief Where the solved chain ends, by forward kinematics.
static glm::vec3 solvedEnd(const TwoBoneIKRequest& req, const TwoBoneIKResult& result)
{
    const glm::quat parentGlobal = req.startGlobalRot * glm::inverse(req.startLocalRot);
    const glm::quat startGlobal = parentGlobal * result.startLocalRot;
    const glm::vec3 upperBone = glm::inverse(req.startGlobalRot) * (req.midPos - req.startPos);
    const glm::vec3 lowerBone = glm::inverse(req.midGlobalRot) * (req.endPos - req.midPos);
    return req.startPos + startGlobal * (upperBone + result.midLocalRot * lowerBone);
}

TEST(TwoBoneIKTest, ReachableTarget)
{
    auto req = makeVerticalChain(glm::vec3(1.0f, 1.0f, 0.0f));
    TwoBoneIKResult result = solveTwoBoneIK(req);

    // Reaching (1,1,0) with two unit bones requires BOTH joints to rotate:
    // start-mid = mid-end = 1, distance to target = √2, so mid angle is 90°
    // and start angle is 45°. A single-joint regression (one joint locked at
    // identity) would still satisfy `||` — `&&` makes that hidden failure visible.
    glm::quat identity(1, 0, 0, 0);
    bool startChanged = glm::dot(result.startLocalRot, identity) < 0.999f;
    bool midChanged = glm::dot(result.midLocalRot, identity) < 0.999f;
    EXPECT_TRUE(startChanged && midChanged);

    // The chain starts at the origin, unrotated, with bones of length 1 up +Y.
    const glm::vec3 bone(0.0f, 1.0f, 0.0f);
    const glm::vec3 end = result.startLocalRot * (bone + result.midLocalRot * bone);
    EXPECT_LT(glm::distance(end, req.target), 1e-3f);
}

TEST(TwoBoneIKTest, TargetAtEndEffector)
{
    // Target is already at the end effector — minimal correction
    auto req = makeVerticalChain(glm::vec3(0.0f, 2.0f, 0.0f));
    TwoBoneIKResult result = solveTwoBoneIK(req);

    EXPECT_TRUE(result.reached);
    // Rotations should be near identity (already there)
    EXPECT_NEAR(result.startLocalRot.w, 1.0f, 0.05f);
    EXPECT_NEAR(result.midLocalRot.w, 1.0f, 0.05f);
}

TEST(TwoBoneIKTest, UnreachableTarget)
{
    // Target far away (chain length = 2, target at distance 10)
    auto req = makeVerticalChain(glm::vec3(10.0f, 0.0f, 0.0f));
    TwoBoneIKResult result = solveTwoBoneIK(req);

    EXPECT_FALSE(result.reached);
    // It stretches towards the target as far as it can: two metres.
    EXPECT_LT(glm::distance(solvedEnd(req, result), glm::vec3(2.0f, 0.0f, 0.0f)), 0.02f);
}

TEST(TwoBoneIKTest, TargetAtStartPosition)
{
    auto req = makeVerticalChain(glm::vec3(0.0f, 0.0f, 0.0f));
    TwoBoneIKResult result = solveTwoBoneIK(req);

    // Should not crash, should produce valid quaternions
    float len = glm::length(glm::vec4(result.startLocalRot.x, result.startLocalRot.y,
                                       result.startLocalRot.z, result.startLocalRot.w));
    EXPECT_NEAR(len, 1.0f, 0.01f);
}

TEST(TwoBoneIKTest, WeightZeroReturnsOriginal)
{
    auto req = makeVerticalChain(glm::vec3(1.0f, 1.0f, 0.0f));
    req.weight = 0.0f;
    TwoBoneIKResult result = solveTwoBoneIK(req);

    EXPECT_NEAR(result.startLocalRot.w, 1.0f, 0.001f);
    EXPECT_NEAR(result.midLocalRot.w, 1.0f, 0.001f);
}

TEST(TwoBoneIKTest, WeightHalfProducesIntermediate)
{
    auto req = makeVerticalChain(glm::vec3(1.0f, 1.0f, 0.0f));
    req.weight = 0.5f;

    auto fullResult = solveTwoBoneIK(makeVerticalChain(glm::vec3(1.0f, 1.0f, 0.0f)));
    auto halfResult = solveTwoBoneIK(req);

    // Half weight is halfway from identity to full, at both joints.
    const glm::quat identity(1, 0, 0, 0);
    ASSERT_LT(std::abs(glm::dot(fullResult.startLocalRot, identity)), 0.99f);
    ASSERT_LT(std::abs(glm::dot(fullResult.midLocalRot, identity)), 0.99f);
    const glm::quat halfStart = glm::slerp(identity, fullResult.startLocalRot, 0.5f);
    const glm::quat halfMid = glm::slerp(identity, fullResult.midLocalRot, 0.5f);
    EXPECT_NEAR(std::abs(glm::dot(halfResult.startLocalRot, halfStart)), 1.0f, 1e-5f);
    EXPECT_NEAR(std::abs(glm::dot(halfResult.midLocalRot, halfMid)), 1.0f, 1e-5f);
}

TEST(TwoBoneIKTest, DifferentBoneLengths)
{
    TwoBoneIKRequest req;
    req.startPos = glm::vec3(0.0f);
    req.midPos   = glm::vec3(0.0f, 0.5f, 0.0f);  // Short upper bone
    req.endPos   = glm::vec3(0.0f, 2.0f, 0.0f);   // Long lower bone
    req.startGlobalRot = glm::quat(1, 0, 0, 0);
    req.midGlobalRot   = glm::quat(1, 0, 0, 0);
    req.startLocalRot  = glm::quat(1, 0, 0, 0);
    req.midLocalRot    = glm::quat(1, 0, 0, 0);
    req.target = glm::vec3(1.0f, 1.0f, 0.0f);
    req.poleVector = glm::vec3(0.0f, 0.0f, 1.0f);
    req.weight = 1.0f;

    TwoBoneIKResult result = solveTwoBoneIK(req);

    EXPECT_LT(glm::distance(solvedEnd(req, result), req.target), 1e-3f);
}

TEST(TwoBoneIKTest, ResultQuaternionsNormalized)
{
    auto req = makeVerticalChain(glm::vec3(0.5f, 1.5f, 0.3f));
    TwoBoneIKResult result = solveTwoBoneIK(req);

    float startLen = glm::length(glm::vec4(result.startLocalRot.x, result.startLocalRot.y,
                                            result.startLocalRot.z, result.startLocalRot.w));
    float midLen = glm::length(glm::vec4(result.midLocalRot.x, result.midLocalRot.y,
                                          result.midLocalRot.z, result.midLocalRot.w));
    EXPECT_NEAR(startLen, 1.0f, 0.01f);
    EXPECT_NEAR(midLen, 1.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// AUDIT A4 — pole-vector alignment uses post-solve mid offset.
// After IK, the mid joint must sit on the same side of the start→target
// axis as the pole vector. This test pins the user-visible behaviour and
// would fail if the pole-alignment logic reverted to using a stale mid
// offset that pre-dates the start-joint correction.
// ---------------------------------------------------------------------------
TEST(TwoBoneIKTest, PoleVectorPlacesMidOnPoleSidePostSolve_A4)
{
    TwoBoneIKRequest req;
    req.startPos = glm::vec3(0.0f, 0.0f, 0.0f);
    req.midPos   = glm::vec3(0.0f, 1.0f, 0.0f);  // Vertical chain, identity rest pose.
    req.endPos   = glm::vec3(0.0f, 2.0f, 0.0f);
    req.startGlobalRot = glm::quat(1, 0, 0, 0);
    req.midGlobalRot   = glm::quat(1, 0, 0, 0);
    req.startLocalRot  = glm::quat(1, 0, 0, 0);
    req.midLocalRot    = glm::quat(1, 0, 0, 0);
    req.target = glm::vec3(0.0f, 1.5f, 0.0f);  // Reachable, requires bend.
    req.poleVector = glm::vec3(1.0f, 0.0f, 0.0f);  // Mid should bend toward +X.
    req.weight = 1.0f;

    TwoBoneIKResult result = solveTwoBoneIK(req);

    // Forward kinematics on the post-solve start to recover the mid offset.
    // The upper bone vector in start's local frame is (midPos - startPos)
    // expressed via inverse(startGlobalRot); start-parent global is identity
    // because startGlobalRot was identity and startLocalRot was identity.
    glm::quat newStartGlobal = req.startGlobalRot
                             * glm::inverse(req.startLocalRot)
                             * result.startLocalRot;
    glm::vec3 boneVecLocal = glm::inverse(req.startGlobalRot)
                           * (req.midPos - req.startPos);
    glm::vec3 postSolveMid = req.startPos + newStartGlobal * boneVecLocal;

    // at = unit start→target. Decompose post-solve mid offset into
    // along-at + perpendicular components; the perpendicular component must
    // align with poleVector (positive dot product, well above noise).
    glm::vec3 at = glm::normalize(req.target - req.startPos);
    glm::vec3 midOffset = postSolveMid - req.startPos;
    glm::vec3 perp = midOffset - at * glm::dot(midOffset, at);
    EXPECT_GT(glm::length(perp), 0.05f) << "mid must bend off the start→target axis";
    EXPECT_GT(glm::dot(perp, req.poleVector), 0.05f)
        << "mid must sit on the +X (pole-vector) side of the start→target axis";
}

TEST(TwoBoneIKTest, PoleVectorFlipsToOppositeSide_A4)
{
    // Same chain, opposite pole vector — mid must land on -X side.
    TwoBoneIKRequest req;
    req.startPos = glm::vec3(0.0f);
    req.midPos   = glm::vec3(0.0f, 1.0f, 0.0f);
    req.endPos   = glm::vec3(0.0f, 2.0f, 0.0f);
    req.startGlobalRot = glm::quat(1, 0, 0, 0);
    req.midGlobalRot   = glm::quat(1, 0, 0, 0);
    req.startLocalRot  = glm::quat(1, 0, 0, 0);
    req.midLocalRot    = glm::quat(1, 0, 0, 0);
    req.target = glm::vec3(0.0f, 1.5f, 0.0f);
    req.poleVector = glm::vec3(-1.0f, 0.0f, 0.0f);
    req.weight = 1.0f;

    TwoBoneIKResult result = solveTwoBoneIK(req);

    glm::quat newStartGlobal = req.startGlobalRot
                             * glm::inverse(req.startLocalRot)
                             * result.startLocalRot;
    glm::vec3 boneVecLocal = glm::inverse(req.startGlobalRot)
                           * (req.midPos - req.startPos);
    glm::vec3 postSolveMid = req.startPos + newStartGlobal * boneVecLocal;

    glm::vec3 at = glm::normalize(req.target - req.startPos);
    glm::vec3 midOffset = postSolveMid - req.startPos;
    glm::vec3 perp = midOffset - at * glm::dot(midOffset, at);
    EXPECT_GT(glm::dot(perp, req.poleVector), 0.05f)
        << "mid must follow the pole vector when it flips to -X";
}

// ---------------------------------------------------------------------------
// Look-At IK Tests
// ---------------------------------------------------------------------------

/// @brief Helper: joint at origin facing -Z.
static LookAtIKRequest makeLookAtReq(const glm::vec3& target)
{
    LookAtIKRequest req;
    req.jointPos = glm::vec3(0.0f);
    req.jointGlobalRot = glm::quat(1, 0, 0, 0);
    req.jointLocalRot = glm::quat(1, 0, 0, 0);
    req.target = target;
    req.forwardAxis = glm::vec3(0.0f, 0.0f, -1.0f);
    req.maxAngle = glm::radians(90.0f);
    req.weight = 1.0f;
    return req;
}

TEST(LookAtIKTest, RotatesToFaceTarget)
{
    auto req = makeLookAtReq(glm::vec3(1.0f, 0.0f, 0.0f)); // Target to the right
    LookAtIKResult result = solveLookAtIK(req);

    // Forward should now point at the target, along +X
    glm::vec3 newForward = result.localRot * req.forwardAxis;
    EXPECT_NEAR(newForward.x, 1.0f, 1e-3f);
}

TEST(LookAtIKTest, AlreadyFacingTarget)
{
    auto req = makeLookAtReq(glm::vec3(0.0f, 0.0f, -5.0f)); // Already facing -Z
    LookAtIKResult result = solveLookAtIK(req);

    // Should be near identity (already looking at target)
    EXPECT_NEAR(result.localRot.w, 1.0f, 0.01f);
}

TEST(LookAtIKTest, MaxAngleConstraint)
{
    auto req = makeLookAtReq(glm::vec3(0.0f, 0.0f, 5.0f)); // Target behind (180 degrees)
    req.maxAngle = glm::radians(45.0f);
    LookAtIKResult result = solveLookAtIK(req);

    // It turns all of the angle it may, and no more.
    const glm::vec3 newForward = result.localRot * req.forwardAxis;
    EXPECT_NEAR(glm::dot(newForward, req.forwardAxis), std::cos(glm::radians(45.0f)), 1e-4f);
}

// The joint and its parent are both turned already, as a head on a leaning body is.
TEST(LookAtIKTest, ATurnedJointOnATurnedParentFacesTheTarget)
{
    const glm::quat parentGlobal =
        glm::angleAxis(0.6f, glm::normalize(glm::vec3(1.0f, 0.5f, -0.3f)));
    auto req = makeLookAtReq(glm::vec3(2.0f, 1.5f, -1.0f));
    req.jointPos = glm::vec3(0.2f, 1.6f, 0.1f);
    req.jointLocalRot = glm::angleAxis(-0.5f, glm::normalize(glm::vec3(0.2f, 1.0f, 0.4f)));
    req.jointGlobalRot = parentGlobal * req.jointLocalRot;
    req.maxAngle = glm::radians(180.0f);
    const LookAtIKResult result = solveLookAtIK(req);

    const glm::vec3 newForward = parentGlobal * result.localRot * req.forwardAxis;
    EXPECT_LT(glm::distance(newForward, glm::normalize(req.target - req.jointPos)), 1e-4f);
}

TEST(LookAtIKTest, WeightZeroReturnsOriginal)
{
    auto req = makeLookAtReq(glm::vec3(1.0f, 0.0f, 0.0f));
    req.weight = 0.0f;
    LookAtIKResult result = solveLookAtIK(req);

    EXPECT_NEAR(result.localRot.w, 1.0f, 0.001f);
}

TEST(LookAtIKTest, TargetAtJointPosition)
{
    auto req = makeLookAtReq(glm::vec3(0.0f, 0.0f, 0.0f));
    LookAtIKResult result = solveLookAtIK(req);

    // Should return original (can't look at yourself)
    EXPECT_NEAR(result.localRot.w, req.jointLocalRot.w, 0.001f);
}

// ---------------------------------------------------------------------------
// Foot IK Tests
// ---------------------------------------------------------------------------

/// @brief Helper: standing leg chain (hip at 2, knee at 1, ankle at 0).
static FootIKRequest makeFootReq(const glm::vec3& groundPos, const glm::vec3& groundNormal)
{
    FootIKRequest req;
    req.hipPos    = glm::vec3(0.0f, 2.0f, 0.0f);
    req.kneePos   = glm::vec3(0.0f, 1.0f, 0.0f);
    req.anklePos  = glm::vec3(0.0f, 0.0f, 0.0f);
    req.hipGlobalRot   = glm::quat(1, 0, 0, 0);
    req.kneeGlobalRot  = glm::quat(1, 0, 0, 0);
    req.ankleGlobalRot = glm::quat(1, 0, 0, 0);
    req.hipLocalRot    = glm::quat(1, 0, 0, 0);
    req.kneeLocalRot   = glm::quat(1, 0, 0, 0);
    req.ankleLocalRot  = glm::quat(1, 0, 0, 0);
    req.groundPosition = groundPos;
    req.groundNormal   = groundNormal;
    req.weight = 1.0f;
    return req;
}

TEST(FootIKTest, FlatGroundNoPelvisOffset)
{
    // Ankle is already at Y=0, ground at Y=0
    auto req = makeFootReq(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    FootIKResult result = solveFootIK(req);

    EXPECT_NEAR(result.pelvisOffset, 0.0f, 0.01f);
}

TEST(FootIKTest, LowerGroundPelvisDrops)
{
    // Ground is below ankle by 0.5
    auto req = makeFootReq(glm::vec3(0.0f, -0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    FootIKResult result = solveFootIK(req);

    EXPECT_NEAR(result.pelvisOffset, -0.5f, 0.01f);
}

TEST(FootIKTest, HigherGroundPelvisRises)
{
    // Ground is above ankle by 0.3
    auto req = makeFootReq(glm::vec3(0.0f, 0.3f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    FootIKResult result = solveFootIK(req);

    EXPECT_NEAR(result.pelvisOffset, 0.3f, 0.01f);
}

TEST(FootIKTest, SlopedGroundAlignsAnkle)
{
    // Ground tilted 45 degrees
    glm::vec3 slopeNormal = glm::normalize(glm::vec3(1.0f, 1.0f, 0.0f));
    auto req = makeFootReq(glm::vec3(0.0f, 0.0f, 0.0f), slopeNormal);
    FootIKResult result = solveFootIK(req);

    // The leg stands still, so the ankle's own turn puts the sole on the slope.
    const glm::vec3 sole = result.ankleLocalRot * glm::vec3(0.0f, 1.0f, 0.0f);
    EXPECT_LT(glm::distance(sole, slopeNormal), 1e-4f);
}

TEST(FootIKTest, WeightZeroNoChange)
{
    auto req = makeFootReq(glm::vec3(0.0f, -0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    req.weight = 0.0f;
    FootIKResult result = solveFootIK(req);

    EXPECT_NEAR(result.pelvisOffset, 0.0f, 0.001f);
    EXPECT_NEAR(result.hipLocalRot.w, 1.0f, 0.001f);
}

// A bent limb, its joints already turned, reaches a target out of the plane it
// bends in and at a new distance (3D_E-1360).
TEST(TwoBoneIKTest, ABentLimbReachesATargetOutOfItsPlane_1360)
{
    TwoBoneIKRequest req;
    req.startPos = glm::vec3(0.0f);
    req.midPos = glm::vec3(0.0f, 0.8f, 0.6f);
    req.endPos = glm::vec3(0.0f, 1.6f, 0.0f);
    req.startGlobalRot = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 0.5f)));
    req.midGlobalRot = glm::angleAxis(-1.1f, glm::normalize(glm::vec3(0.3f, 1.0f, -1.0f)));
    const glm::quat parentGlobal = glm::angleAxis(0.4f, glm::vec3(0.0f, 0.0f, 1.0f));
    req.startLocalRot = glm::inverse(parentGlobal) * req.startGlobalRot;
    req.midLocalRot = glm::inverse(req.startGlobalRot) * req.midGlobalRot;
    req.target = glm::vec3(1.0f, 0.9f, 0.4f);
    const glm::vec3 upperBone = glm::inverse(req.startGlobalRot) * (req.midPos - req.startPos);
    const glm::vec3 lowerBone = glm::inverse(req.midGlobalRot) * (req.endPos - req.midPos);

    for (const glm::vec3& pole : {glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, -1.0f)})
    {
        req.poleVector = pole;
        const TwoBoneIKResult result = solveTwoBoneIK(req);
        const glm::quat startGlobal = parentGlobal * result.startLocalRot;
        const glm::vec3 mid = startGlobal * upperBone;
        const glm::vec3 end = mid + startGlobal * result.midLocalRot * lowerBone;
        EXPECT_LT(glm::distance(end, req.target), 1e-3f) << "pole z " << pole.z;
        const glm::vec3 at = glm::normalize(req.target);
        EXPECT_GT(glm::dot(mid - at * glm::dot(mid, at), pole), 0.05f) << "pole z " << pole.z;
    }
}
