// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_motion_matching.cpp
/// @brief Unit tests for the motion matching system.

#include "experimental/animation/feature_vector.h"
#include "experimental/animation/kd_tree.h"
#include "experimental/animation/motion_database.h"
#include "experimental/animation/trajectory_predictor.h"
#include "experimental/animation/inertialization.h"
#include "experimental/animation/motion_matcher.h"
#include "experimental/animation/motion_preprocessor.h"
#include "experimental/animation/mirror_generator.h"
#include "animation/skeleton.h"
#include "animation/animation_clip.h"
#include "animation/skeleton_animator.h"

#include <gtest/gtest.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Helper: create a simple 3-joint skeleton (root, leftFoot, rightFoot)
// ---------------------------------------------------------------------------
static std::shared_ptr<Skeleton> createTestSkeleton()
{
    auto skeleton = std::make_shared<Skeleton>();
    skeleton->m_joints.resize(3);

    // Root (hip)
    skeleton->m_joints[0].name = "Hips";
    skeleton->m_joints[0].parentIndex = -1;
    skeleton->m_joints[0].localBindTransform = glm::mat4(1.0f);
    skeleton->m_joints[0].localBindTransform[3] = glm::vec4(0, 1, 0, 1);

    // Left foot
    skeleton->m_joints[1].name = "LeftFoot";
    skeleton->m_joints[1].parentIndex = 0;
    skeleton->m_joints[1].localBindTransform = glm::mat4(1.0f);
    skeleton->m_joints[1].localBindTransform[3] = glm::vec4(-0.2f, -1.0f, 0, 1);

    // Right foot
    skeleton->m_joints[2].name = "RightFoot";
    skeleton->m_joints[2].parentIndex = 0;
    skeleton->m_joints[2].localBindTransform = glm::mat4(1.0f);
    skeleton->m_joints[2].localBindTransform[3] = glm::vec4(0.2f, -1.0f, 0, 1);

    skeleton->m_rootJoints.push_back(0);
    return skeleton;
}

// ---------------------------------------------------------------------------
// Helper: create a simple walking animation clip
// ---------------------------------------------------------------------------
static std::shared_ptr<AnimationClip> createWalkClip(float duration = 2.0f)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Walk";
    clip->m_duration = duration;

    // Root translation channel: moves forward along Z
    AnimationChannel rootTranslation;
    rootTranslation.jointIndex = 0;
    rootTranslation.targetPath = AnimTargetPath::TRANSLATION;
    rootTranslation.interpolation = AnimInterpolation::LINEAR;
    int numKeys = static_cast<int>(duration * 30.0f);
    for (int i = 0; i < numKeys; ++i)
    {
        float t = static_cast<float>(i) / 30.0f;
        rootTranslation.timestamps.push_back(t);
        // X
        rootTranslation.values.push_back(0.0f);
        // Y (slight bounce)
        rootTranslation.values.push_back(1.0f + 0.02f * std::sin(t * 6.28f * 2.0f));
        // Z (forward motion at 1.75 m/s)
        rootTranslation.values.push_back(t * 1.75f);
    }
    clip->m_channels.push_back(std::move(rootTranslation));

    // Left foot channel: oscillates
    AnimationChannel leftFoot;
    leftFoot.jointIndex = 1;
    leftFoot.targetPath = AnimTargetPath::TRANSLATION;
    leftFoot.interpolation = AnimInterpolation::LINEAR;
    for (int i = 0; i < numKeys; ++i)
    {
        float t = static_cast<float>(i) / 30.0f;
        leftFoot.timestamps.push_back(t);
        leftFoot.values.push_back(-0.2f);
        leftFoot.values.push_back(-1.0f + 0.1f * std::max(0.0f, std::sin(t * 6.28f)));
        leftFoot.values.push_back(0.3f * std::sin(t * 6.28f));
    }
    clip->m_channels.push_back(std::move(leftFoot));

    // Right foot channel: opposite phase
    AnimationChannel rightFoot;
    rightFoot.jointIndex = 2;
    rightFoot.targetPath = AnimTargetPath::TRANSLATION;
    rightFoot.interpolation = AnimInterpolation::LINEAR;
    for (int i = 0; i < numKeys; ++i)
    {
        float t = static_cast<float>(i) / 30.0f;
        rightFoot.timestamps.push_back(t);
        rightFoot.values.push_back(0.2f);
        rightFoot.values.push_back(-1.0f + 0.1f * std::max(0.0f, std::sin(t * 6.28f + 3.14f)));
        rightFoot.values.push_back(0.3f * std::sin(t * 6.28f + 3.14f));
    }
    clip->m_channels.push_back(std::move(rightFoot));

    return clip;
}

// ---------------------------------------------------------------------------
// FeatureSchema Tests
// ---------------------------------------------------------------------------

TEST(FeatureSchemaTest, DefaultSchema27Dimensions)
{
    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    EXPECT_EQ(schema.getDimensionCount(), 27);
}

TEST(FeatureSchemaTest, CustomSchema)
{
    FeatureSchema schema;
    schema.addBoneFeature({0, true, false, 1.0f}); // Position only = 3
    schema.addBoneFeature({1, false, true, 1.0f}); // Velocity only = 3
    schema.addTrajectorySample({0.5f, 1.0f, 1.0f}); // Pos + dir = 4
    EXPECT_EQ(schema.getDimensionCount(), 10);
}

TEST(FeatureSchemaTest, EmptySchemaZeroDimensions)
{
    FeatureSchema schema;
    EXPECT_EQ(schema.getDimensionCount(), 0);
}

TEST(FeatureSchemaTest, WeightsMatchDimensions)
{
    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    auto weights = schema.getWeights();
    EXPECT_EQ(static_cast<int>(weights.size()), schema.getDimensionCount());
}

TEST(FeatureSchemaTest, BoneAndTrajectoryFeatureAccessors)
{
    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    EXPECT_EQ(static_cast<int>(schema.getBoneFeatures().size()), 3);
    EXPECT_EQ(static_cast<int>(schema.getTrajectorySamples().size()), 3);
}

// ---------------------------------------------------------------------------
// FeatureExtractor Tests
// ---------------------------------------------------------------------------

TEST(FeatureExtractorTest, ExtractFromPose)
{
    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);

    SkeletonPose pose;
    pose.positions = {
        glm::vec3(0, 1, 0),     // Root/hip
        glm::vec3(-0.2f, 0, 0), // Left foot
        glm::vec3(0.2f, 0, 0)   // Right foot
    };
    pose.velocities = {
        glm::vec3(0, 0, 1.75f), // Hip velocity (forward)
        glm::vec3(0, 0.1f, 0),  // Left foot velocity
        glm::vec3(0, -0.1f, 0)  // Right foot velocity
    };

    glm::vec2 trajPos[3] = {{0, 0.58f}, {0, 1.17f}, {0, 1.75f}};
    glm::vec2 trajDir[3] = {{0, 1}, {0, 1}, {0, 1}};

    std::vector<float> output(27, 0.0f);
    FeatureExtractor::extract(schema, pose, glm::vec3(0, 1, 0), 0.0f,
                              trajPos, trajDir, output.data());

    // Verify output is populated (non-trivial values)
    bool allZero = true;
    for (float v : output)
    {
        if (std::abs(v) > 1e-6f)
        {
            allZero = false;
            break;
        }
    }
    EXPECT_FALSE(allZero);
}

// ---------------------------------------------------------------------------
// FeatureNormalizer Tests
// ---------------------------------------------------------------------------

TEST(FeatureNormalizerTest, ComputeMeanAndStddev)
{
    // 4 frames, 3 features each
    float features[] = {
        1.0f, 2.0f, 3.0f,
        3.0f, 4.0f, 5.0f,
        5.0f, 6.0f, 7.0f,
        7.0f, 8.0f, 9.0f
    };

    FeatureNormalizer normalizer;
    normalizer.compute(features, 4, 3);

    EXPECT_TRUE(normalizer.isReady());
    EXPECT_FLOAT_EQ(normalizer.getMean()[0], 4.0f);
    EXPECT_FLOAT_EQ(normalizer.getMean()[1], 5.0f);
    EXPECT_FLOAT_EQ(normalizer.getMean()[2], 6.0f);
}

TEST(FeatureNormalizerTest, NormalizeAndDenormalize)
{
    float features[] = {1.0f, 5.0f, 2.0f, 6.0f};

    FeatureNormalizer normalizer;
    normalizer.compute(features, 2, 2);

    float query[] = {3.0f, 7.0f};
    float original[] = {3.0f, 7.0f};

    normalizer.normalize(query, 2);
    // After normalization, values should be shifted
    EXPECT_NE(query[0], 3.0f);

    normalizer.denormalize(query, 2);
    // After denormalization, should be back to original
    EXPECT_NEAR(query[0], original[0], 1e-5f);
    EXPECT_NEAR(query[1], original[1], 1e-5f);
}

TEST(FeatureNormalizerTest, ConstantFeatureHandled)
{
    // All values the same — stddev would be 0
    float features[] = {5.0f, 5.0f, 5.0f, 5.0f};

    FeatureNormalizer normalizer;
    normalizer.compute(features, 4, 1);

    // Stddev should be 1.0 (clamped, not zero)
    EXPECT_GT(normalizer.getStddev()[0], 0.0f);
}

// ---------------------------------------------------------------------------
// KDTree Tests
// ---------------------------------------------------------------------------

TEST(KDTreeTest, BuildAndSearch)
{
    // 100 points in 3D
    const int N = 100;
    const int D = 3;
    std::vector<float> data(N * D);
    for (int i = 0; i < N; ++i)
    {
        data[static_cast<size_t>(i * D + 0)] = static_cast<float>(i % 10);
        data[static_cast<size_t>(i * D + 1)] = static_cast<float>(i / 10);
        data[static_cast<size_t>(i * D + 2)] = static_cast<float>(i) * 0.1f;
    }

    KDTree tree;
    tree.build(data.data(), N, D);
    EXPECT_TRUE(tree.isBuilt());
    EXPECT_EQ(tree.getFrameCount(), N);

    // Query for a known point
    float query[] = {3.0f, 4.0f, 4.3f}; // Should be near frame 43
    KDSearchResult result = tree.findNearest(query);
    EXPECT_GE(result.frameIndex, 0);
    EXPECT_LT(result.cost, 1.0f);
}

TEST(KDTreeTest, BruteForceMatchesKDTree)
{
    const int N = 200;
    const int D = 5;
    std::vector<float> data(N * D);
    for (int i = 0; i < N * D; ++i)
    {
        data[static_cast<size_t>(i)] = static_cast<float>(i % 17) * 0.3f;
    }

    KDTree tree;
    tree.build(data.data(), N, D);

    float query[] = {1.2f, 0.9f, 3.6f, 2.1f, 0.3f};

    // Force brute force (small N will already use brute force)
    KDSearchResult bfResult = tree.bruteForceSearch(query);
    KDSearchResult kdResult = tree.findNearest(query);

    EXPECT_EQ(bfResult.frameIndex, kdResult.frameIndex);
    EXPECT_NEAR(bfResult.cost, kdResult.cost, 1e-5f);
}

TEST(KDTreeTest, TagFiltering)
{
    const int N = 50;
    const int D = 2;
    std::vector<float> data(N * D);
    std::vector<uint32_t> tags(N, 0);

    for (int i = 0; i < N; ++i)
    {
        data[static_cast<size_t>(i * D + 0)] = static_cast<float>(i);
        data[static_cast<size_t>(i * D + 1)] = 0.0f;
        tags[static_cast<size_t>(i)] = (i % 2 == 0) ? 0x01 : 0x02;
    }

    KDTree tree;
    tree.build(data.data(), N, D);

    float query[] = {5.0f, 0.0f};

    // Search only tag 0x01 (even frames)
    KDSearchResult result = tree.findNearest(query, 0x01, tags.data());
    EXPECT_GE(result.frameIndex, 0);
    EXPECT_EQ(result.frameIndex % 2, 0); // Should be an even frame
}

TEST(KDTreeTest, EmptyTree)
{
    KDTree tree;
    EXPECT_FALSE(tree.isBuilt());

    float query[] = {1.0f};
    KDSearchResult result = tree.findNearest(query);
    EXPECT_EQ(result.frameIndex, -1);
}

// ---------------------------------------------------------------------------
// TrajectoryPredictor Tests
// ---------------------------------------------------------------------------

TEST(TrajectoryPredictorTest, ZeroInputStaysStill)
{
    TrajectoryPredictor predictor;
    predictor.reset();

    // No input for several frames
    for (int i = 0; i < 60; ++i)
    {
        predictor.update(glm::vec2(0.0f), 0.0f, 0.0f, 1.0f / 60.0f);
    }

    auto vel = predictor.getCurrentVelocity();
    EXPECT_NEAR(vel.x, 0.0f, 0.01f);
    EXPECT_NEAR(vel.y, 0.0f, 0.01f);
}

TEST(TrajectoryPredictorTest, ForwardInputMovesForward)
{
    TrajectoryPredictor predictor;
    predictor.reset();

    // Push forward (positive Y in XZ) at walk speed
    for (int i = 0; i < 120; ++i)
    {
        predictor.update(glm::vec2(0.0f, 1.0f), 1.75f, 0.0f, 1.0f / 60.0f);
    }

    auto vel = predictor.getCurrentVelocity();
    // Should converge toward goal velocity
    EXPECT_GT(glm::length(vel), 1.0f);
}

TEST(TrajectoryPredictorTest, PredictFuturePositions)
{
    TrajectoryPredictor predictor;
    predictor.reset();

    // Steady forward input
    for (int i = 0; i < 60; ++i)
    {
        predictor.update(glm::vec2(0.0f, 1.0f), 2.0f, 0.0f, 1.0f / 60.0f);
    }

    float sampleTimes[] = {0.33f, 0.67f, 1.0f};
    glm::vec2 positions[3];
    glm::vec2 directions[3];
    predictor.predictTrajectory(positions, directions, sampleTimes, 3);

    // Future positions should be ahead of current
    EXPECT_GT(positions[0].y, 0.0f);
    EXPECT_GT(positions[1].y, positions[0].y);
    EXPECT_GT(positions[2].y, positions[1].y);
}

TEST(TrajectoryPredictorTest, SpringConverges)
{
    TrajectoryPredictor predictor;
    predictor.setVelocityHalflife(0.27f);
    predictor.reset();

    // Apply constant input and check convergence
    for (int i = 0; i < 300; ++i)
    {
        predictor.update(glm::vec2(1.0f, 0.0f), 4.0f, 0.0f, 1.0f / 60.0f);
    }

    auto vel = predictor.getCurrentVelocity();
    // Should converge to ~(4.0, 0.0) after 5 seconds at 0.27s halflife
    EXPECT_NEAR(vel.x, 4.0f, 0.1f);
    EXPECT_NEAR(vel.y, 0.0f, 0.1f);
}

// ---------------------------------------------------------------------------
// Inertialization Tests
// ---------------------------------------------------------------------------

TEST(InertializationTest, InitiallyInactive)
{
    Inertialization inert;
    EXPECT_FALSE(inert.isActive());
}

TEST(InertializationTest, StartActivates)
{
    Inertialization inert;

    std::vector<glm::vec3> srcPos = {glm::vec3(1, 0, 0)};
    std::vector<glm::quat> srcRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0, 0, 0)};
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);
    EXPECT_TRUE(inert.isActive());
}

TEST(InertializationTest, StartToleratesShorterDestinationPose)
{
    Inertialization inert;

    std::vector<glm::vec3> srcPos = {glm::vec3(1, 0, 0), glm::vec3(2, 0, 0), glm::vec3(3, 0, 0)};
    std::vector<glm::quat> srcRot(3, glm::quat(1, 0, 0, 0));
    std::vector<glm::vec3> srcVel(3, glm::vec3(0));
    std::vector<glm::vec3> dstPos = {glm::vec3(0, 0, 0)};   // shorter than the source
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);
    EXPECT_TRUE(inert.isActive());
}

TEST(InertializationTest, OffsetDecaysToZero)
{
    Inertialization inert;

    std::vector<glm::vec3> srcPos = {glm::vec3(1, 0, 0)};
    std::vector<glm::quat> srcRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0, 0, 0)};
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);

    // Apply after significant time
    for (int i = 0; i < 100; ++i)
    {
        inert.update(0.01f);
    }

    std::vector<glm::vec3> pos = {glm::vec3(0, 0, 0)};
    std::vector<glm::quat> rot = {glm::quat(1, 0, 0, 0)};
    inert.apply(pos, rot);

    // After 1 second (10× halflife), offset should be negligible
    EXPECT_NEAR(pos[0].x, 0.0f, 0.01f);
}

TEST(InertializationTest, InitialOffsetApplied)
{
    Inertialization inert;

    std::vector<glm::vec3> srcPos = {glm::vec3(2, 0, 0)};
    std::vector<glm::quat> srcRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0, 0, 0)};
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);

    // At t=0, offset should be full (2, 0, 0)
    std::vector<glm::vec3> pos = {glm::vec3(0, 0, 0)};
    std::vector<glm::quat> rot = {glm::quat(1, 0, 0, 0)};
    inert.apply(pos, rot);

    EXPECT_NEAR(pos[0].x, 2.0f, 0.01f);
}

TEST(InertializationTest, ResetClearsState)
{
    Inertialization inert;

    std::vector<glm::vec3> srcPos = {glm::vec3(1, 0, 0)};
    std::vector<glm::quat> srcRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0)};
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel);
    EXPECT_TRUE(inert.isActive());

    inert.reset();
    EXPECT_FALSE(inert.isActive());
}

TEST(InertializationTest, AxisAnglePreservesPiRotation_A5)
{
    // 180° rotation around X — w == 0, sinHalf == 1; angle should be π and axis (1,0,0).
    Inertialization inert;
    const glm::quat piRotX = glm::angleAxis(glm::pi<float>(), glm::vec3(1, 0, 0));

    std::vector<glm::vec3> srcPos = {glm::vec3(0)};
    std::vector<glm::quat> srcRot = {piRotX};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0)};
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);

    std::vector<glm::vec3> pos = {glm::vec3(0)};
    std::vector<glm::quat> rot = {glm::quat(1, 0, 0, 0)};
    inert.apply(pos, rot);

    // At t=0 the offset is full; applying it to dst (identity) should give piRotX.
    EXPECT_NEAR(std::abs(rot[0].x), 1.0f, 1e-3f);
    EXPECT_NEAR(rot[0].w, 0.0f, 1e-3f);
}

TEST(InertializationTest, AxisAngleStableNearIdentity_A5)
{
    // 0.001 rad rotation — w very close to 1, the case where 2*acos(w) loses
    // precision because acos's slope diverges at ±1. With sqrt(1-w²)+atan2 the
    // small angle survives.
    Inertialization inert;
    const float tinyAngle = 0.001f;
    const glm::quat tinyRot = glm::angleAxis(tinyAngle, glm::vec3(0, 1, 0));

    std::vector<glm::vec3> srcPos = {glm::vec3(0)};
    std::vector<glm::quat> srcRot = {tinyRot};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0)};
    std::vector<glm::quat> dstRot = {glm::quat(1, 0, 0, 0)};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);

    std::vector<glm::vec3> pos = {glm::vec3(0)};
    std::vector<glm::quat> rot = {glm::quat(1, 0, 0, 0)};
    inert.apply(pos, rot);

    // Recovered rotation must match input within float epsilon scaled by the angle.
    const glm::quat recovered = rot[0];
    EXPECT_NEAR(recovered.y, tinyRot.y, 1e-5f);
    EXPECT_NEAR(recovered.w, tinyRot.w, 1e-5f);
}

TEST(InertializationTest, AxisAngleZeroForIdenticalRotations_A5)
{
    // Identical src and dst — diff is identity, no rotation offset should accumulate.
    Inertialization inert;
    const glm::quat r = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1, 1, 0)));

    std::vector<glm::vec3> srcPos = {glm::vec3(0)};
    std::vector<glm::quat> srcRot = {r};
    std::vector<glm::vec3> srcVel = {glm::vec3(0)};
    std::vector<glm::vec3> dstPos = {glm::vec3(0)};
    std::vector<glm::quat> dstRot = {r};
    std::vector<glm::vec3> dstVel = {glm::vec3(0)};

    inert.start(srcPos, srcRot, srcVel, dstPos, dstRot, dstVel, 0.1f);

    std::vector<glm::vec3> pos = {glm::vec3(0)};
    std::vector<glm::quat> rot = {r};
    inert.apply(pos, rot);

    // No offset → output is dst unchanged.
    EXPECT_NEAR(rot[0].x, r.x, 1e-6f);
    EXPECT_NEAR(rot[0].y, r.y, 1e-6f);
    EXPECT_NEAR(rot[0].z, r.z, 1e-6f);
    EXPECT_NEAR(rot[0].w, r.w, 1e-6f);
}

// ---------------------------------------------------------------------------
// MotionDatabase Tests
// ---------------------------------------------------------------------------

// Slice 20 Ts20-DU8: createTestSkeleton + createWalkClip + 1-entry clips
// vector + db.build was repeated verbatim across 5 tests. Fixture
// constructs skeleton once in SetUp and exposes buildDb(duration, tags)
// to drive a single-clip MotionDatabase build.
class MotionDatabaseFixtureTest : public ::testing::Test
{
protected:
    std::shared_ptr<Skeleton> skeleton;
    MotionDatabase db;

    void SetUp() override
    {
        skeleton = createTestSkeleton();
    }

    void buildDb(float clipDuration, uint32_t tags = 0)
    {
        auto clip = createWalkClip(clipDuration);
        FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
        std::vector<AnimClipEntry> clips;
        AnimClipEntry entry;
        entry.clip = clip;
        entry.defaultTags = tags;
        clips.push_back(entry);
        db.build(schema, clips, *skeleton, 30.0f);
    }
};

TEST_F(MotionDatabaseFixtureTest, BuildFromClip)
{
    buildDb(1.0f, MotionTags::LOCOMOTION);

    EXPECT_TRUE(db.isBuilt());
    EXPECT_GT(db.getFrameCount(), 0);
    EXPECT_EQ(db.getFeatureCount(), 27);
}

TEST_F(MotionDatabaseFixtureTest, SampleRateGetterReportsBuildRate)
{
    buildDb(1.0f);
    EXPECT_FLOAT_EQ(db.getSampleRate(), 30.0f);
}

TEST_F(MotionDatabaseFixtureTest, NoEntryFramesNeverReturnedWithoutTagMask)
{
    // Clip 0 is marked NO_ENTRY, clip 1 is ordinary. With no tag mask the
    // search must still skip clip 0 (identical features would tie to it).
    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    std::vector<AnimClipEntry> clips;
    AnimClipEntry blocked;
    blocked.clip = createWalkClip(1.0f);
    blocked.defaultTags = MotionTags::NO_ENTRY;
    clips.push_back(blocked);
    AnimClipEntry open;
    open.clip = createWalkClip(1.0f);
    open.defaultTags = 0;
    clips.push_back(open);
    db.build(schema, clips, *skeleton, 30.0f);

    std::vector<float> query(27, 0.0f);
    auto result = db.search(query.data());
    ASSERT_GE(result.frameIndex, 0);
    EXPECT_EQ(result.clipIndex, 1);
}

TEST_F(MotionDatabaseFixtureTest, SearchReturnsValidFrame)
{
    buildDb(2.0f);

    // Search with a zero query
    std::vector<float> query(27, 0.0f);
    auto result = db.search(query.data());

    EXPECT_GE(result.frameIndex, 0);
    EXPECT_EQ(result.clipIndex, 0);
    EXPECT_GE(result.clipTime, 0.0f);
}

TEST_F(MotionDatabaseFixtureTest, FrameInfoConsistency)
{
    buildDb(1.0f, MotionTags::LOCOMOTION);

    for (int i = 0; i < db.getFrameCount(); ++i)
    {
        const auto& info = db.getFrameInfo(i);
        EXPECT_EQ(info.clipIndex, 0);
        EXPECT_GE(info.clipTime, 0.0f);
        EXPECT_EQ(info.tags, MotionTags::LOCOMOTION);
    }
}

TEST_F(MotionDatabaseFixtureTest, PoseDataAvailable)
{
    buildDb(0.5f);

    EXPECT_TRUE(db.isBuilt());
    const auto& pose = db.getPose(0);
    EXPECT_EQ(static_cast<int>(pose.positions.size()), 3);
}

TEST_F(MotionDatabaseFixtureTest, MirroringDoublesFrames)
{
    buildDb(1.0f);

    int originalCount = db.getFrameCount();
    EXPECT_GT(originalCount, 0);

    std::vector<std::pair<int, int>> pairs = {{1, 2}}; // Left/right foot
    db.addMirroredFrames(pairs);

    EXPECT_EQ(db.getFrameCount(), originalCount * 2);
}

// 3D_E-0874 (lane-08 motion_database 247): a clip's mirrored frames follow
// its plain ones and share its clipIndex. The look-ahead from the last plain
// frame must not read the first mirrored frame as its future: that is the
// clip's start, a whole clip's travel behind it.
TEST_F(MotionDatabaseFixtureTest, LookAheadStopsAtTheMirroredFrames_0874)
{
    FeatureSchema schema;
    schema.addTrajectorySample({0.33f, 1.0f, 1.0f});
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createWalkClip(1.0f);
    db.build(schema, clips, *skeleton, 30.0f);
    const int plainCount = db.getFrameCount();
    ASSERT_GT(plainCount, 1);

    db.addMirroredFrames({{1, 2}});
    ASSERT_EQ(db.getFrameCount(), plainCount * 2);
    ASSERT_EQ(db.getFeatureCount(), 4);  // future position XZ, future facing XZ

    // The walk goes straight ahead, so the last mirrored frame's trajectory
    // equals the last plain frame's: both have no future left in their run.
    const float* lastPlain = db.getFeatures(plainCount - 1);
    const float* lastMirrored = db.getFeatures(plainCount * 2 - 1);
    ASSERT_NE(lastPlain, nullptr);
    ASSERT_NE(lastMirrored, nullptr);
    for (int d = 0; d < 4; ++d)
    {
        EXPECT_NEAR(lastPlain[d], lastMirrored[d], 1e-4f) << "feature " << d;
    }
}

// ---------------------------------------------------------------------------
// MirrorGenerator Tests
// ---------------------------------------------------------------------------

TEST(MirrorGeneratorTest, AutoDetectLeftRight)
{
    auto skeleton = createTestSkeleton();
    MirrorConfig config = MirrorGenerator::autoDetect(*skeleton);

    // Should detect LeftFoot <-> RightFoot
    EXPECT_EQ(static_cast<int>(config.bonePairs.size()), 1);
    EXPECT_EQ(config.bonePairs[0].first, 1);
    EXPECT_EQ(config.bonePairs[0].second, 2);
}

// "_L" is a side marker only as a whole word: in "Arm_Lower_L" the "_L" of
// "_Lower" is not one, and swapping it named a bone that does not exist
// (3D_E-0874).
TEST(MirrorGeneratorTest, AutoDetectIgnoresASideLetterInsideAWord)
{
    Skeleton skeleton;
    skeleton.m_joints.resize(3);
    skeleton.m_joints[0].name = "Hips";
    skeleton.m_joints[0].parentIndex = -1;
    skeleton.m_joints[1].name = "Arm_Lower_L";
    skeleton.m_joints[1].parentIndex = 0;
    skeleton.m_joints[2].name = "Arm_Lower_R";
    skeleton.m_joints[2].parentIndex = 0;

    MirrorConfig config = MirrorGenerator::autoDetect(skeleton);

    ASSERT_EQ(config.bonePairs.size(), 1u);
    EXPECT_EQ(config.bonePairs[0].first, 1);
    EXPECT_EQ(config.bonePairs[0].second, 2);
}

TEST(MirrorGeneratorTest, FromNames)
{
    auto skeleton = createTestSkeleton();
    std::vector<std::pair<std::string, std::string>> pairs = {
        {"LeftFoot", "RightFoot"}
    };

    MirrorConfig config = MirrorGenerator::fromNames(*skeleton, pairs);
    EXPECT_EQ(static_cast<int>(config.bonePairs.size()), 1);
}

TEST(MirrorGeneratorTest, NoMirrorForCenterBones)
{
    Skeleton skeleton;
    skeleton.m_joints.resize(1);
    skeleton.m_joints[0].name = "Spine";
    skeleton.m_joints[0].parentIndex = -1;

    MirrorConfig config = MirrorGenerator::autoDetect(skeleton);
    EXPECT_TRUE(config.bonePairs.empty());
}

// ---------------------------------------------------------------------------
// MotionPreprocessor Tests
// ---------------------------------------------------------------------------

TEST(MotionPreprocessorTest, BuildProducesDatabase)
{
    auto skeleton = createTestSkeleton();
    auto clip = createWalkClip(1.0f);

    MotionPreprocessor preprocessor;
    preprocessor.addClip(clip, MotionTags::LOCOMOTION);
    EXPECT_EQ(preprocessor.getClipCount(), 1);

    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    MotionPreprocessConfig config;
    config.sampleRate = 30.0f;

    auto db = preprocessor.build(schema, *skeleton, config);
    ASSERT_NE(db, nullptr);
    EXPECT_TRUE(db->isBuilt());
    EXPECT_GT(db->getFrameCount(), 0);
}

TEST(MotionPreprocessorTest, WithMirroring)
{
    auto skeleton = createTestSkeleton();
    auto clip = createWalkClip(1.0f);

    MotionPreprocessor preprocessor;
    preprocessor.addClip(clip);

    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    MotionPreprocessConfig config;
    config.sampleRate = 30.0f;
    config.enableMirroring = true;
    config.mirrorBonePairs = {{1, 2}};

    auto db = preprocessor.build(schema, *skeleton, config);
    ASSERT_NE(db, nullptr);

    // Should have double the frames
    MotionPreprocessConfig noMirror;
    noMirror.sampleRate = 30.0f;
    MotionPreprocessor pp2;
    pp2.addClip(clip);
    auto dbNoMirror = pp2.build(schema, *skeleton, noMirror);

    EXPECT_EQ(db->getFrameCount(), dbNoMirror->getFrameCount() * 2);
}

TEST(MotionPreprocessorTest, ClearRemovesClips)
{
    MotionPreprocessor preprocessor;
    preprocessor.addClip(createWalkClip());
    preprocessor.addClip(createWalkClip());
    EXPECT_EQ(preprocessor.getClipCount(), 2);

    preprocessor.clear();
    EXPECT_EQ(preprocessor.getClipCount(), 0);
}

// ---------------------------------------------------------------------------
// MotionMatcher Tests
// ---------------------------------------------------------------------------

TEST(MotionMatcherTest, InactiveWithoutDatabase)
{
    MotionMatcher matcher;
    EXPECT_FALSE(matcher.isActive());
}

TEST(MotionMatcherTest, TuningParameters)
{
    MotionMatcher matcher;

    matcher.setSearchInterval(0.05f);
    matcher.setTransitionCost(0.01f);
    matcher.setInertializationHalflife(0.15f);
    matcher.setTrajectoryHalflife(0.3f);
    matcher.setTagMask(MotionTags::LOCOMOTION);

    // Should not crash
    EXPECT_FALSE(matcher.isActive());
}

TEST(MotionMatcherTest, DebugQueryDefaults)
{
    MotionMatcher matcher;
    EXPECT_FLOAT_EQ(matcher.getLastSearchCost(), 0.0f);
    EXPECT_EQ(matcher.getLastMatchFrame(), -1);
    EXPECT_EQ(matcher.getLastMatchClip(), -1);
    EXPECT_EQ(matcher.getFramesSinceTransition(), 0);
}

TEST(MotionMatcherTest, TrajectoryPredictorAccessible)
{
    MotionMatcher matcher;
    auto& predictor = matcher.getTrajectoryPredictor();
    predictor.setVelocityHalflife(0.5f);
    // Should not crash
    auto vel = predictor.getCurrentVelocity();
    EXPECT_FLOAT_EQ(vel.x, 0.0f);
}

// Phase 10.9 A3: query trajectory must be rotated into root-relative space
// before being handed to FeatureExtractor::extract, matching the
// MotionDatabase bake-time convention. Without this rotation, character
// heading would shift the KD-tree search systematically.
TEST(MotionMatcherTest, RotateTrajectoryToRootSpace_A3_ZeroYawIsIdentity)
{
    glm::vec2 positions[2] = {glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f)};
    glm::vec2 directions[2] = {glm::vec2(0.5f, -0.5f), glm::vec2(-1.0f, 0.0f)};

    MotionMatcher::rotateTrajectoryToRootSpace(positions, directions, 2, 0.0f);

    EXPECT_FLOAT_EQ(positions[0].x, 1.0f);
    EXPECT_FLOAT_EQ(positions[0].y, 0.0f);
    EXPECT_FLOAT_EQ(positions[1].x, 0.0f);
    EXPECT_FLOAT_EQ(positions[1].y, 1.0f);
    EXPECT_FLOAT_EQ(directions[0].x, 0.5f);
    EXPECT_FLOAT_EQ(directions[0].y, -0.5f);
    EXPECT_FLOAT_EQ(directions[1].x, -1.0f);
    EXPECT_FLOAT_EQ(directions[1].y, 0.0f);
}

TEST(MotionMatcherTest, RotateTrajectoryToRootSpace_A3_NonZeroYaw)
{
    // Character facing +X (rootRotY = -π/2 in this engine's convention,
    // since forward is initially -Z). Rotation by -rootRotY = +π/2 maps
    // world (1, 0) → model (0, -1) and world (0, 1) → model (1, 0).
    constexpr float halfPi = 1.5707963267948966f;

    glm::vec2 positions[2] = {glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f)};
    glm::vec2 directions[2] = {glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f)};

    MotionMatcher::rotateTrajectoryToRootSpace(positions, directions, 2, -halfPi);

    EXPECT_NEAR(positions[0].x,  0.0f, 1e-6f);
    EXPECT_NEAR(positions[0].y, -1.0f, 1e-6f);
    EXPECT_NEAR(positions[1].x,  1.0f, 1e-6f);
    EXPECT_NEAR(positions[1].y,  0.0f, 1e-6f);
    EXPECT_NEAR(directions[0].x,  0.0f, 1e-6f);
    EXPECT_NEAR(directions[0].y, -1.0f, 1e-6f);
    EXPECT_NEAR(directions[1].x,  1.0f, 1e-6f);
    EXPECT_NEAR(directions[1].y,  0.0f, 1e-6f);
}

TEST(MotionMatcherTest, RotateTrajectoryToRootSpace_A3_RoundTripIdentity)
{
    // Rotating by +yaw then -yaw must round-trip to the original.
    constexpr float yaw = 0.7f;
    glm::vec2 positions[1] = {glm::vec2(0.3f, -1.2f)};
    glm::vec2 directions[1] = {glm::vec2(-0.6f, 0.8f)};
    const glm::vec2 origPos = positions[0];
    const glm::vec2 origDir = directions[0];

    MotionMatcher::rotateTrajectoryToRootSpace(positions, directions, 1,  yaw);
    MotionMatcher::rotateTrajectoryToRootSpace(positions, directions, 1, -yaw);

    EXPECT_NEAR(positions[0].x, origPos.x, 1e-5f);
    EXPECT_NEAR(positions[0].y, origPos.y, 1e-5f);
    EXPECT_NEAR(directions[0].x, origDir.x, 1e-5f);
    EXPECT_NEAR(directions[0].y, origDir.y, 1e-5f);
}

TEST(MotionMatcherTest, RotateTrajectoryToRootSpace_A3_NullArgsTolerated)
{
    // rootRotY = +π/2 → rotation by -π/2 maps (1,0)→(0,1) and (0,1)→(-1,0).
    glm::vec2 positions[1] = {glm::vec2(1.0f, 0.0f)};
    glm::vec2 directions[1] = {glm::vec2(0.0f, 1.0f)};

    // Either nullable side may be omitted (e.g. if a schema has only
    // position weights); the other must still be processed.
    MotionMatcher::rotateTrajectoryToRootSpace(positions, nullptr, 1, 1.5707963f);
    EXPECT_NEAR(positions[0].x, 0.0f, 1e-5f);
    EXPECT_NEAR(positions[0].y, 1.0f, 1e-5f);

    MotionMatcher::rotateTrajectoryToRootSpace(nullptr, directions, 1, 1.5707963f);
    EXPECT_NEAR(directions[0].x, -1.0f, 1e-5f);
    EXPECT_NEAR(directions[0].y,  0.0f, 1e-5f);
}

// ---------------------------------------------------------------------------
// MotionTags Tests
// ---------------------------------------------------------------------------

TEST(MotionTagsTest, TagValues)
{
    EXPECT_EQ(MotionTags::LOCOMOTION, 0x01u);
    EXPECT_EQ(MotionTags::IDLE, 0x02u);
    EXPECT_EQ(MotionTags::TURNING, 0x04u);
    EXPECT_EQ(MotionTags::NO_ENTRY, 0x80u);
}

TEST(MotionTagsTest, TagCombination)
{
    uint32_t tags = MotionTags::LOCOMOTION | MotionTags::TURNING;
    EXPECT_TRUE((tags & MotionTags::LOCOMOTION) != 0);
    EXPECT_TRUE((tags & MotionTags::TURNING) != 0);
    EXPECT_FALSE((tags & MotionTags::IDLE) != 0);
}

// ---------------------------------------------------------------------------
// Integration Tests
// ---------------------------------------------------------------------------

TEST(MotionMatchingIntegration, EndToEndDatabaseBuildAndSearch)
{
    auto skeleton = createTestSkeleton();
    auto walkClip = createWalkClip(2.0f);

    // Build database through preprocessor
    MotionPreprocessor preprocessor;
    preprocessor.addClip(walkClip, MotionTags::LOCOMOTION);

    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    MotionPreprocessConfig config;
    config.sampleRate = 30.0f;
    config.enableMirroring = true;
    config.mirrorBonePairs = {{1, 2}};

    auto db = preprocessor.build(schema, *skeleton, config);
    ASSERT_NE(db, nullptr);
    EXPECT_TRUE(db->isBuilt());

    // Search for a walking pose
    std::vector<float> query(27, 0.0f);
    auto result = db->search(query.data(), MotionTags::LOCOMOTION);
    EXPECT_GE(result.frameIndex, 0);
    EXPECT_EQ(result.clipIndex, 0);

    // Search with no matching tag should still return a result (all frames match)
    auto result2 = db->search(query.data());
    EXPECT_GE(result2.frameIndex, 0);
}

TEST(MotionMatchingIntegration, TrajectoryToDatabaseSearch)
{
    auto skeleton = createTestSkeleton();
    auto clip = createWalkClip(2.0f);

    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    std::vector<AnimClipEntry> clips;
    AnimClipEntry entry;
    entry.clip = clip;
    clips.push_back(entry);

    MotionDatabase db;
    db.build(schema, clips, *skeleton, 30.0f);

    // Simulate trajectory prediction
    TrajectoryPredictor predictor;
    predictor.reset();
    for (int i = 0; i < 60; ++i)
    {
        predictor.update(glm::vec2(0, 1), 1.75f, 0.0f, 1.0f / 60.0f);
    }

    float sampleTimes[] = {0.33f, 0.67f, 1.0f};
    glm::vec2 trajPos[3], trajDir[3];
    predictor.predictTrajectory(trajPos, trajDir, sampleTimes, 3);

    // Build query from a default pose + predicted trajectory
    SkeletonPose pose;
    pose.positions = {glm::vec3(0, 1, 0), glm::vec3(-0.2f, 0, 0), glm::vec3(0.2f, 0, 0)};
    pose.velocities = {glm::vec3(0, 0, 1.75f), glm::vec3(0), glm::vec3(0)};

    std::vector<float> query(27, 0.0f);
    FeatureExtractor::extract(schema, pose, glm::vec3(0, 1, 0), 0.0f,
                              trajPos, trajDir, query.data());

    auto result = db.search(query.data());
    EXPECT_GE(result.frameIndex, 0);
    EXPECT_LT(result.cost, 1e10f);
}

// ---------------------------------------------------------------------------
// Review 2026-12-03 batch 10: motion matching correctness
// ---------------------------------------------------------------------------

// Every frame of this clip is a distinct pose: the root walks along +Z at
// 1.75 m/s and the left foot slides forward relative to it, while the right
// foot holds its bind pose. Left and right differ, so no plain frame matches a
// mirrored one. Every joint has a channel: a joint without one keeps whatever
// clip the animator played before.
static std::shared_ptr<AnimationClip> createRampClip(float duration)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Ramp";
    clip->m_duration = duration;

    AnimationChannel root;
    root.jointIndex = 0;
    root.targetPath = AnimTargetPath::TRANSLATION;
    root.interpolation = AnimInterpolation::LINEAR;
    AnimationChannel left;
    left.jointIndex = 1;
    left.targetPath = AnimTargetPath::TRANSLATION;
    left.interpolation = AnimInterpolation::LINEAR;
    AnimationChannel right;
    right.jointIndex = 2;
    right.targetPath = AnimTargetPath::TRANSLATION;
    right.interpolation = AnimInterpolation::LINEAR;

    const int numKeys = static_cast<int>(duration * 30.0f) + 1;
    for (int i = 0; i < numKeys; ++i)
    {
        const float t = static_cast<float>(i) / 30.0f;
        root.timestamps.push_back(t);
        root.values.insert(root.values.end(), {0.0f, 1.0f, 1.75f * t});
        left.timestamps.push_back(t);
        left.values.insert(left.values.end(), {-0.2f, -1.0f, -0.3f + 0.4f * t});
        right.timestamps.push_back(t);
        right.values.insert(right.values.end(), {0.2f, -1.0f, 0.0f});
    }
    clip->m_channels.push_back(std::move(root));
    clip->m_channels.push_back(std::move(left));
    clip->m_channels.push_back(std::move(right));
    return clip;
}

// The clip's mirror image across X = 0 with joints 1 and 2 swapped: what
// MotionDatabase::addMirroredFrames({{1, 2}}) stores for it. Translation
// channels only.
static std::shared_ptr<AnimationClip> createMirroredClip(const AnimationClip& source)
{
    auto clip = std::make_shared<AnimationClip>(source);
    clip->m_name = source.m_name + "Mirrored";
    for (auto& channel : clip->m_channels)
    {
        EXPECT_EQ(channel.targetPath, AnimTargetPath::TRANSLATION);
        if (channel.jointIndex == 1)
        {
            channel.jointIndex = 2;
        }
        else if (channel.jointIndex == 2)
        {
            channel.jointIndex = 1;
        }
        for (size_t k = 0; k < channel.values.size(); k += 3)
        {
            channel.values[k] = -channel.values[k];
        }
    }
    return clip;
}

// The clip turned about +Y by @a angle: root travel rotated, and the root
// given that heading.
static std::shared_ptr<AnimationClip> createTurnedClip(const AnimationClip& source, float angle)
{
    auto clip = std::make_shared<AnimationClip>(source);
    const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), angle, glm::vec3(0, 1, 0));
    for (auto& channel : clip->m_channels)
    {
        if (channel.jointIndex != 0)
        {
            continue;
        }
        for (size_t k = 0; k < channel.values.size(); k += 3)
        {
            const glm::vec3 p = glm::vec3(turn * glm::vec4(channel.values[k],
                                                           channel.values[k + 1],
                                                           channel.values[k + 2], 1.0f));
            channel.values[k] = p.x;
            channel.values[k + 1] = p.y;
            channel.values[k + 2] = p.z;
        }
    }
    AnimationChannel heading;
    heading.jointIndex = 0;
    heading.targetPath = AnimTargetPath::ROTATION;
    heading.interpolation = AnimInterpolation::LINEAR;
    const glm::quat q = glm::angleAxis(angle, glm::vec3(0, 1, 0));
    for (float t : {0.0f, source.m_duration})
    {
        heading.timestamps.push_back(t);
        heading.values.insert(heading.values.end(), {q.x, q.y, q.z, q.w});
    }
    clip->m_channels.push_back(std::move(heading));
    return clip;
}

static FeatureSchema footPositionSchema()
{
    FeatureSchema schema;
    schema.addBoneFeature({1, true, false, 1.0f});
    schema.addBoneFeature({2, true, false, 1.0f});
    return schema;
}

static std::shared_ptr<MotionDatabase> buildRampDatabase(const Skeleton& skeleton,
                                                         float duration, bool mirrored)
{
    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createRampClip(duration);
    db->build(footPositionSchema(), clips, skeleton, 30.0f);
    if (mirrored)
    {
        db->addMirroredFrames({{1, 2}});
    }
    return db;
}

// Poses the animator at a clip time without advancing it.
static void poseAt(SkeletonAnimator& animator, int clipIndex, float time)
{
    animator.playIndex(clipIndex);
    animator.setCurrentTime(time);
    animator.update(0.0f);
}

static void expectPositionsNear(const std::vector<glm::mat4>& globals,
                                const std::vector<glm::vec3>& expected, float tolerance)
{
    ASSERT_EQ(globals.size(), expected.size());
    for (size_t j = 0; j < expected.size(); ++j)
    {
        EXPECT_NEAR(globals[j][3].x, expected[j].x, tolerance) << "joint " << j;
        EXPECT_NEAR(globals[j][3].y, expected[j].y, tolerance) << "joint " << j;
        EXPECT_NEAR(globals[j][3].z, expected[j].z, tolerance) << "joint " << j;
    }
}

static const glm::vec2 kNoInput(0.0f);

// Joint positions half way between a frame and the next: where playback is
// one 1/60 s update after a 30 Hz frame was matched.
static std::vector<glm::vec3> positionsHalfAFrameOn(const MotionDatabase& db, int frame)
{
    std::vector<glm::vec3> positions = db.getPose(frame).positions;
    const auto& next = db.getPose(frame + 1).positions;
    for (size_t j = 0; j < positions.size(); ++j)
    {
        positions[j] = glm::mix(positions[j], next[j], 0.5f);
    }
    return positions;
}

// C-176: the same walk heading down +Z and turned a quarter about Y must give
// the same trajectory and velocity features, which are root-relative.
TEST_F(MotionDatabaseFixtureTest, FeaturesDoNotDependOnHeading_C176)
{
    FeatureSchema schema;
    schema.addBoneFeature({0, false, true, 1.0f});  // root velocity
    schema.addTrajectorySample({0.33f, 1.0f, 1.0f});
    auto straight = createRampClip(2.0f);
    std::vector<AnimClipEntry> clips(2);
    clips[0].clip = straight;
    clips[1].clip = createTurnedClip(*straight, glm::half_pi<float>());
    db.build(schema, clips, *skeleton, 30.0f);
    const int perClip = db.getFrameCount() / 2;
    ASSERT_EQ(db.getFeatureCount(), 7);

    for (int f : {5, 20})
    {
        const float* a = db.getFeatures(f);
        const float* b = db.getFeatures(f + perClip);
        for (int d = 0; d < 7; ++d)
        {
            EXPECT_NEAR(a[d], b[d], 1e-3f) << "frame " << f << " feature " << d;
        }
    }
}

// C-230: bone positions are taken relative to the root, so moving the whole
// pose leaves them unchanged.
TEST(FeatureExtractorTest, BonePositionsAreRootRelative_C230)
{
    FeatureSchema schema;
    schema.addBoneFeature({1, true, false, 1.0f});
    SkeletonPose here;
    here.positions = {glm::vec3(0, 1, 0), glm::vec3(-0.2f, 0.1f, 0.3f)};
    const glm::vec3 shift(5.0f, 0.0f, -3.0f);
    SkeletonPose there;
    there.positions = {here.positions[0] + shift, here.positions[1] + shift};

    float a[3];
    float b[3];
    FeatureExtractor::extract(schema, here, here.positions[0], 0.0f, nullptr, nullptr, a);
    FeatureExtractor::extract(schema, there, there.positions[0], 0.0f, nullptr, nullptr, b);
    EXPECT_NEAR(a[0], -0.2f, 1e-5f);
    EXPECT_NEAR(a[1], -0.9f, 1e-5f);
    EXPECT_NEAR(a[2], 0.3f, 1e-5f);
    for (int d = 0; d < 3; ++d)
    {
        EXPECT_NEAR(a[d], b[d], 1e-5f) << "feature " << d;
    }
}

// C-457: a bone feature the pose cannot supply still takes its slots (as
// zeros), so the features after it stay where getDimensionCount puts them.
TEST(FeatureExtractorTest, SkippedBoneFeaturesKeepTheirSlots_C457)
{
    FeatureSchema schema;
    schema.addBoneFeature({-1, true, true, 1.0f});  // no bone
    schema.addBoneFeature({7, true, true, 1.0f});   // a bone the pose lacks
    schema.addTrajectorySample({0.5f, 1.0f, 1.0f});
    ASSERT_EQ(schema.getDimensionCount(), 16);

    SkeletonPose pose;
    pose.positions = {glm::vec3(0, 1, 0)};
    pose.velocities = {glm::vec3(0.0f)};
    const glm::vec2 trajPos(1.5f, -2.5f);
    const glm::vec2 trajDir(0.0f, -1.0f);
    std::vector<float> out(16, std::nanf(""));
    FeatureExtractor::extract(schema, pose, pose.positions[0], 0.0f, &trajPos, &trajDir, out.data());

    for (int d = 0; d < 12; ++d)
    {
        EXPECT_EQ(out[static_cast<size_t>(d)], 0.0f) << "slot " << d;
    }
    EXPECT_FLOAT_EQ(out[12], 1.5f);
    EXPECT_FLOAT_EQ(out[13], -2.5f);
    EXPECT_FLOAT_EQ(out[14], 0.0f);
    EXPECT_FLOAT_EQ(out[15], -1.0f);
}

// C-232: a skeleton stored child-before-parent (as a glTF file may be) is
// sampled parent-first, through Skeleton::m_updateOrder.
TEST(MotionDatabaseTest, SamplesJointsParentFirst_C232)
{
    auto skeleton = std::make_shared<Skeleton>();
    skeleton->m_joints.resize(3);
    skeleton->m_joints[0].name = "LeftFoot";
    skeleton->m_joints[0].parentIndex = 1;
    skeleton->m_joints[0].localBindTransform[3] = glm::vec4(-0.2f, -1.0f, 0.0f, 1.0f);
    skeleton->m_joints[1].name = "Hips";
    skeleton->m_joints[1].parentIndex = -1;
    skeleton->m_joints[1].localBindTransform[3] = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
    skeleton->m_joints[2].name = "RightFoot";
    skeleton->m_joints[2].parentIndex = 1;
    skeleton->m_joints[2].localBindTransform[3] = glm::vec4(0.2f, -1.0f, 0.0f, 1.0f);
    skeleton->m_rootJoints = {1};
    skeleton->buildUpdateOrder();

    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Walk";
    clip->m_duration = 1.0f;
    AnimationChannel root;
    root.jointIndex = 1;
    root.targetPath = AnimTargetPath::TRANSLATION;
    root.interpolation = AnimInterpolation::LINEAR;
    root.timestamps = {0.0f, 1.0f};
    root.values = {0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.75f};
    clip->m_channels.push_back(root);

    FeatureSchema schema;
    schema.addBoneFeature({1, false, true, 1.0f});
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = clip;
    MotionDatabase db;
    db.build(schema, clips, *skeleton, 30.0f);
    ASSERT_GT(db.getFrameCount(), 15);

    const auto& pose = db.getPose(15);
    const glm::vec3 hips = pose.positions[1];
    EXPECT_NEAR(hips.z, 1.75f * db.getFrameInfo(15).clipTime, 1e-3f);
    EXPECT_NEAR(pose.positions[0].x, hips.x - 0.2f, 1e-4f);
    EXPECT_NEAR(pose.positions[0].y, hips.y - 1.0f, 1e-4f);
    EXPECT_NEAR(pose.positions[0].z, hips.z, 1e-4f);
}

// C-233: a look-ahead past the clip's end reads the clip's last frame on the
// same mirror side, not the current frame (which would read as standing still).
TEST_F(MotionDatabaseFixtureTest, LookAheadPastClipEndClampsToLastFrame_C233)
{
    FeatureSchema schema;
    schema.addTrajectorySample({1.0f, 1.0f, 0.0f});  // future position only
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createRampClip(2.0f);
    db.build(schema, clips, *skeleton, 30.0f);
    const int plainCount = db.getFrameCount();
    db.addMirroredFrames({{1, 2}});
    ASSERT_EQ(db.getFeatureCount(), 2);

    const int f = plainCount - 11;  // one second ahead is past the end
    const float expectedZ = db.getPose(plainCount - 1).positions[0].z
                          - db.getPose(f).positions[0].z;
    ASSERT_GT(expectedZ, 0.5f);
    for (int frame : {f, f + plainCount})
    {
        std::vector<float> raw(db.getFeatures(frame), db.getFeatures(frame) + 2);
        db.getNormalizer().denormalize(raw.data(), 2);
        EXPECT_NEAR(raw[0], 0.0f, 1e-4f) << "frame " << frame;
        EXPECT_NEAR(raw[1], expectedZ, 1e-3f) << "frame " << frame;
    }
}

// C-458: poses carry each joint's angular velocity, mirrored with the pose.
TEST_F(MotionDatabaseFixtureTest, PosesCarryAngularVelocity_C458)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Turn";
    clip->m_duration = 1.0f;
    AnimationChannel turn;
    turn.jointIndex = 0;
    turn.targetPath = AnimTargetPath::ROTATION;
    turn.interpolation = AnimInterpolation::LINEAR;
    for (int i = 0; i <= 30; ++i)
    {
        const float t = static_cast<float>(i) / 30.0f;
        const glm::quat q = glm::angleAxis(t, glm::vec3(0, 1, 0));  // 1 rad/s
        turn.timestamps.push_back(t);
        turn.values.insert(turn.values.end(), {q.x, q.y, q.z, q.w});
    }
    clip->m_channels.push_back(turn);

    FeatureSchema schema;
    schema.addBoneFeature({0, false, true, 1.0f});
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = clip;
    db.build(schema, clips, *skeleton, 30.0f);
    const int plainCount = db.getFrameCount();

    const auto& pose = db.getPose(10);
    ASSERT_EQ(pose.angularVelocities.size(), 3u);
    for (size_t j = 0; j < 3; ++j)
    {
        EXPECT_NEAR(pose.angularVelocities[j].x, 0.0f, 1e-3f) << "joint " << j;
        EXPECT_NEAR(pose.angularVelocities[j].y, 1.0f, 1e-2f) << "joint " << j;
        EXPECT_NEAR(pose.angularVelocities[j].z, 0.0f, 1e-3f) << "joint " << j;
    }

    db.addMirroredFrames({{1, 2}});
    const auto& mirrored = db.getPose(10 + plainCount);
    ASSERT_EQ(mirrored.angularVelocities.size(), 3u);
    EXPECT_NEAR(mirrored.angularVelocities[0].y, -1.0f, 1e-2f);
}

// C-458: the rotation offset decays with the difference in angular velocity,
// so a source that was turning carries the turn on into the blend.
TEST(InertializationTest, AngularVelocityOffsetDecays_C458)
{
    SkeletonPose src;
    src.positions = {glm::vec3(0.0f)};
    src.rotations = {glm::quat(1, 0, 0, 0)};
    src.velocities = {glm::vec3(0.0f)};
    src.angularVelocities = {glm::vec3(0.0f, 2.0f, 0.0f)};
    SkeletonPose dst = src;
    dst.angularVelocities = {glm::vec3(0.0f)};

    Inertialization inert;
    inert.start(src, dst, 0.1f);
    inert.update(0.05f);
    std::vector<glm::vec3> pos = {glm::vec3(0.0f)};
    std::vector<glm::quat> rot = {glm::quat(1, 0, 0, 0)};
    inert.apply(pos, rot);

    // Critically damped from zero offset at 2 rad/s: x(t) = e^(-yt) * v * t
    // with y = 2 ln 2 / halflife, about 0.05 rad after half a halflife.
    EXPECT_NEAR(glm::angle(rot[0]), 0.05f, 0.005f);
    EXPECT_GT(rot[0].y, 0.0f);
}

// C-178/C-720: the query's pose is the joints' model-space transforms, as the
// database stores, not the skinning matrices (transform times inverse bind),
// which differ whenever the bind pose is not the identity.
TEST(MotionMatcherTest, QueryUsesJointTransformsNotSkinningMatrices_C178)
{
    auto skeleton = createTestSkeleton();
    const glm::mat4 rootBind = glm::rotate(
        glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0)),
        glm::half_pi<float>(), glm::vec3(0, 1, 0));
    skeleton->m_joints[0].localBindTransform = rootBind;
    skeleton->m_joints[0].inverseBindMatrix = glm::inverse(rootBind);
    for (size_t j = 1; j < 3; ++j)
    {
        skeleton->m_joints[j].inverseBindMatrix =
            glm::inverse(rootBind * skeleton->m_joints[j].localBindTransform);
    }
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    poseAt(animator, 0, 1.0f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    EXPECT_NEAR(matcher.getLastMatchClipTime(), 1.0f, 0.5f / 30.0f);
}

// C-177/C-719: a transition plays the matched clip from the matched time.
TEST(MotionMatcherTest, TransitionSeeksAnimatorToMatchedTime_C177)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    poseAt(animator, 0, 1.0f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_NEAR(matcher.getLastMatchClipTime(), 1.0f, 0.5f / 30.0f);
    EXPECT_EQ(animator.getActiveClipIndex(), 0);
    EXPECT_NEAR(animator.getCurrentTime(), matcher.getLastMatchClipTime(), 1e-5f);
}

// C-177/C-719: a mirrored match plays its clip mirrored.
TEST(MotionMatcherTest, MirroredMatchPlaysMirrored_C177)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, true);
    auto ramp = createRampClip(2.0f);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(ramp);
    animator.addClip(createMirroredClip(*ramp));
    poseAt(animator, 1, 1.0f);  // the ramp's mirror image, which only a mirrored frame matches

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    const int frame = matcher.getCurrentFrame();
    ASSERT_GE(frame, 0);
    ASSERT_TRUE(db->getFrameInfo(frame).mirrored);
    EXPECT_EQ(animator.getActiveClipIndex(), 0);  // the database's clip, played mirrored

    animator.update(0.0f);
    matcher.applyPoseCorrections();
    expectPositionsNear(animator.getJointGlobalTransforms(), db->getPose(frame).positions, 1e-3f);
}

// C-179: at the moment of a transition the shown pose is still the source
// pose; the offset to the destination decays from there.
TEST(MotionMatcherTest, TransitionIsInertialized_C179)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    poseAt(animator, 0, 0.3f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.setSearchInterval(1.0f / 60.0f);  // search every frame
    matcher.setInertializationHalflife(100.0f);  // offsets barely decay over a frame
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    const int srcFrame = matcher.getCurrentFrame();
    ASSERT_GE(srcFrame, 0);

    poseAt(animator, 0, 1.5f);  // the character is now far from the tracked frame
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_GT(std::abs(matcher.getCurrentFrame() - srcFrame), 10);
    ASSERT_TRUE(matcher.getInertialization().isActive());

    animator.update(0.0f);
    matcher.applyPoseCorrections();
    expectPositionsNear(animator.getJointGlobalTransforms(), positionsHalfAFrameOn(*db, srcFrame), 1e-3f);
}

// C-234: a match much better than the current frame is taken at once, even
// when its own cost is above the threshold.
TEST(MotionMatcherTest, TransitionsWhenMatchBeatsCurrentFrame_C234)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    auto ramp = createRampClip(2.0f);
    auto shifted = std::make_shared<AnimationClip>(*ramp);  // right foot 0.3 m further out
    AnimationChannel right;
    right.jointIndex = 2;
    right.targetPath = AnimTargetPath::TRANSLATION;
    right.interpolation = AnimInterpolation::LINEAR;
    right.timestamps = {0.0f, 2.0f};
    right.values = {0.5f, -1.0f, 0.0f, 0.5f, -1.0f, 0.0f};
    shifted->m_channels.push_back(right);

    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(ramp);
    animator.addClip(shifted);
    poseAt(animator, 0, 0.3f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);

    poseAt(animator, 1, 1.5f);
    matcher.update(kNoInput, 0.0f, 0.0f, 0.1f);
    ASSERT_GT(matcher.getLastSearchCost(), 0.02f);  // above the threshold itself
    EXPECT_EQ(matcher.getFramesSinceTransition(), 0);
    EXPECT_EQ(matcher.getCurrentFrame(), matcher.getLastMatchFrame());
}

// C-463: with nothing better to switch to, the forced re-evaluation waits one
// second, however many frames that is.
TEST(MotionMatcherTest, ForcedReevaluationWaitsOneSecondAtAnyFrameRate_C463)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 3.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(3.0f));
    poseAt(animator, 0, 0.5f);

    const float dt = 1.0f / 144.0f;
    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, dt);
    ASSERT_EQ(matcher.getFramesSinceTransition(), 0);

    for (int i = 0; i < 72; ++i)  // half a second
    {
        animator.update(dt);
        matcher.update(kNoInput, 0.0f, 0.0f, dt);
    }
    EXPECT_EQ(matcher.getFramesSinceTransition(), 72);

    for (int i = 0; i < 101; ++i)  // to 1.2 s
    {
        animator.update(dt);
        matcher.update(kNoInput, 0.0f, 0.0f, dt);
    }
    EXPECT_LT(matcher.getFramesSinceTransition(), 173);
}

// C-464: playback running past a clip's last plain frame must not step onto
// the clip's mirrored copy, which follows it in storage.
TEST(MotionMatcherTest, FrameAdvanceStaysOnItsMirrorSide_C464)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 1.0f, true);
    const int plainCount = db->getFrameCount() / 2;
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(1.0f));
    poseAt(animator, 0, db->getFrameInfo(plainCount - 1).clipTime);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_EQ(matcher.getCurrentFrame(), plainCount - 1);

    matcher.update(kNoInput, 0.0f, 0.0f, 0.1f);
    EXPECT_FALSE(db->getFrameInfo(matcher.getCurrentFrame()).mirrored);
}

// Review F1: a paused or finished animator does not recompute its pose, so a
// second applyPoseCorrections() must leave the corrected pose as it is,
// not mirror it back or add the offset again.
TEST(MotionMatcherTest, MirrorAppliedOncePerAnimatorPose_F1)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, true);
    auto ramp = createRampClip(2.0f);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(ramp);
    animator.addClip(createMirroredClip(*ramp));
    poseAt(animator, 1, 1.0f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    const int frame = matcher.getCurrentFrame();
    ASSERT_TRUE(db->getFrameInfo(frame).mirrored);
    animator.update(0.0f);
    matcher.applyPoseCorrections();

    animator.setPaused(true);
    animator.update(1.0f / 60.0f);  // paused: the pose is not recomputed
    matcher.applyPoseCorrections();
    expectPositionsNear(animator.getJointGlobalTransforms(), db->getPose(frame).positions, 1e-3f);
}

TEST(MotionMatcherTest, OffsetAppliedOncePerAnimatorPose_F1)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    poseAt(animator, 0, 0.3f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.setSearchInterval(1.0f / 60.0f);
    matcher.setInertializationHalflife(100.0f);  // offsets barely decay over a frame
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    const int srcFrame = matcher.getCurrentFrame();
    poseAt(animator, 0, 1.5f);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_TRUE(matcher.getInertialization().isActive());

    animator.update(0.0f);
    matcher.applyPoseCorrections();
    matcher.applyPoseCorrections();  // no new animator pose in between
    expectPositionsNear(animator.getJointGlobalTransforms(), positionsHalfAFrameOn(*db, srcFrame), 1e-3f);
}

// Review F2: a transition while the last one is still blending starts from
// the pose on screen (blend offset included), so the shown pose does not jump.
TEST(MotionMatcherTest, TransitionDuringBlendKeepsShownPose_F2)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    poseAt(animator, 0, 0.3f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.setSearchInterval(1.0f / 60.0f);  // search every frame
    matcher.setInertializationHalflife(100.0f);  // offsets barely decay over a frame
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    poseAt(animator, 0, 1.5f);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_TRUE(matcher.getInertialization().isActive());
    animator.update(0.0f);
    matcher.applyPoseCorrections();
    const std::vector<glm::mat4> shown = animator.getJointGlobalTransforms();

    poseAt(animator, 0, 0.9f);  // a second transition, one frame into the blend
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_EQ(matcher.getFramesSinceTransition(), 0);
    animator.update(0.0f);
    matcher.applyPoseCorrections();

    // One frame of decay and travel moves a joint a few centimetres; dropping
    // the blend would jump it about 2 m.
    std::vector<glm::vec3> before;
    for (const auto& g : shown)
    {
        before.push_back(glm::vec3(g[3]));
    }
    expectPositionsNear(animator.getJointGlobalTransforms(), before, 0.15f);
}

// Review Q-B: a joint transform with scale still yields a unit rotation in
// the database's poses (quat_cast of a scaled matrix does not).
TEST(MotionDatabaseTest, PoseRotationsIgnoreJointScale_QB)
{
    auto skeleton = createTestSkeleton();
    auto clip = createRampClip(1.0f);
    AnimationChannel scale;
    scale.jointIndex = 0;
    scale.targetPath = AnimTargetPath::SCALE;
    scale.interpolation = AnimInterpolation::LINEAR;
    scale.timestamps = {0.0f, 1.0f};
    scale.values = {2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f};
    clip->m_channels.push_back(scale);

    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = clip;
    MotionDatabase db;
    db.build(footPositionSchema(), clips, *skeleton, 30.0f);
    ASSERT_TRUE(db.isBuilt());

    const auto& pose = db.getPose(5);
    for (size_t j = 0; j < pose.rotations.size(); ++j)
    {
        EXPECT_NEAR(pose.rotations[j].w, 1.0f, 1e-4f) << "joint " << j;
        EXPECT_NEAR(glm::length(pose.rotations[j]), 1.0f, 1e-4f) << "joint " << j;
    }
}

// Review 2 #1: a joint with a negative scale (a reflection) keeps it through
// applyPoseCorrections(); rebuilt with positive scale it would flip.
TEST(MotionMatcherTest, CorrectionsKeepANegativelyScaledJoint)
{
    auto skeleton = createTestSkeleton();
    auto ramp = createRampClip(2.0f);
    AnimationChannel flip;
    flip.jointIndex = 2;
    flip.targetPath = AnimTargetPath::SCALE;
    flip.interpolation = AnimInterpolation::LINEAR;
    flip.timestamps = {0.0f, 2.0f};
    flip.values = {-1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f};
    ramp->m_channels.push_back(flip);

    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = ramp;
    db->build(footPositionSchema(), clips, *skeleton, 30.0f);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(ramp);
    poseAt(animator, 0, 0.3f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.setSearchInterval(1.0f / 60.0f);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    poseAt(animator, 0, 1.5f);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_TRUE(matcher.getInertialization().isActive());
    animator.update(0.0f);
    matcher.applyPoseCorrections();

    const glm::mat3 foot(animator.getJointGlobalTransforms()[2]);
    EXPECT_LT(glm::determinant(foot), 0.0f);
    EXPECT_NEAR(foot[0].x, -1.0f, 1e-3f);
}

// Review 2 #2: with real frame times, the blend's clock starts at the source
// pose's instant, so the first pose shown after a transition is one frame on
// (offset decayed by one frame) and moves on by one frame of travel.
TEST(MotionMatcherTest, BlendClockStartsAtTheSourceInstant)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 3.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(3.0f));
    poseAt(animator, 0, 0.5f);

    const float dt = 1.0f / 60.0f;
    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, dt);
    animator.update(dt);
    matcher.applyPoseCorrections();
    glm::vec3 lastRoot(animator.getJointGlobalTransforms()[0][3]);

    bool transitioned = false;
    for (int i = 0; i < 90 && !transitioned; ++i)  // the forced re-search comes after 1 s
    {
        matcher.update(kNoInput, 0.0f, 0.0f, dt);
        transitioned = matcher.getFramesSinceTransition() == 0;
        animator.update(dt);
        matcher.applyPoseCorrections();
        const glm::vec3 root(animator.getJointGlobalTransforms()[0][3]);
        if (transitioned)
        {
            EXPECT_NEAR(matcher.getInertialization().getElapsedTime(), dt, 1e-6f);
            EXPECT_NEAR(root.z - lastRoot.z, 1.75f * dt, 0.01f);
        }
        lastRoot = root;
    }
    ASSERT_TRUE(transitioned);
}

// Review 2 #4: setting the same animator again must not let a pose already
// corrected be corrected twice.
TEST(MotionMatcherTest, SettingTheSameAnimatorKeepsTheCorrection)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, true);
    auto ramp = createRampClip(2.0f);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(ramp);
    animator.addClip(createMirroredClip(*ramp));
    poseAt(animator, 1, 1.0f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    const int frame = matcher.getCurrentFrame();
    ASSERT_TRUE(db->getFrameInfo(frame).mirrored);
    animator.update(0.0f);
    matcher.applyPoseCorrections();

    matcher.setAnimator(&animator);
    matcher.applyPoseCorrections();
    expectPositionsNear(animator.getJointGlobalTransforms(), db->getPose(frame).positions, 1e-3f);
}

// Review 2 #5: the velocities apply() adds are the rate at which the offsets
// it adds change, sign included.
TEST(InertializationTest, OffsetVelocityIsTheOffsetsRateOfChange)
{
    SkeletonPose src;
    src.positions = {glm::vec3(1.0f, 0.0f, 0.0f)};
    src.rotations = {glm::angleAxis(0.5f, glm::vec3(0, 1, 0))};
    src.velocities = {glm::vec3(0.0f, 0.0f, 2.0f)};
    src.angularVelocities = {glm::vec3(0.0f, 0.0f, 0.0f)};
    SkeletonPose dst;
    dst.positions = {glm::vec3(0.0f)};
    dst.rotations = {glm::quat(1, 0, 0, 0)};
    dst.velocities = {glm::vec3(0.0f)};
    dst.angularVelocities = {glm::vec3(0.0f, 1.0f, 0.0f)};

    Inertialization inert;
    inert.start(src, dst, 0.1f);
    const auto shownAt = [&inert](SkeletonPose pose) { inert.apply(pose); return pose; };
    const SkeletonPose zero = dst;  // pose the offsets are added to, at rest

    const float h = 1e-3f;
    for (float t : {0.05f, 0.2f, 0.4f})  // inside the active window (5 halflives)
    {
        inert.update(t - h - inert.getElapsedTime());
        const SkeletonPose before = shownAt(zero);
        inert.update(h);
        const SkeletonPose now = shownAt(zero);
        inert.update(h);
        const SkeletonPose later = shownAt(zero);
        for (int axis = 0; axis < 3; ++axis)
        {
            const float rate = (later.positions[0][axis] - before.positions[0][axis]) / (2.0f * h);
            EXPECT_NEAR(now.velocities[0][axis], rate, 0.05f * std::abs(rate) + 0.02f)
                << "t " << t << " axis " << axis;
        }
        // Rotation offset about +Y: its rate adds to the destination's 1 rad/s.
        const float angleBefore = 2.0f * std::atan2(before.rotations[0].y, before.rotations[0].w);
        const float angleLater = 2.0f * std::atan2(later.rotations[0].y, later.rotations[0].w);
        const float angularRate = (angleLater - angleBefore) / (2.0f * h);
        EXPECT_NEAR(now.angularVelocities[0].y - 1.0f, angularRate, 0.05f * std::abs(angularRate) + 0.02f)
            << "t " << t;
    }
}
