// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_morph_target_pipeline.cpp
/// @brief Tests for the GPU morph target deformation pipeline (WEIGHTS sampling, SSBO, weight API).
#include <gtest/gtest.h>

#include "animation/skeleton_animator.h"
#include "animation/animation_clip.h"
#include "animation/skeleton.h"
#include "animation/morph_target.h"
#include "scene/entity.h"
#include "scene/scene.h"

using namespace Vestige;

// --- SkeletonAnimator morph weight API ---

TEST(MorphTargetPipeline, SetMorphTargetCountResizesWeights)
{
    SkeletonAnimator animator;
    EXPECT_TRUE(animator.getMorphWeights().empty());

    animator.setMorphTargetCount(4);
    EXPECT_EQ(animator.getMorphWeights().size(), 4u);
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[0], 0.0f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[3], 0.0f);
}

TEST(MorphTargetPipeline, SetMorphWeightByIndex)
{
    SkeletonAnimator animator;
    animator.setMorphTargetCount(3);

    animator.setMorphWeight(0, 1.0f);
    animator.setMorphWeight(1, 0.5f);
    animator.setMorphWeight(2, 0.25f);

    EXPECT_FLOAT_EQ(animator.getMorphWeights()[0], 1.0f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[1], 0.5f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[2], 0.25f);
}

TEST(MorphTargetPipeline, SetMorphWeightOutOfBoundsIgnored)
{
    SkeletonAnimator animator;
    animator.setMorphTargetCount(2);
    animator.setMorphWeight(5, 1.0f);  // Out of bounds — should not crash
    animator.setMorphWeight(-1, 1.0f); // Negative index — should not crash
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[0], 0.0f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[1], 0.0f);
}

TEST(MorphTargetPipeline, NegativeTargetCountIgnored)
{
    SkeletonAnimator animator;
    animator.setMorphTargetCount(-1);
    EXPECT_TRUE(animator.getMorphWeights().empty());
}

// --- WEIGHTS channel sampling ---

static std::shared_ptr<Skeleton> makeMinimalSkeleton()
{
    auto skeleton = std::make_shared<Skeleton>();
    Joint root;
    root.name = "root";
    root.parentIndex = -1;
    root.inverseBindMatrix = glm::mat4(1.0f);
    root.localBindTransform = glm::mat4(1.0f);
    skeleton->m_joints.push_back(root);
    skeleton->m_rootJoints.push_back(0);
    return skeleton;
}

TEST(MorphTargetPipeline, WeightsChannelSampledDuringPlayback)
{
    SkeletonAnimator animator;
    auto skeleton = makeMinimalSkeleton();
    animator.setSkeleton(skeleton);

    // Create a clip with WEIGHTS channel (2 morph targets)
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "morph_anim";

    AnimationChannel weightsChannel;
    weightsChannel.jointIndex = -1;  // WEIGHTS channels target mesh, not joint
    weightsChannel.targetPath = AnimTargetPath::WEIGHTS;
    weightsChannel.interpolation = AnimInterpolation::LINEAR;
    weightsChannel.timestamps = {0.0f, 1.0f};
    // 2 morph targets per keyframe: [t0_w0, t0_w1, t1_w0, t1_w1]
    weightsChannel.values = {0.0f, 0.0f, 1.0f, 0.5f};

    clip->m_channels.push_back(weightsChannel);
    clip->computeDuration();

    animator.addClip(clip);
    animator.setLooping(false);
    animator.play("morph_anim");

    // Advance to t=0.5 (midpoint)
    animator.update(0.5f);

    const auto& weights = animator.getMorphWeights();
    ASSERT_GE(weights.size(), 2u);
    // At t=0.5, linearly interpolated: w0 = 0.5, w1 = 0.25
    EXPECT_NEAR(weights[0], 0.5f, 0.05f);
    EXPECT_NEAR(weights[1], 0.25f, 0.05f);
}

TEST(MorphTargetPipeline, WeightsChannelStepInterpolation)
{
    SkeletonAnimator animator;
    auto skeleton = makeMinimalSkeleton();
    animator.setSkeleton(skeleton);

    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "step_morph";

    AnimationChannel weightsChannel;
    weightsChannel.jointIndex = -1;
    weightsChannel.targetPath = AnimTargetPath::WEIGHTS;
    weightsChannel.interpolation = AnimInterpolation::STEP;
    weightsChannel.timestamps = {0.0f, 0.5f, 1.0f};
    // 1 morph target: values = [0.0, 1.0, 0.0]
    weightsChannel.values = {0.0f, 1.0f, 0.0f};

    clip->m_channels.push_back(weightsChannel);
    clip->computeDuration();

    animator.addClip(clip);
    animator.setLooping(false);
    animator.play("step_morph");

    // Advance to t=0.3 (before second keyframe)
    animator.update(0.3f);

    const auto& weights = animator.getMorphWeights();
    ASSERT_GE(weights.size(), 1u);
    // STEP: still at keyframe 0 value
    EXPECT_NEAR(weights[0], 0.0f, 0.01f);
}

// At or after the last key a STEP channel holds the LAST key's value, as the
// vec3 sampler does; it used to hold the one before it.
TEST(MorphTargetPipeline, WeightsChannelStepHoldsLastKeyAtTheEnd)
{
    SkeletonAnimator animator;
    auto skeleton = makeMinimalSkeleton();
    animator.setSkeleton(skeleton);

    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "step_morph_end";

    AnimationChannel weightsChannel;
    weightsChannel.jointIndex = -1;
    weightsChannel.targetPath = AnimTargetPath::WEIGHTS;
    weightsChannel.interpolation = AnimInterpolation::STEP;
    weightsChannel.timestamps = {0.0f, 0.5f, 1.0f};
    weightsChannel.values = {0.0f, 1.0f, 0.25f};

    clip->m_channels.push_back(weightsChannel);
    clip->computeDuration();

    animator.addClip(clip);
    animator.setLooping(false);
    animator.play("step_morph_end");

    animator.update(1.0f);

    const auto& weights = animator.getMorphWeights();
    ASSERT_GE(weights.size(), 1u);
    EXPECT_NEAR(weights[0], 0.25f, 0.01f);
}

// --- SceneRenderData morph weight propagation ---

TEST(MorphTargetPipeline, RenderDataDefaultsToNoMorphs)
{
    SceneRenderData::RenderItem item;
    EXPECT_EQ(item.morphWeights, nullptr);
    EXPECT_EQ(item.morphSSBO, 0u);
    EXPECT_EQ(item.morphTargetCount, 0);
    EXPECT_EQ(item.morphVertexCount, 0);
}

// 3D_E-0874 lane 9 — a crossfade blends morph weights as it blends bones.
// Both clips' samples wrote the one weight list and the incoming clip wrote
// last, so a face snapped to the new clip's weights at the start of the fade.
static std::shared_ptr<AnimationClip> makeConstantWeightClip(const std::string& name,
                                                             float weight)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = name;
    AnimationChannel ch;
    ch.jointIndex = -1;
    ch.targetPath = AnimTargetPath::WEIGHTS;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, 1.0f};
    ch.values = {weight, weight};
    clip->m_channels.push_back(ch);
    clip->computeDuration();
    return clip;
}

TEST(MorphTargetPipeline, CrossfadeBlendsMorphWeights)
{
    SkeletonAnimator animator;
    animator.setSkeleton(makeMinimalSkeleton());
    animator.addClip(makeConstantWeightClip("closed", 0.0f));
    animator.addClip(makeConstantWeightClip("open", 1.0f));
    animator.setLooping(true);
    animator.play("closed");
    animator.update(0.1f);
    ASSERT_EQ(animator.getMorphWeights().size(), 1u);
    ASSERT_FLOAT_EQ(animator.getMorphWeights()[0], 0.0f);

    animator.crossfadeTo("open", 1.0f);
    animator.update(0.25f);
    EXPECT_NEAR(animator.getMorphWeights()[0], 0.25f, 1e-5f) << "a quarter through the fade";
    animator.update(0.25f);
    EXPECT_NEAR(animator.getMorphWeights()[0], 0.5f, 1e-5f) << "halfway through the fade";
    animator.update(0.5f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights()[0], 1.0f) << "the fade has ended";
}

// The renderer reads one previous weight per current one, so a clip that brings
// more shapes than were there must lengthen both lists in the same frame.
TEST(MorphTargetPipeline, PreviousWeightsGrowWithTheCurrentOnes)
{
    auto wide = makeConstantWeightClip("wide", 1.0f);
    wide->m_channels[0].values.assign(10, 1.0f);  // five shapes, two keys
    for (const bool fade : {false, true})
    {
        SkeletonAnimator animator;
        animator.setSkeleton(makeMinimalSkeleton());
        animator.addClip(makeConstantWeightClip("narrow", 0.5f));
        animator.addClip(wide);
        animator.play("narrow");
        animator.update(0.1f);
        ASSERT_EQ(animator.getPrevMorphWeights().size(), 1u);

        if (fade)
        {
            animator.crossfadeTo("wide", 1.0f);
        }
        else
        {
            animator.play("wide");
        }
        animator.update(0.1f);
        ASSERT_EQ(animator.getMorphWeights().size(), 5u) << fade;
        ASSERT_EQ(animator.getPrevMorphWeights().size(), 5u) << fade;
        EXPECT_FLOAT_EQ(animator.getPrevMorphWeights()[0], 0.5f) << fade;
        EXPECT_FLOAT_EQ(animator.getPrevMorphWeights()[4], 0.0f) << fade;
    }
}

// 3D_E-1101: a weight an earlier clip drove goes back to rest when the next
// clip does not drive it, as a joint goes back to its bind pose. At rest is what
// the mesh itself says (glTF mesh.weights).
static std::shared_ptr<AnimationClip> makeStillClip(const std::string& name)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = name;
    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::TRANSLATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, 1.0f};
    ch.values.assign(6, 0.0f);
    clip->m_channels.push_back(ch);
    clip->computeDuration();
    return clip;
}

/// An animator with "smile" (one weight held at 1, resting at 0.25), "still",
/// which drives none, and "frown" (held at 0, resting at 0.25).
class MorphRestTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto smile = makeConstantWeightClip("smile", 1.0f);
        auto frown = makeConstantWeightClip("frown", 0.0f);
        smile->m_channels[0].restWeights = {0.25f};
        frown->m_channels[0].restWeights = {0.25f};
        animator.setSkeleton(makeMinimalSkeleton());
        animator.addClip(smile);
        animator.addClip(makeStillClip("still"));
        animator.addClip(frown);
    }

    float weight() const { return animator.getMorphWeights().at(0); }

    SkeletonAnimator animator;
};

TEST_F(MorphRestTest, PlayingAClipWithoutWeightsRestsThem_1101)
{
    animator.playIndex(0);
    animator.update(0.1f);
    ASSERT_FLOAT_EQ(weight(), 1.0f);

    animator.playIndex(1);
    animator.update(0.1f);
    EXPECT_FLOAT_EQ(weight(), 0.25f);

    // From then on the weight belongs to whoever sets it: a face, a script.
    animator.setMorphWeight(0, 0.75f);
    animator.update(0.1f);
    EXPECT_FLOAT_EQ(weight(), 0.75f);
}

TEST_F(MorphRestTest, CrossfadingToAClipWithoutWeightsFadesThemToRest_1101)
{
    animator.playIndex(0);
    animator.update(0.1f);
    animator.crossfadeToIndex(1, 1.0f);
    animator.update(0.5f);
    EXPECT_NEAR(weight(), 0.625f, 1e-5f);
    animator.update(0.5f);
    EXPECT_NEAR(weight(), 0.25f, 1e-5f);
    animator.setMorphWeight(0, 0.75f);
    animator.update(0.1f);
    animator.setMorphWeight(0, 0.75f);
    animator.update(0.1f);
    EXPECT_FLOAT_EQ(weight(), 0.75f);
}

TEST_F(MorphRestTest, CrossfadingFromAClipWithoutWeightsStartsAtRest_1101)
{
    animator.playIndex(1);
    animator.update(0.1f);
    animator.crossfadeToIndex(0, 1.0f);
    animator.update(0.2f);
    EXPECT_NEAR(weight(), 0.4f, 1e-5f);
    animator.update(0.3f);
    EXPECT_NEAR(weight(), 0.625f, 1e-5f);
}

// The pose a second fade starts from stays as it was; it does not creep towards
// the new clip.
TEST_F(MorphRestTest, AnInterruptedCrossfadeFreezesTheWeights_1101)
{
    animator.playIndex(2);
    animator.update(0.1f);
    animator.crossfadeToIndex(0, 1.0f);
    animator.update(0.5f);
    ASSERT_NEAR(weight(), 0.5f, 1e-5f);

    animator.crossfadeToIndex(2, 1.0f);
    animator.update(0.25f);
    EXPECT_NEAR(weight(), 0.375f, 1e-5f);
    animator.update(0.25f);
    EXPECT_NEAR(weight(), 0.25f, 1e-5f);
}

// The key is found by halving (3D_E-1169); every time must still give the
// weight that lies between its two keys.
TEST(MorphTargetPipeline, EveryTimeFallsBetweenItsOwnKeys_1169)
{
    constexpr int KEYS = 101;
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "long";
    AnimationChannel ch;
    ch.jointIndex = -1;
    ch.targetPath = AnimTargetPath::WEIGHTS;
    ch.interpolation = AnimInterpolation::LINEAR;
    const auto valueAt = [](int key) { return static_cast<float>((key * 37) % 11); };
    for (int key = 0; key < KEYS; ++key)
    {
        ch.timestamps.push_back(0.5f + static_cast<float>(key));  // the first key is not at 0
        ch.values.push_back(valueAt(key));
    }
    clip->m_channels.push_back(ch);
    clip->computeDuration();

    SkeletonAnimator animator;
    animator.setSkeleton(makeMinimalSkeleton());
    animator.addClip(clip);
    animator.setLooping(false);
    animator.playIndex(0);
    animator.update(0.25f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights().at(0), valueAt(0)) << "before the first key";
    for (int key = 0; key + 1 < KEYS; ++key)
    {
        animator.setCurrentTime(0.5f + static_cast<float>(key));
        animator.update(0.0f);
        EXPECT_FLOAT_EQ(animator.getMorphWeights().at(0), valueAt(key)) << "on key " << key;
        animator.update(0.25f);
        EXPECT_NEAR(animator.getMorphWeights().at(0),
                    0.75f * valueAt(key) + 0.25f * valueAt(key + 1), 1e-3f) << "after key " << key;
    }
    animator.update(1.0f);
    EXPECT_FLOAT_EQ(animator.getMorphWeights().at(0), valueAt(KEYS - 1)) << "at the end";
}

// A clip of a single key has no length. It is a pose, and is shown (C-393).
TEST(MorphTargetPipeline, ASingleKeyClipShowsItsPose)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "pose";
    AnimationChannel joint;
    joint.jointIndex = 0;
    joint.targetPath = AnimTargetPath::TRANSLATION;
    joint.interpolation = AnimInterpolation::LINEAR;
    joint.timestamps = {0.0f};
    joint.values = {3.0f, 4.0f, 5.0f};
    AnimationChannel weights;
    weights.targetPath = AnimTargetPath::WEIGHTS;
    weights.interpolation = AnimInterpolation::LINEAR;
    weights.timestamps = {0.0f};
    weights.values = {0.5f};
    clip->m_channels = {joint, weights};
    clip->computeDuration();
    ASSERT_FLOAT_EQ(clip->getDuration(), 0.0f);

    for (const bool looping : {true, false})
    {
        SkeletonAnimator animator;
        animator.setSkeleton(makeMinimalSkeleton());
        animator.addClip(clip);
        animator.setLooping(looping);
        animator.playIndex(0);
        animator.update(0.1f);
        EXPECT_EQ(glm::vec3(animator.getJointGlobalTransforms()[0][3]), glm::vec3(3.0f, 4.0f, 5.0f))
            << looping;
        ASSERT_EQ(animator.getMorphWeights().size(), 1u) << looping;
        EXPECT_FLOAT_EQ(animator.getMorphWeights()[0], 0.5f) << looping;
        EXPECT_FLOAT_EQ(animator.getCurrentTime(), 0.0f) << looping;
    }
}
