// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_skeleton_animator.cpp
/// @brief Unit tests for SkeletonAnimator component.
#include "animation/skeleton_animator.h"
#include "animation/skeleton.h"
#include "animation/animation_clip.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static std::shared_ptr<Skeleton> makeSimpleSkeleton()
{
    auto skeleton = std::make_shared<Skeleton>();

    Joint root;
    root.name = "Root";
    root.parentIndex = -1;
    root.inverseBindMatrix = glm::mat4(1.0f);
    root.localBindTransform = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 0));

    Joint child;
    child.name = "Child";
    child.parentIndex = 0;
    child.inverseBindMatrix = glm::inverse(glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0)));
    child.localBindTransform = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0));

    skeleton->m_joints = {root, child};
    skeleton->m_rootJoints = {0};
    return skeleton;
}

static std::shared_ptr<AnimationClip> makeSimpleClip()
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Walk";

    // Translate root from (0,0,0) to (5,0,0) over 1 second
    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::TRANSLATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, 1.0f};
    ch.values = {0, 0, 0,  5, 0, 0};
    clip->m_channels.push_back(ch);

    clip->computeDuration();
    return clip;
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

TEST(SkeletonAnimatorTest, DefaultState)
{
    SkeletonAnimator animator;
    EXPECT_FALSE(animator.isPlaying());
    EXPECT_FALSE(animator.isPaused());
    EXPECT_TRUE(animator.isLooping());
    EXPECT_FLOAT_EQ(animator.getSpeed(), 1.0f);
    EXPECT_FLOAT_EQ(animator.getCurrentTime(), 0.0f);
    EXPECT_EQ(animator.getActiveClipIndex(), -1);
    EXPECT_FALSE(animator.hasBones());
    EXPECT_TRUE(animator.getBoneMatrices().empty());
}

TEST(SkeletonAnimatorTest, SetSkeleton)
{
    SkeletonAnimator animator;
    auto skeleton = makeSimpleSkeleton();
    animator.setSkeleton(skeleton);

    EXPECT_EQ(animator.getSkeleton(), skeleton);
    EXPECT_EQ(animator.getBoneMatrices().size(), 2u);
}

TEST(SkeletonAnimatorTest, AddAndPlayClip)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());

    EXPECT_EQ(animator.getClipCount(), 1);
    EXPECT_EQ(animator.getClip(0)->getName(), "Walk");

    animator.play("Walk");
    EXPECT_TRUE(animator.isPlaying());
    EXPECT_EQ(animator.getActiveClipIndex(), 0);
    EXPECT_FLOAT_EQ(animator.getCurrentTime(), 0.0f);
}

TEST(SkeletonAnimatorTest, UpdateAdvancesTime)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.play("Walk");

    animator.update(0.5f);
    EXPECT_NEAR(animator.getCurrentTime(), 0.5f, 0.001f);
}

TEST(SkeletonAnimatorTest, UpdateComputesBoneMatrices)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.play("Walk");

    animator.update(0.5f);

    EXPECT_TRUE(animator.hasBones());
    const auto& matrices = animator.getBoneMatrices();
    EXPECT_EQ(matrices.size(), 2u);

    // Root joint at t=0.5: translated to (2.5, 0, 0)
    // bone matrix = global * inverseBindMatrix (identity for root)
    // So bone[0] should translate by (2.5, 0, 0)
    EXPECT_NEAR(matrices[0][3][0], 2.5f, 0.1f);  // x translation
}

// Ts20-CV16: makeSimpleClip animates only TRANSLATION, so the ROTATION
// and SCALE sampling + compose paths were untested. The root joint has an
// identity bind, so bone[0] equals the sampled local transform directly.

TEST(SkeletonAnimatorTest, RotationChannelRotatesBoneMatrix_CV16)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());

    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "RotY90";
    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::ROTATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, 1.0f};
    // glTF packs rotation as (x, y, z, w); 90° about +Y → (0, √½, 0, √½).
    // Both keyframes identical so any sample time yields exactly that quat.
    const float q = 0.70710678f;  // sin(45°) = cos(45°)
    ch.values = {0.0f, q, 0.0f, q,  0.0f, q, 0.0f, q};
    clip->m_channels.push_back(ch);
    clip->computeDuration();

    animator.addClip(clip);
    animator.play("RotY90");
    animator.update(0.5f);

    const glm::mat4& bone = animator.getBoneMatrices()[0];
    // Right-handed +90° about Y maps +X → −Z and +Z → +X, Y unchanged.
    const glm::vec3 xAxis = glm::vec3(bone * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    const glm::vec3 zAxis = glm::vec3(bone * glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));

    EXPECT_NEAR(xAxis.x, 0.0f, 1e-4f);
    EXPECT_NEAR(xAxis.y, 0.0f, 1e-4f);
    EXPECT_NEAR(xAxis.z, -1.0f, 1e-4f);

    EXPECT_NEAR(zAxis.x, 1.0f, 1e-4f);
    EXPECT_NEAR(zAxis.y, 0.0f, 1e-4f);
    EXPECT_NEAR(zAxis.z, 0.0f, 1e-4f);
}

TEST(SkeletonAnimatorTest, ScaleChannelScalesBoneMatrix_CV16)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());

    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "ScaleXYZ";
    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::SCALE;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, 1.0f};
    ch.values = {2.0f, 3.0f, 4.0f,  2.0f, 3.0f, 4.0f};
    clip->m_channels.push_back(ch);
    clip->computeDuration();

    animator.addClip(clip);
    animator.play("ScaleXYZ");
    animator.update(0.5f);

    const glm::mat4& bone = animator.getBoneMatrices()[0];
    // Identity bind → bone = scale(2,3,4); the factors sit on the diagonal.
    EXPECT_NEAR(bone[0][0], 2.0f, 1e-4f);
    EXPECT_NEAR(bone[1][1], 3.0f, 1e-4f);
    EXPECT_NEAR(bone[2][2], 4.0f, 1e-4f);
}

// 3D_E-0874: a channel with no keyframes sampled as (0, 0, 0), so an empty
// scale channel shrank its joint to a point. A channel that says nothing
// leaves the joint at its bind pose.
TEST(SkeletonAnimatorTest, ChannelWithNoKeyframesLeavesTheJointAtItsBindPose)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());

    auto clip = makeSimpleClip();  // moves the root, so the clip has a duration
    for (AnimTargetPath path : {AnimTargetPath::SCALE, AnimTargetPath::TRANSLATION})
    {
        AnimationChannel empty;
        empty.jointIndex = 1;
        empty.targetPath = path;
        empty.interpolation = AnimInterpolation::LINEAR;
        clip->m_channels.push_back(empty);
    }

    animator.addClip(clip);
    animator.play("Walk");
    animator.update(0.5f);

    // The child's bind pose is one unit above the root, and its inverse bind
    // undoes exactly that: its bone matrix is the root's motion alone.
    const glm::mat4& child = animator.getBoneMatrices()[1];
    EXPECT_NEAR(child[0][0], 1.0f, 1e-4f) << "the empty scale channel scaled the joint";
    EXPECT_NEAR(child[1][1], 1.0f, 1e-4f);
    EXPECT_NEAR(child[2][2], 1.0f, 1e-4f);
    EXPECT_NEAR(child[3][1], 0.0f, 1e-4f) << "the empty translation channel moved the joint";
}

TEST(SkeletonAnimatorTest, LoopingWrapsTime)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.setLooping(true);
    animator.play("Walk");

    // Duration is 1.0s, advance by 1.5s should wrap to 0.5s
    animator.update(1.5f);
    EXPECT_NEAR(animator.getCurrentTime(), 0.5f, 0.01f);
}

TEST(SkeletonAnimatorTest, NonLoopingStopsAtEnd)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.setLooping(false);
    animator.play("Walk");

    animator.update(2.0f);
    EXPECT_FALSE(animator.isPlaying());
    EXPECT_FLOAT_EQ(animator.getCurrentTime(), 1.0f);
}

TEST(SkeletonAnimatorTest, PauseStopsAdvance)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.play("Walk");

    animator.update(0.3f);
    animator.setPaused(true);
    float timeAtPause = animator.getCurrentTime();

    animator.update(0.5f);
    EXPECT_FLOAT_EQ(animator.getCurrentTime(), timeAtPause);
}

TEST(SkeletonAnimatorTest, SpeedMultiplier)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.setSpeed(2.0f);
    animator.play("Walk");

    animator.update(0.25f);
    // With speed=2, effective dt = 0.5
    EXPECT_NEAR(animator.getCurrentTime(), 0.5f, 0.01f);
}

TEST(SkeletonAnimatorTest, StopResetsState)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.play("Walk");
    animator.update(0.5f);

    animator.stop();
    EXPECT_FALSE(animator.isPlaying());
    EXPECT_FLOAT_EQ(animator.getCurrentTime(), 0.0f);
    EXPECT_EQ(animator.getActiveClipIndex(), -1);
}

TEST(SkeletonAnimatorTest, ClonePreservesState)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.setSpeed(1.5f);
    animator.setLooping(false);
    animator.play("Walk");
    animator.update(0.3f);
    ASSERT_GT(animator.getCurrentTime(), 0.0f);

    auto cloned = animator.clone();
    auto* clonedAnim = dynamic_cast<SkeletonAnimator*>(cloned.get());
    ASSERT_NE(clonedAnim, nullptr);

    // Shared data should be the same
    EXPECT_EQ(clonedAnim->getSkeleton(), animator.getSkeleton());
    EXPECT_EQ(clonedAnim->getClipCount(), 1);

    // Playback state should be reset for cloned entity
    EXPECT_FLOAT_EQ(clonedAnim->getCurrentTime(), 0.0f);
    EXPECT_FLOAT_EQ(clonedAnim->getSpeed(), 1.5f);
    EXPECT_FALSE(clonedAnim->isLooping());
}

TEST(SkeletonAnimatorTest, PlayByIndex)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());

    animator.playIndex(0);
    EXPECT_TRUE(animator.isPlaying());
    EXPECT_EQ(animator.getActiveClipIndex(), 0);

    // Invalid index does nothing
    animator.playIndex(99);
    EXPECT_EQ(animator.getActiveClipIndex(), 0);
}

TEST(SkeletonAnimatorTest, PlayNonExistentClipDoesNothing)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());

    animator.play("NonExistent");
    EXPECT_FALSE(animator.isPlaying());
}

// ---------------------------------------------------------------------------
// AUDIT A1 — bone matrices for shuffled-storage skeleton match the matrices
// for the same hierarchy stored in parent-before-child order. Pre-A1 this
// equivalence broke because computeBoneMatrices iterated 0..N and read the
// parent's global before it had been written.
// ---------------------------------------------------------------------------
TEST(SkeletonAnimatorTest, ShuffledStorageEqualsSortedStorageBoneMatrices_A1)
{
    // Hierarchy (logical): Root → Mid → Leaf.
    const glm::mat4 rootLocal = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::mat4 midLocal  = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 3.0f, 0.0f));
    const glm::mat4 leafLocal = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 rootIbm   = glm::inverse(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::mat4 midIbm    = glm::inverse(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 3.0f, 0.0f)));
    const glm::mat4 leafIbm   = glm::inverse(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 4.0f, 0.0f)));

    // Sorted storage: parent index < own index everywhere.
    auto sorted = std::make_shared<Skeleton>();
    {
        Joint r; r.name = "Root"; r.parentIndex = -1;
        r.localBindTransform = rootLocal; r.inverseBindMatrix = rootIbm;
        Joint m; m.name = "Mid"; m.parentIndex = 0;
        m.localBindTransform = midLocal; m.inverseBindMatrix = midIbm;
        Joint l; l.name = "Leaf"; l.parentIndex = 1;
        l.localBindTransform = leafLocal; l.inverseBindMatrix = leafIbm;
        sorted->m_joints = {r, m, l};
        sorted->m_rootJoints = {0};
        sorted->buildUpdateOrder();
    }

    // Shuffled storage: same hierarchy with indices [Leaf=0, Root=1, Mid=2].
    auto shuffled = std::make_shared<Skeleton>();
    {
        Joint l; l.name = "Leaf"; l.parentIndex = 2;
        l.localBindTransform = leafLocal; l.inverseBindMatrix = leafIbm;
        Joint r; r.name = "Root"; r.parentIndex = -1;
        r.localBindTransform = rootLocal; r.inverseBindMatrix = rootIbm;
        Joint m; m.name = "Mid"; m.parentIndex = 1;
        m.localBindTransform = midLocal; m.inverseBindMatrix = midIbm;
        shuffled->m_joints = {l, r, m};
        shuffled->m_rootJoints = {1};
        shuffled->buildUpdateOrder();
    }

    // Drive both animators through one tick of a degenerate "play the bind
    // pose" clip so computeBoneMatrices runs and writes m_boneMatrices.
    auto makeClip = [](int rootJointIndex) {
        auto clip = std::make_shared<AnimationClip>();
        clip->m_name = "Bind";
        AnimationChannel ch;
        ch.jointIndex = rootJointIndex;
        ch.targetPath = AnimTargetPath::TRANSLATION;
        ch.interpolation = AnimInterpolation::STEP;
        ch.timestamps = {0.0f, 1.0f};
        ch.values = {1, 0, 0,  1, 0, 0};
        clip->m_channels.push_back(ch);
        clip->computeDuration();
        return clip;
    };

    SkeletonAnimator sortedAnim;
    sortedAnim.setSkeleton(sorted);
    sortedAnim.addClip(makeClip(0));
    sortedAnim.play("Bind");
    sortedAnim.update(0.0f);

    SkeletonAnimator shuffledAnim;
    shuffledAnim.setSkeleton(shuffled);
    shuffledAnim.addClip(makeClip(1));
    shuffledAnim.play("Bind");
    shuffledAnim.update(0.0f);

    const auto& sortedBones = sortedAnim.getBoneMatrices();
    const auto& shuffledBones = shuffledAnim.getBoneMatrices();
    ASSERT_EQ(sortedBones.size(), 3u);
    ASSERT_EQ(shuffledBones.size(), 3u);

    // sortedBones[0]=Root, [1]=Mid, [2]=Leaf.
    // shuffledBones[0]=Leaf, [1]=Root, [2]=Mid.
    auto expectMatNear = [](const glm::mat4& a, const glm::mat4& b, const char* lbl) {
        for (int c = 0; c < 4; ++c)
        {
            for (int r = 0; r < 4; ++r)
            {
                EXPECT_NEAR(a[c][r], b[c][r], 1e-4f) << lbl << "[" << c << "][" << r << "]";
            }
        }
    };
    expectMatNear(sortedBones[0], shuffledBones[1], "Root");
    expectMatNear(sortedBones[1], shuffledBones[2], "Mid");
    expectMatNear(sortedBones[2], shuffledBones[0], "Leaf");
}

// ---------------------------------------------------------------------------
// Slice R2 — previous-pose history for animated motion vectors (§9.2, §9.10)
// ---------------------------------------------------------------------------

// Test 1 — the prev pose lags the current pose by exactly one frame.
TEST(SkeletonAnimatorTest, PrevPoseSnapshotLagsByOneFrame_R2)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.play("Walk");

    // Frame 1 → root translated to x≈1.5; capture this pose.
    animator.update(0.3f);
    const std::vector<glm::mat4> poseFrame1 = animator.getBoneMatrices();
    EXPECT_NEAR(poseFrame1[0][3][0], 1.5f, 0.05f);

    // Frame 2 → root translated to x≈3.0; prev must equal frame 1's pose.
    animator.update(0.3f);
    EXPECT_NEAR(animator.getBoneMatrices()[0][3][0], 3.0f, 0.05f);

    const auto& prev = animator.getPrevBoneMatrices();
    ASSERT_EQ(prev.size(), poseFrame1.size());
    for (size_t i = 0; i < prev.size(); ++i)
    {
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                EXPECT_NEAR(prev[i][c][r], poseFrame1[i][c][r], 1e-5f)
                    << "prev[" << i << "][" << c << "][" << r << "]";
    }
    // And prev is genuinely lagged — it differs from the now-current pose.
    EXPECT_GT(std::abs(animator.getBoneMatrices()[0][3][0] - prev[0][3][0]), 1.0f);
}

// Test 2 — first frame: prev == current ⇒ zero pose motion.
TEST(SkeletonAnimatorTest, FirstFramePrevPoseEqualsCurrent_R2)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.play("Walk");

    animator.update(0.3f);  // single update — no prior frame to lag

    const auto& cur = animator.getBoneMatrices();
    const auto& prev = animator.getPrevBoneMatrices();
    ASSERT_EQ(cur.size(), prev.size());
    for (size_t i = 0; i < cur.size(); ++i)
    {
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                EXPECT_NEAR(prev[i][c][r], cur[i][c][r], 1e-6f)
                    << "frame1 prev != current at [" << i << "][" << c << "][" << r << "]";
    }
    EXPECT_TRUE(animator.getPrevMorphWeights() == animator.getMorphWeights());
}

// 3D_E-0634: a finished non-looping clip must keep reporting bone data.
// `hasBones()` gates `RenderItem::boneMatrices` (scene.cpp), so returning
// false on completion makes the renderer draw u_hasBones=false — the mesh
// snaps back to bind pose — while the matrices are still valid.
TEST(SkeletonAnimatorTest, NonLoopingClipKeepsBonesAfterCompletion)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.setLooping(false);
    animator.play("Walk");

    animator.update(0.5f);
    ASSERT_TRUE(animator.isPlaying());
    ASSERT_TRUE(animator.hasBones());
    const auto poseMidClip = animator.getBoneMatrices();

    // Advance past the 1-second clip duration so playback completes.
    animator.update(1.0f);
    ASSERT_FALSE(animator.isPlaying()) << "clip should have finished";

    EXPECT_TRUE(animator.hasBones())
        << "bone data is still valid after a one-shot clip ends";
    EXPECT_EQ(animator.getBoneMatrices().size(), poseMidClip.size());

    // The held pose is the clip's last frame, not the bind pose.
    EXPECT_NEAR(animator.getBoneMatrices()[0][3][0], 5.0f, 0.1f);
}

TEST(SkeletonAnimatorTest, NullClipIsIgnoredByAddClip)
{
    SkeletonAnimator animator;
    animator.addClip(nullptr);
    animator.addClip(makeSimpleClip());

    EXPECT_EQ(animator.getClipCount(), 1);
    EXPECT_NO_THROW(animator.play("Walk"));
    EXPECT_NO_THROW(animator.crossfadeTo("Walk", 0.2f));
    EXPECT_TRUE(animator.isPlaying());
}

// A joint the clip does not animate holds its bind pose exactly, also when
// that bind pose is scaled or reflected (quat_cast of such a matrix is not
// its rotation).
TEST(SkeletonAnimatorTest, ScaledAndReflectedBindPosesAreKept)
{
    auto skeleton = makeSimpleSkeleton();
    const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), 0.5f, glm::vec3(0, 1, 0));
    const glm::mat4 scaledBind = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0))
                               * turn * glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 2.0f, 2.0f));
    const glm::mat4 reflectedBind = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 0, 0))
                                  * turn * glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f));
    skeleton->m_joints[1].localBindTransform = scaledBind;
    Joint reflected;
    reflected.name = "Reflected";
    reflected.parentIndex = 0;
    reflected.localBindTransform = reflectedBind;
    skeleton->m_joints.push_back(reflected);

    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(makeSimpleClip());  // animates the root only
    animator.playIndex(0);
    animator.update(0.0f);

    const auto& globals = animator.getJointGlobalTransforms();
    const glm::mat4 expected[2] = {globals[0] * scaledBind, globals[0] * reflectedBind};
    for (int j = 0; j < 2; ++j)
    {
        for (int c = 0; c < 4; ++c)
        {
            for (int r = 0; r < 4; ++r)
            {
                EXPECT_NEAR(globals[static_cast<size_t>(j + 1)][c][r], expected[j][c][r], 1e-4f)
                    << "joint " << j + 1 << " [" << c << "][" << r << "]";
            }
        }
    }
}

TEST(SkeletonAnimatorTest, DecomposeJointTransformRebuildsAReflection)
{
    const glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3))
                      * glm::rotate(glm::mat4(1.0f), 0.7f, glm::normalize(glm::vec3(1, 1, 0)))
                      * glm::scale(glm::mat4(1.0f), glm::vec3(1.5f, -0.5f, 2.0f));
    glm::vec3 t;
    glm::quat r;
    glm::vec3 s;
    decomposeJointTransform(m, t, r, s);
    EXPECT_NEAR(glm::length(r), 1.0f, 1e-5f);
    EXPECT_LT(s.x * s.y * s.z, 0.0f);
    const glm::mat4 rebuilt = glm::translate(glm::mat4(1.0f), t) * glm::mat4_cast(r)
                            * glm::scale(glm::mat4(1.0f), s);
    for (int c = 0; c < 4; ++c)
    {
        for (int row = 0; row < 4; ++row)
        {
            EXPECT_NEAR(rebuilt[c][row], m[c][row], 1e-4f) << "[" << c << "][" << row << "]";
        }
    }
}

// 3D_E-1482: a ragdoll or a cut reads the joints of a model that plays nothing.
TEST(SkeletonAnimatorTest, WithoutAClipTheJointsAreInTheBindPose_1482)
{
    const auto expectBindPose = [](const SkeletonAnimator& animator)
    {
        const auto& joints = animator.getJointGlobalTransforms();
        ASSERT_EQ(joints.size(), 2u);
        EXPECT_NEAR(glm::length(joints[0][3] - glm::vec4(0, 0, 0, 1)), 0.0f, 1e-5f);
        EXPECT_NEAR(glm::length(joints[1][3] - glm::vec4(0, 1, 0, 1)), 0.0f, 1e-5f);
        EXPECT_NEAR(joints[1][0][0], 1.0f, 1e-5f);
    };
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    expectBindPose(animator);

    // Nor does a clip that was taken away leave its pose behind.
    animator.addClip(makeSimpleClip());
    animator.play("Walk");
    animator.update(0.5f);
    ASSERT_GT(animator.getJointGlobalTransforms()[0][3].x, 2.0f);
    const uint64_t played = animator.getPoseGeneration();
    animator.stop();
    animator.applyPose();
    expectBindPose(animator);
    EXPECT_NE(animator.getPoseGeneration(), played);
}

// 3D_E-1482: with the bones at rest and the joints elsewhere, a model doubles in
// size as a ragdoll or a cut takes it over.
TEST(SkeletonAnimatorTest, WithoutAClipBonesAndJointsAgree_1482)
{
    auto skeleton = makeSimpleSkeleton();
    // The skeleton stands at twice the size its skin was bound at.
    skeleton->m_joints[0].localBindTransform = glm::scale(glm::mat4(1.0f), glm::vec3(2.0f));
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);

    const auto& joints = animator.getJointGlobalTransforms();
    const auto& bones = animator.getBoneMatrices();
    ASSERT_EQ(joints.size(), 2u);
    ASSERT_EQ(bones.size(), 2u);
    EXPECT_NEAR(joints[1][3].y, 2.0f, 1e-5f);
    for (std::size_t i = 0; i < bones.size(); ++i)
    {
        const glm::mat4 expected = joints[i] * skeleton->m_joints[i].inverseBindMatrix;
        for (int column = 0; column < 4; ++column)
        {
            EXPECT_LT(glm::distance(bones[i][column], expected[column]), 1e-5f) << "joint " << i;
        }
    }
}

// 3D_E-1483: a clip that has ended still goes on when the speed turns round,
// after a save and load, a seek to where it is, or a change in the Inspector.
TEST(SkeletonAnimatorTest, AnEndedClipGoesOnAfterItIsResumed_1483)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    animator.addClip(makeSimpleClip());
    animator.setLooping(false);
    const auto turnsRound = [&animator](float speed)
    {
        animator.setSpeed(speed);
        return animator.isPlaying();
    };
    for (const float speed : {1.0f, -1.0f})
    {
        SCOPED_TRACE(speed);
        const auto end = [&animator, speed]
        {
            animator.setSpeed(speed);
            animator.play("Walk");
            animator.update(5.0f);
            ASSERT_FALSE(animator.isPlaying());
        };
        end();
        animator.resumePlayback(animator.getPlayback());
        EXPECT_FALSE(animator.isPlaying());
        EXPECT_TRUE(turnsRound(-speed)) << "resumed";
        end();
        animator.setPlayback(animator.getPlayback());
        EXPECT_TRUE(turnsRound(-speed)) << "set again";
        end();
        animator.setCurrentTime(animator.getCurrentTime());
        EXPECT_TRUE(turnsRound(-speed)) << "sought";
    }

    animator.stop();
    animator.setPlayback({"Walk", 0, 0.0f, 1.0f, false, false});
    EXPECT_FALSE(turnsRound(2.0f)) << "never started, it has not ended";
}

// 3D_E-1483: a pose is all a clip without length has.
TEST(SkeletonAnimatorTest, AOneShotWithoutLengthStaysEndedAtAnySpeed_1483)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    auto pose = std::make_shared<AnimationClip>();
    pose->m_name = "Pose";
    animator.addClip(pose);
    animator.setLooping(false);
    animator.play("Pose");
    animator.update(0.1f);
    ASSERT_FALSE(animator.isPlaying());
    animator.setSpeed(1.0f);
    EXPECT_FALSE(animator.isPlaying());
    animator.setSpeed(-1.0f);
    EXPECT_FALSE(animator.isPlaying());
}

// 3D_E-1483: played backward, a one-shot has its end to begin from.
TEST(SkeletonAnimatorTest, AOneShotPlayedBackwardBeginsAtItsEnd_1483)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    auto clip = makeSimpleClip();
    const float duration = clip->getDuration();
    clip->m_events.push_back({duration, "end", "end", ""});
    animator.addClip(clip);
    const auto expectBackward = [&animator, duration](const std::string& what)
    {
        animator.update(0.25f);
        EXPECT_TRUE(animator.isPlaying()) << what;
        EXPECT_NEAR(animator.getCurrentTime(), duration - 0.25f, 1e-5f) << what;
        EXPECT_EQ(animator.getPassedEvents().size(), 1u) << what;
        animator.update(0.25f);
        EXPECT_TRUE(animator.getPassedEvents().empty()) << what;
    };

    animator.setSpeed(-1.0f);
    animator.setLooping(false);
    animator.play("Walk");
    expectBackward("speed, then play");

    // A state machine fades first and sets the speed after.
    animator.setSpeed(1.0f);
    animator.setLooping(true);
    animator.play("Walk");
    animator.setSpeed(-1.0f);
    animator.setLooping(false);
    expectBackward("play, then speed");

    animator.setPlayback({"Walk", 0, 0.0f, -1.0f, false, true});
    EXPECT_EQ(animator.getPlayback().time, 0.0f) << "what the Inspector shows is what was typed";
    const auto copy = animator.clone();
    expectBackward("from a scene file");
    EXPECT_NEAR(static_cast<SkeletonAnimator&>(*copy).getCurrentTime(), duration, 1e-5f) << "a copy";

    animator.play("Walk");
    animator.setCurrentTime(0.5f);
    animator.setSpeed(-2.0f);
    animator.update(0.1f);
    EXPECT_NEAR(animator.getCurrentTime(), 0.3f, 1e-5f) << "a seek is not overruled";
}

// 3D_E-1483: a clip that does not loop stops at its start as it does at its end.
TEST(SkeletonAnimatorTest, AOneShotPlayedBackwardStopsAtItsStart_1483)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeSimpleSkeleton());
    auto clip = makeSimpleClip();
    clip->m_events.push_back({0.0f, "start", "start", ""});
    animator.addClip(clip);
    animator.setLooping(false);
    animator.play("Walk");
    animator.setCurrentTime(0.5f);
    animator.setSpeed(-1.0f);

    animator.update(0.25f);
    EXPECT_TRUE(animator.isPlaying());
    EXPECT_TRUE(animator.getPassedEvents().empty());
    animator.update(5.0f);
    EXPECT_FALSE(animator.isPlaying());
    EXPECT_EQ(animator.getCurrentTime(), 0.0f);
    EXPECT_EQ(animator.getPassedEvents().size(), 1u) << "the event at the very start";

    animator.setSpeed(-2.0f);
    EXPECT_FALSE(animator.isPlaying()) << "there is nothing before the start";
    animator.setSpeed(1.0f);
    animator.update(0.1f);
    EXPECT_NEAR(animator.getJointGlobalTransforms()[0][3].x, 0.5f, 1e-4f)
        << "forward again, it moves at once";

    animator.update(5.0f);
    EXPECT_FALSE(animator.isPlaying());
    animator.setSpeed(1.0f);
    EXPECT_FALSE(animator.isPlaying()) << "it has ended";
    animator.stop();
    animator.setSpeed(-1.0f);
    EXPECT_FALSE(animator.isPlaying()) << "stopped by hand, it stays stopped";
}
