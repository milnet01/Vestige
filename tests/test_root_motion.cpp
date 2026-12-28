// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_root_motion.cpp
/// @brief Unit tests for root motion extraction.
#include "animation/skeleton_animator.h"
#include "animation/skeleton.h"
#include "animation/animation_clip.h"
#include "skeleton_test_helpers.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <limits>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// /test-audit 2026-05-17 Ts19-D2: chain-skeleton builder shared with
// test_animation_state_machine.cpp + test_crossfade.cpp via
// skeleton_test_helpers.h. The +Y child offset matters for the
// root-motion delta math, so it's passed explicitly.
static std::shared_ptr<Skeleton> makeTestSkeleton()
{
    return ::Vestige::Testing::makeJointChainSkeleton(2, glm::vec3(0, 1, 0));
}

/// @brief Creates a clip where joint 0 moves from (0,0,0) to (10,0,0) over duration.
static std::shared_ptr<AnimationClip> makeWalkClip(float duration)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "walk";

    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::TRANSLATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, duration};
    ch.values = {0, 0, 0,  10, 0, 0};  // move 10 units along X
    clip->m_channels.push_back(ch);
    clip->computeDuration();
    return clip;
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

class RootMotionTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_skel = makeTestSkeleton();
        m_clip = makeWalkClip(1.0f);

        m_animator.setSkeleton(m_skel);
        m_animator.addClip(m_clip);
    }

    std::shared_ptr<Skeleton> m_skel;
    std::shared_ptr<AnimationClip> m_clip;
    SkeletonAnimator m_animator;
};

TEST_F(RootMotionTest, DefaultModeIsIgnore)
{
    EXPECT_EQ(m_animator.getRootMotionMode(), RootMotionMode::IGNORE);
}

TEST_F(RootMotionTest, NoDeltaWhenIgnored)
{
    m_animator.playIndex(0);
    m_animator.update(0.5f);

    glm::vec3 delta = m_animator.getRootMotionDeltaPosition();
    EXPECT_NEAR(delta.x, 0.0f, 0.001f);
    EXPECT_NEAR(delta.y, 0.0f, 0.001f);
    EXPECT_NEAR(delta.z, 0.0f, 0.001f);
}

TEST_F(RootMotionTest, DeltaExtractedWhenEnabled)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.setRootMotionBone(0);
    m_animator.playIndex(0);

    // First update: initializes baseline, no meaningful delta yet
    m_animator.update(0.1f);

    // Second update: should have a delta
    m_animator.update(0.1f);
    glm::vec3 delta = m_animator.getRootMotionDeltaPosition();

    // The clip linearly interpolates 10 units over 1 second; a 0.1s step is
    // exactly 1.0 (linear interpolation has zero approximation error). 1e-3
    // tolerance catches float-quantisation; the old 0.2 band would have
    // accepted a 20% scale drift in the root-motion extractor.
    EXPECT_NEAR(delta.x, 1.0f, 1e-3f);
    EXPECT_NEAR(delta.y, 0.0f, 0.001f);
    EXPECT_NEAR(delta.z, 0.0f, 0.001f);
}

TEST_F(RootMotionTest, RootBoneZeroedAfterExtraction)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.setRootMotionBone(0);
    m_animator.playIndex(0);

    m_animator.update(0.5f);  // halfway through animation

    // Bone matrices should show root bone at origin (X/Z zeroed)
    const auto& matrices = m_animator.getBoneMatrices();
    ASSERT_GE(matrices.size(), 1u);

    // Root bone X position should be 0 (motion extracted)
    glm::vec3 rootPos(matrices[0][3]);
    EXPECT_NEAR(rootPos.x, 0.0f, 0.01f);
    EXPECT_NEAR(rootPos.z, 0.0f, 0.01f);
}

TEST_F(RootMotionTest, DeltaRotationIsIdentityForTranslationOnly)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.playIndex(0);
    m_animator.update(0.1f);
    m_animator.update(0.1f);

    glm::quat deltaRot = m_animator.getRootMotionDeltaRotation();
    // Should be identity-ish (no rotation in the clip)
    EXPECT_NEAR(deltaRot.w, 1.0f, 0.01f);
    EXPECT_NEAR(deltaRot.x, 0.0f, 0.01f);
    EXPECT_NEAR(deltaRot.y, 0.0f, 0.01f);
    EXPECT_NEAR(deltaRot.z, 0.0f, 0.01f);
}

TEST_F(RootMotionTest, DeltaAccumulatesAcrossFrames)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.setLooping(false);
    m_animator.playIndex(0);

    glm::vec3 totalDelta(0.0f);

    // First frame: init baseline (delta is 0 on this frame)
    m_animator.update(0.1f);
    totalDelta += m_animator.getRootMotionDeltaPosition();

    // Subsequent 9 frames: each produces ~1 unit of delta
    for (int i = 0; i < 9; ++i)
    {
        m_animator.update(0.1f);
        totalDelta += m_animator.getRootMotionDeltaPosition();
    }

    // First frame has no delta (baseline init), so 9 frames × 1 unit = 9 units.
    // Linear interpolation is exact; tolerance covers float-summation noise only.
    EXPECT_NEAR(totalDelta.x, 9.0f, 1e-3f);
}

// 3D_E-0859: at a loop point the root jumps from its end position back
// to its start. The delta must carry on forward, not jump back.
TEST_F(RootMotionTest, LoopWrapKeepsMovingForward)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.setLooping(true);
    m_animator.playIndex(0);

    m_animator.update(0.1f);  // baseline at 1.0
    m_animator.update(0.8f);  // 1.0 -> 9.0
    m_animator.update(0.2f);  // 9.0 -> end (10) -> wraps -> 1.0: travels 2
    EXPECT_NEAR(m_animator.getRootMotionDeltaPosition().x, 2.0f, 1e-3f);

    m_animator.update(2.1f);  // 1.0 -> two whole loops -> 2.0: travels 21
    EXPECT_NEAR(m_animator.getRootMotionDeltaPosition().x, 21.0f, 1e-3f);
}

// A huge time step over a very short clip must not overflow the wrap count.
TEST_F(RootMotionTest, HugeTimeStepKeepsTheWrapTravelBounded)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeTestSkeleton());
    animator.addClip(makeWalkClip(0.001f));
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator.setRootMotionBone(0);
    animator.setLooping(true);
    animator.playIndex(0);

    animator.update(0.1f);
    animator.update(1.0e7f);
    const float x = animator.getRootMotionDeltaPosition().x;
    EXPECT_TRUE(std::isfinite(x));
    EXPECT_LE(std::abs(x), 10.0f * 1100.0f);
}

// A clip whose length is not a usable positive number plays as a still pose.
TEST(AnimationClipDuration, TinyOrInfiniteLastTimestampGivesZeroDuration)
{
    auto make = [](float last)
    {
        AnimationClip clip;
        AnimationChannel ch;
        ch.jointIndex = 0;
        ch.targetPath = AnimTargetPath::TRANSLATION;
        ch.interpolation = AnimInterpolation::LINEAR;
        ch.timestamps = {0.0f, last};
        ch.values = {0, 0, 0, 1, 0, 0};
        clip.m_channels.push_back(ch);
        clip.computeDuration();
        return clip.getDuration();
    };
    EXPECT_EQ(make(1.0e-9f), 0.0f);
    EXPECT_EQ(make(std::numeric_limits<float>::infinity()), 0.0f);
    EXPECT_EQ(make(std::nanf("")), 0.0f);
    EXPECT_FLOAT_EQ(make(2.0f), 2.0f);
}

// 3D_E-0859: in a crossfade, a clip's wrap adds its travel scaled by that
// clip's blend weight.
TEST_F(RootMotionTest, CrossfadeWrapIsWeightedByBlend)
{
    auto second = makeWalkClip(1.0f);
    second->m_name = "walk2";
    m_animator.addClip(second);
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.setLooping(true);
    m_animator.playIndex(0);
    m_animator.update(0.1f);
    m_animator.update(0.7f);                 // walk at 0.8
    m_animator.crossfadeTo("walk2", 10.0f);  // slow blend into walk2 at 0.0

    m_animator.update(0.1f);  // walk 0.9, walk2 0.1
    m_animator.update(0.2f);  // walk wraps to 0.1, walk2 at 0.3
    // Both walk 10 units a second, so whatever the blend the step is 2.
    EXPECT_NEAR(m_animator.getRootMotionDeltaPosition().x, 2.0f, 1e-3f);
}

/// @brief A clip turning joint 0 a quarter turn about Y over its duration.
static std::shared_ptr<AnimationClip> makeTurnClip(float duration)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "turn";

    glm::quat end = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::ROTATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, duration};
    ch.values = {0, 0, 0, 1,  end.x, end.y, end.z, end.w};  // glTF order x,y,z,w
    clip->m_channels.push_back(ch);
    clip->computeDuration();
    return clip;
}

// 3D_E-0859: a looping turn keeps turning the same way across the wrap.
TEST_F(RootMotionTest, LoopWrapKeepsTurning)
{
    SkeletonAnimator animator;
    animator.setSkeleton(m_skel);
    animator.addClip(makeTurnClip(1.0f));
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator.setLooping(true);
    animator.playIndex(0);

    animator.update(0.1f);  // baseline at 9 degrees
    animator.update(0.8f);  // to 81 degrees
    animator.update(0.2f);  // to 90, wrap, to 9: turns 18 degrees
    glm::quat delta = animator.getRootMotionDeltaRotation();
    float degrees = glm::degrees(glm::angle(delta)) * glm::sign(glm::axis(delta).y);
    EXPECT_NEAR(degrees, 18.0f, 0.05f);
}

TEST_F(RootMotionTest, NoDeltaWhenNotPlaying)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    // Don't call playIndex
    m_animator.update(0.1f);

    glm::vec3 delta = m_animator.getRootMotionDeltaPosition();
    EXPECT_NEAR(delta.x, 0.0f, 0.001f);
}

TEST_F(RootMotionTest, SetModeResetsInitialization)
{
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.playIndex(0);
    m_animator.update(0.5f);

    // Change mode — should re-initialize
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.update(0.1f);
    // First frame after reset: baseline init, delta should be minimal
    glm::vec3 delta = m_animator.getRootMotionDeltaPosition();
    // On first frame after re-init, delta is 0 (baseline capture)
    EXPECT_NEAR(delta.x, 0.0f, 0.001f);
}

// 3D_E-1479: the gap between the two clips' roots is not travel, and the first
// frame of a fade travels like any other.
TEST_F(RootMotionTest, AFadeBetweenRootsApartAddsNoTravel_1479)
{
    const auto addClip = [this](const char* name, float from, float to)
    {
        auto clip = makeWalkClip(1.0f);
        clip->m_name = name;
        clip->m_channels[0].values = {from, 0, 0, to, 0, 0};
        m_animator.addClip(clip);
    };
    addClip("standHere", 0.0f, 0.0f);
    addClip("standThere", 5.0f, 5.0f);
    addClip("walkThere", 100.0f, 110.0f);
    m_animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    m_animator.setLooping(true);

    m_animator.play("standHere");
    m_animator.update(0.1f);
    m_animator.crossfadeTo("standThere", 0.5f);
    for (int i = 0; i < 8; ++i)
    {
        m_animator.update(0.1f);
        EXPECT_NEAR(m_animator.getRootMotionDeltaPosition().x, 0.0f, 1e-4f) << "frame " << i;
    }

    m_animator.play("walk");
    m_animator.update(0.1f);
    m_animator.crossfadeTo("walkThere", 0.5f);
    for (int i = 0; i < 8; ++i)
    {
        m_animator.update(0.1f);
        EXPECT_NEAR(m_animator.getRootMotionDeltaPosition().x, 1.0f, 1e-3f) << "frame " << i;
    }
}
