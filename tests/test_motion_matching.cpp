// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_motion_matching.cpp
/// @brief Unit tests for the motion matching system.

#include "animation/feature_vector.h"
#include "animation/kd_tree.h"
#include "animation/motion_database.h"
#include "animation/motion_database_cache.h"
#include "animation/trajectory_predictor.h"
#include "animation/inertialization.h"
#include "animation/motion_matcher.h"
#include "animation/motion_preprocessor.h"
#include "animation/mirror_generator.h"
#include "animation/skeleton.h"
#include "animation/animation_clip.h"
#include "animation/skeleton_animator.h"

#include "animation/ik_component.h"
#include "core/logger.h"
#include "scene/entity.h"

#include "alloc_counter.h"
#include "perf_bench_helpers.h"

#include <gtest/gtest.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <random>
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

    const std::vector<float> expected = {
        -0.2f, -1.0f, 0.0f,   // left foot, from the root
        0.0f, 0.1f, 0.0f,     // its velocity
        0.2f, -1.0f, 0.0f,    // right foot
        0.0f, -0.1f, 0.0f,
        0.0f, 0.0f, 1.75f,    // hip velocity
        0.0f, 0.58f, 0.0f, 1.0f,  // each look-ahead: position, then direction
        0.0f, 1.17f, 0.0f, 1.0f,
        0.0f, 1.75f, 0.0f, 1.0f};
    ASSERT_EQ(output.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_NEAR(output[i], expected[i], 1e-5f) << "slot " << i;
    }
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
    for (int d = 0; d < 3; ++d)
    {
        EXPECT_FLOAT_EQ(normalizer.getStddev()[static_cast<size_t>(d)], std::sqrt(5.0f));
    }
}

TEST(FeatureNormalizerTest, NormalizeAndDenormalize)
{
    float features[] = {1.0f, 5.0f, 2.0f, 6.0f};

    FeatureNormalizer normalizer;
    normalizer.compute(features, 2, 2);

    float query[] = {3.0f, 7.0f};
    float original[] = {3.0f, 7.0f};

    normalizer.normalize(query, 2);
    // Means 1.5 and 5.5, and both stray half a unit from them.
    EXPECT_FLOAT_EQ(query[0], 3.0f);
    EXPECT_FLOAT_EQ(query[1], 3.0f);

    normalizer.denormalize(query, 2);
    // After denormalization, should be back to original
    EXPECT_NEAR(query[0], original[0], 1e-5f);
    EXPECT_NEAR(query[1], original[1], 1e-5f);
}

TEST(FeatureNormalizerTest, ConstantFeatureHandled)
{
    // The first never changes, the second only by rounding, the third by enough.
    float features[] = {5.0f, 1.00001f, 1.0f,
                        5.0f, 0.99999f, 1.2f,
                        5.0f, 1.00001f, 1.0f,
                        5.0f, 0.99999f, 1.2f};

    FeatureNormalizer normalizer;
    normalizer.compute(features, 4, 3);

    EXPECT_FLOAT_EQ(normalizer.getStddev()[0], FeatureNormalizer::MIN_SPREAD);
    EXPECT_FLOAT_EQ(normalizer.getStddev()[1], FeatureNormalizer::MIN_SPREAD);
    EXPECT_NEAR(normalizer.getStddev()[2], 0.1f, 1e-6f);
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
    constexpr int FRAMES = 4 * KDTree::MIN_FRAMES_FOR_TREE;  // below it, both are the scan
    constexpr int DIMS = 5;
    constexpr int QUERIES = 40;
    std::vector<float> data(static_cast<size_t>((FRAMES + QUERIES) * DIMS));
    uint32_t seed = 11u;
    for (float& v : data)
    {
        seed = seed * 1664525u + 1013904223u;
        v = static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
    }

    KDTree tree;
    tree.build(data.data(), FRAMES, DIMS);

    // Points of their own, near the edges of boxes as often as not: the nearest
    // frame is then in a box the search does not look into first.
    for (int q = 0; q < QUERIES; ++q)
    {
        SCOPED_TRACE(q);
        const float* query = &data[static_cast<size_t>((FRAMES + q) * DIMS)];
        const KDSearchResult scanned = tree.bruteForceSearch(query);
        const KDSearchResult walked = tree.findNearest(query);

        EXPECT_EQ(scanned.frameIndex, walked.frameIndex);
        EXPECT_NEAR(scanned.cost, walked.cost, 1e-5f);
        EXPECT_LT(walked.distanceEvaluations, FRAMES) << "the tree was not used";
    }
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

// A route's end is steered by where it would stop.
TEST(TrajectoryPredictorTest, ItStopsWhereItSaysItWill)
{
    for (const float dt : {0.25f, 1.0f / 20.0f, 1.0f / 144.0f})  // from the engine's longest frame
    {
        TrajectoryPredictor predictor;
        for (float t = 0.0f; t < 0.3f; t += dt)  // still speeding up
        {
            predictor.update(glm::vec2(0.6f, 0.8f), 20.0f, 0.0f, dt);
        }
        const glm::vec2 foretold = predictor.getCurrentPosition() + predictor.getStoppingTravel();
        for (float t = 0.0f; t < 4.0f; t += dt)
        {
            predictor.update(glm::vec2(0.0f), 0.0f, 0.0f, dt);
        }
        EXPECT_LT(glm::distance(predictor.getCurrentPosition(), foretold), 1e-3f) << dt;
    }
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

// The last of it must not vanish in one frame.
TEST(InertializationTest, TheBlendEndsWithoutAJolt)
{
    SkeletonPose from;
    from.positions = {glm::vec3(1.0f, 0.0f, 0.0f)};
    from.rotations = {glm::angleAxis(1.0f, glm::vec3(0.0f, 1.0f, 0.0f))};
    from.velocities = {glm::vec3(0.0f)};
    SkeletonPose to = from;
    to.positions = {glm::vec3(0.0f)};
    to.rotations = {glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
    Inertialization blend;
    blend.start(from, to, 0.1f);
    float left = 1.0f;
    float turnLeft = 1.0f;
    int frames = 0;
    while (blend.isActive())
    {
        ASSERT_LT(++frames, 120) << "it never ends";
        blend.update(1.0f / 60.0f);
        SkeletonPose shown = to;
        blend.apply(shown);
        const float turn = glm::length(Inertialization::toRotationVector(shown.rotations[0]));
        EXPECT_LE(shown.positions[0].x, left);
        EXPECT_LE(left - shown.positions[0].x, 0.2f);
        if (!blend.isActive())
        {
            EXPECT_LT(left, 1e-3f) << "this much was dropped in the last frame";
            EXPECT_LT(turnLeft, 1e-3f);
        }
        left = shown.positions[0].x;
        turnLeft = turn;
    }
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

namespace
{

/// The joints of a standing figure, named @a names: the trunk's four, then the
/// left arm, right arm, left leg and right leg, three each, then a finger on
/// each hand.
Skeleton makeNamedFigure(const std::array<std::string, 18>& names)
{
    const std::array<int, 18> parents = {-1, 0, 1, 2, 2, 4, 5, 2, 7, 8, 0, 10, 11, 0, 13, 14, 6, 9};
    const std::array<glm::vec3, 18> places = {{
        {0, 1, 0}, {0, 1.2f, 0}, {0, 1.4f, 0}, {0, 1.6f, 0},
        {0.2f, 1.4f, 0}, {0.45f, 1.4f, 0}, {0.7f, 1.4f, 0},
        {-0.2f, 1.4f, 0}, {-0.45f, 1.4f, 0}, {-0.7f, 1.4f, 0},
        {0.1f, 0.9f, 0}, {0.1f, 0.5f, 0}, {0.1f, 0.1f, 0},
        {-0.1f, 0.9f, 0}, {-0.1f, 0.5f, 0}, {-0.1f, 0.1f, 0},
        {0.8f, 1.4f, 0}, {-0.8f, 1.4f, 0}}};
    Skeleton skeleton;
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        Joint joint;
        joint.name = names[i];
        joint.parentIndex = parents[i];
        const glm::vec3 above =
            parents[i] >= 0 ? places[static_cast<std::size_t>(parents[i])] : glm::vec3(0.0f);
        joint.localBindTransform = glm::translate(glm::mat4(1.0f), places[i] - above);
        joint.inverseBindMatrix = glm::translate(glm::mat4(1.0f), -places[i]);
        skeleton.m_joints.push_back(joint);
    }
    skeleton.m_rootJoints = {0};
    skeleton.buildUpdateOrder();
    return skeleton;
}

} // namespace

// 3D_E-1487: every way of naming a side that makes a humanoid pairs its limbs.
TEST(MirrorGeneratorTest, EveryNamingStylePairsLeftWithRight_1487)
{
    const std::array<std::string, 18> styles[] = {
        {"pelvis", "spine_01", "spine_02", "head", "upperarm_l", "lowerarm_l", "hand_l",
         "upperarm_r", "lowerarm_r", "hand_r", "thigh_l", "calf_l", "foot_l", "thigh_r", "calf_r",
         "foot_r", "index_01_l", "index_01_r"},
        {"hips", "spine", "chest", "head", "upper_arm.L", "forearm.L", "hand.L", "upper_arm.R",
         "forearm.R", "hand.R", "thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R",
         "thumb.L", "thumb.R"},
        {"Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Head", "Bip01 L UpperArm",
         "Bip01 L Forearm", "Bip01 L Hand", "Bip01 R UpperArm", "Bip01 R Forearm", "Bip01 R Hand",
         "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 R Thigh", "Bip01 R Calf",
         "Bip01 R Foot", "Bip01 L Finger0", "Bip01 R Finger0"},
        {"mixamorig:Hips", "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Head",
         "mixamorig:LeftArm", "mixamorig:LeftForeArm", "mixamorig:LeftHand", "mixamorig:RightArm",
         "mixamorig:RightForeArm", "mixamorig:RightHand", "mixamorig:LeftUpLeg",
         "mixamorig:LeftLeg", "mixamorig:LeftFoot", "mixamorig:RightUpLeg", "mixamorig:RightLeg",
         "mixamorig:RightFoot", "mixamorig:LeftHandThumb1", "mixamorig:RightHandThumb1"},
        // Numbered through the file: the left upper arm shares its number with
        // no joint of its own kind.
        {"torso_1", "torso_2", "torso_3", "head_4", "arm_L_5", "arm_L_6", "arm_L_7", "arm_R_6",
         "arm_R_7", "arm_R_8", "leg_L_1", "leg_L_2", "leg_L_3", "leg_R_2", "leg_R_3", "leg_R_4",
         "finger_L_1", "finger_R_1"},
    };
    const std::vector<std::pair<int, int>> expected = {
        {4, 7}, {5, 8}, {6, 9}, {10, 13}, {11, 14}, {12, 15}, {16, 17}};
    for (const auto& names : styles)
    {
        std::vector<std::pair<int, int>> pairs =
            MirrorGenerator::autoDetect(makeNamedFigure(names)).bonePairs;
        std::sort(pairs.begin(), pairs.end());
        EXPECT_EQ(pairs, expected) << names[4];
    }
}

// 3D_E-1487: a name's pair must hang from the mirror of its own limb.
TEST(MirrorGeneratorTest, NamesOnTheSameLimbAreNoPair_1487)
{
    const Skeleton skeleton = makeNamedFigure(
        {"hips", "spine", "chest", "head", "upper_arm.L", "forearm.L", "hand.L", "upper_arm.R",
         "forearm.R", "hand.R", "thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R",
         "strap.L", "belt"});
    Skeleton strapped = skeleton;
    strapped.m_joints[17].name = "strap.R";
    strapped.m_joints[17].parentIndex = 6;  // on the left hand too
    strapped.buildUpdateOrder();
    EXPECT_EQ(MirrorGenerator::autoDetect(strapped).bonePairs.size(), 6u);
}

// 3D_E-1487: a joint that stays on its own side in a mirrored clip looks like a
// fault of the clip; the log says which it is.
TEST(MirrorGeneratorTest, AJointLeftWithoutItsPairIsNamedInTheLog_1487)
{
    Skeleton strapped = makeNamedFigure(
        {"hips", "spine", "chest", "head", "upper_arm.L", "forearm.L", "hand.L", "upper_arm.R",
         "forearm.R", "hand.R", "thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R",
         "strap.L", "strap.R"});
    const auto warnings = []
    {
        const auto& entries = Logger::getEntries();
        return std::count_if(entries.begin(), entries.end(), [](const LogEntry& entry)
        {
            return entry.message.find("joint \"strap.L\" is not mirrored") != std::string::npos;
        });
    };
    Logger::clearEntries();
    MirrorGenerator::autoDetect(strapped);
    EXPECT_EQ(warnings(), 0);

    strapped.m_joints[17].parentIndex = 6;  // on the left hand too
    strapped.buildUpdateOrder();
    MirrorGenerator::autoDetect(strapped);
    EXPECT_EQ(warnings(), 1);
}

// 3D_E-1487: a file may number the fingers of the two hands differently.
TEST(MirrorGeneratorTest, FingersNumberedDifferentlyArePairs_1487)
{
    Skeleton skeleton = makeNamedFigure(
        {"torso_1", "torso_2", "torso_3", "head_4", "arm_L_5", "arm_L_6", "arm_L_7", "arm_R_6",
         "arm_R_7", "arm_R_8", "leg_L_1", "leg_L_2", "leg_L_3", "leg_R_2", "leg_R_3", "leg_R_4",
         "finger_L_10", "finger_R_20"});
    const auto add = [&skeleton](const std::string& name, int parent, const glm::vec3& offset)
    {
        Joint joint;
        joint.name = name;
        joint.parentIndex = parent;
        joint.localBindTransform = glm::translate(glm::mat4(1.0f), offset);
        joint.inverseBindMatrix = glm::translate(
            skeleton.m_joints[static_cast<std::size_t>(parent)].inverseBindMatrix, -offset);
        skeleton.m_joints.push_back(joint);
    };
    // The right hand's fingers are listed the other way round.
    add("finger_L_11", 16, {0.03f, 0, 0});       // 18, the tip of 16
    add("finger_L_14", 6, {0.09f, 0, 0.02f});    // 19
    add("finger_R_24", 9, {-0.09f, 0, 0.02f});   // 20
    add("finger_R_21", 17, {-0.03f, 0, 0});      // 21
    add("ear_L_30", 3, {0.05f, 0, 0});           // 22
    add("ear_R_31", 3, {-0.05f, 0, 0});          // 23
    // One hand carries more of these than the other, or one far longer.
    add("ring_L_1", 6, {0.01f, 0, 0});           // 24
    add("ring_L_2", 6, {0.02f, 0, 0});           // 25
    add("ring_R_5", 9, {-0.01f, 0, 0});          // 26
    add("blade_L_1", 6, {0.9f, 0, 0});           // 27
    add("blade_R_2", 9, {-0.1f, 0, 0});          // 28
    skeleton.buildUpdateOrder();

    std::vector<std::pair<int, int>> pairs = MirrorGenerator::autoDetect(skeleton).bonePairs;
    for (auto& [left, right] : pairs)
    {
        if (left > right)
        {
            std::swap(left, right);
        }
    }
    std::sort(pairs.begin(), pairs.end());
    const std::vector<std::pair<int, int>> expected = {
        {4, 7}, {5, 8}, {6, 9}, {10, 13}, {11, 14}, {12, 15}, {16, 17}, {18, 21}, {19, 20},
        {22, 23}};
    EXPECT_EQ(pairs, expected);
}

TEST(MirrorGeneratorTest, ANameKeepsItsLetterCaseWhenItsSideIsSwapped_1487)
{
    const std::pair<const char*, const char*> names[] = {
        {"footstep_l", "footstep_r"}, {"footstep_R", "footstep_L"}, {"LEFT_ARM", "RIGHT_ARM"},
        {"RightFoot", "LeftFoot"}, {"leftfoot", "rightfoot"}, {"lThigh", "rThigh"},
        {"Bright_L", "Bright_R"}, {"Spine", ""}, {"L", ""}, {"", ""}};
    for (const auto& [name, mirrored] : names)
    {
        EXPECT_EQ(MirrorGenerator::mirroredName(name), mirrored) << name;
    }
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
    // Character facing -X (rootRotY = -π/2 turns the forward axis +Z to
    // -X). Rotation by -rootRotY = +π/2 maps world (1, 0), behind it, to
    // model (0, -1) and world (0, 1) to model (1, 0).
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
// Integration Tests
// ---------------------------------------------------------------------------

TEST(MotionMatchingIntegration, EndToEndDatabaseBuildAndSearch)
{
    auto skeleton = createTestSkeleton();
    auto walkClip = createWalkClip(2.0f);

    // Build database through preprocessor
    MotionPreprocessor preprocessor;
    preprocessor.addClip(walkClip, MotionTags::LOCOMOTION);
    preprocessor.addClip(createWalkClip(2.0f), MotionTags::IDLE);

    FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);
    MotionPreprocessConfig config;
    config.sampleRate = 30.0f;
    config.enableMirroring = true;
    config.mirrorBonePairs = {{1, 2}};

    auto db = preprocessor.build(schema, *skeleton, config);
    ASSERT_NE(db, nullptr);
    EXPECT_TRUE(db->isBuilt());

    // The clips are alike, so only the tag tells them apart.
    std::vector<float> query(27, 0.0f);
    const auto walking = db->search(query.data(), MotionTags::LOCOMOTION);
    ASSERT_GE(walking.frameIndex, 0);
    EXPECT_EQ(walking.clipIndex, 0);
    const auto idle = db->search(query.data(), MotionTags::IDLE);
    ASSERT_GE(idle.frameIndex, 0);
    EXPECT_EQ(idle.clipIndex, 1);

    EXPECT_GE(db->search(query.data()).frameIndex, 0) << "no tag asked for: any frame will do";
    EXPECT_EQ(db->search(query.data(), MotionTags::TURNING).frameIndex, -1) << "no frame has it";
}

// ---------------------------------------------------------------------------
// Review 2026-12-03 batch 10: motion matching correctness
// ---------------------------------------------------------------------------

// Every frame of this clip is a distinct pose: the root walks along +Z at
// 1.75 m/s and the left foot slides forward relative to it, while the right
// foot holds its bind pose. Left and right differ, so no plain frame matches a
// mirrored one.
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

// C-233: a look-ahead past the clip's end reads the pose the clip ends in on the
// same mirror side, not the current frame (which would read as standing still).
TEST_F(MotionDatabaseFixtureTest, LookAheadPastClipEndClampsToItsEnd_C233)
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
    const float expectedZ = db.getClipSpan(0).endRoot.z - db.getPose(f).positions[0].z;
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
    // The pose matches the clip at one second; the animator's clock is already
    // in that clip, but elsewhere.
    poseAt(animator, 0, 1.0f);
    animator.setCurrentTime(0.2f);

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

// The same where the time is not wrapped, as at the end of a clip that plays once.
TEST(MotionDatabaseTest, ATimePastTheEndStaysOnItsMirrorSide_1727)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 1.0f, true);
    const int plainCount = db->getFrameCount() / 2;
    for (const float time : {1.0f, 1.1f, 5.0f})
    {
        SCOPED_TRACE(time);
        EXPECT_EQ(db->frameAt(0, false, time), plainCount - 1);
        EXPECT_EQ(db->frameAt(0, true, time), 2 * plainCount - 1);
    }
    EXPECT_FALSE(db->getFrameInfo(plainCount - 1).mirrored);
    EXPECT_TRUE(db->getFrameInfo(2 * plainCount - 1).mirrored);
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
    for (float t : {0.05f, 0.2f, 0.4f})  // while the blend lasts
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

// ---------------------------------------------------------------------------
// Review 2026-12-03 batch 10: motion matching speed
// ---------------------------------------------------------------------------

// A frame's search query: its features as the database extracted them, before
// normalising. The schemas used here weight every feature 1, so a row only
// needs denormalising.
static std::vector<float> rawFeatures(const MotionDatabase& db, int frame)
{
    const int dims = db.getFeatureCount();
    std::vector<float> query(db.getFeatures(frame), db.getFeatures(frame) + dims);
    db.getNormalizer().denormalize(query.data(), dims);
    return query;
}

// The way a predictor says the character goes picks the frame that goes there
// from the same pose: walking on, not the clip that treads on the spot.
TEST(MotionMatchingIntegration, TrajectoryToDatabaseSearch)
{
    auto skeleton = createTestSkeleton();
    const auto onTheSpot = createRampClip(2.0f);
    std::vector<float>& root = onTheSpot->m_channels[0].values;
    for (size_t z = 2; z < root.size(); z += 3)
    {
        root[z] = 0.0f;
    }
    std::vector<AnimClipEntry> clips(2);
    clips[0].clip = onTheSpot;
    clips[1].clip = createRampClip(2.0f);
    MotionDatabase db;
    db.build(FeatureSchema::createDefault(1, 2, 0), clips, *skeleton, 30.0f);

    TrajectoryPredictor predictor;
    predictor.reset();
    for (int i = 0; i < 60; ++i)
    {
        predictor.update(glm::vec2(0, 1), 1.75f, 0.0f, 1.0f / 60.0f);
    }
    const float sampleTimes[] = {0.33f, 0.67f, 1.0f};
    glm::vec2 positions[3], directions[3];
    predictor.predictTrajectory(positions, directions, sampleTimes, 3);

    // A frame in the middle of the walk, its look-ahead replaced.
    constexpr int INTO_CLIP = 15;
    int frame = 0;
    while (db.getFrameInfo(frame).clipIndex == 0)
    {
        ++frame;
    }
    frame += INTO_CLIP;
    std::vector<float> query = rawFeatures(db, frame);
    constexpr size_t FIRST_TRAJECTORY_SLOT = 15;
    for (size_t i = 0; i < 3; ++i)
    {
        const size_t slot = FIRST_TRAJECTORY_SLOT + 4 * i;
        query[slot] = positions[i].x;
        query[slot + 1] = positions[i].y;
        query[slot + 2] = directions[i].x;
        query[slot + 3] = directions[i].y;
    }
    EXPECT_EQ(db.search(query.data()).frameIndex, frame);

    // With hips that stand still and no way to go, the same feet match the
    // clip that stays.
    constexpr size_t HIP_SPEED_AHEAD_SLOT = 14;
    query[HIP_SPEED_AHEAD_SLOT] = 0.0f;
    for (size_t i = 0; i < 3; ++i)
    {
        query[FIRST_TRAJECTORY_SLOT + 4 * i + 1] = 0.0f;
    }
    EXPECT_EQ(db.search(query.data()).clipIndex, 0);
}

// 3D_E-1216/3D_E-1232: when the best match lies in the excluded window around
// the current frame, the search must still be one pass, not a second scan
// after the first.
TEST_F(MotionDatabaseFixtureTest, ExcludedBestMatchCostsOnePass_1232)
{
    buildDb(2.0f);
    const int frameCount = db.getFrameCount();
    ASSERT_LT(frameCount, KDTree::MIN_FRAMES_FOR_TREE);  // the scanning path
    const int frame = 30;
    const auto query = rawFeatures(db, frame);

    const auto result = db.search(query.data(), 0, frame, 3);
    ASSERT_GE(result.frameIndex, 0);
    EXPECT_GT(std::abs(result.frameIndex - frame), 3);
    EXPECT_EQ(result.distanceEvaluations, frameCount - 7);  // every frame but the window, once
}

// The same on the tree path: the exclusion is applied inside the tree walk,
// and the match is the best frame outside the window.
TEST_F(MotionDatabaseFixtureTest, ExcludedBestMatchCostsOneTreeWalk_1232)
{
    buildDb(static_cast<float>(KDTree::MIN_FRAMES_FOR_TREE) / 30.0f + 2.0f);
    const int frameCount = db.getFrameCount();
    ASSERT_GE(frameCount, KDTree::MIN_FRAMES_FOR_TREE);
    const int frame = frameCount / 2;
    const int dims = db.getFeatureCount();
    const auto query = rawFeatures(db, frame);
    std::vector<float> searched = query;
    db.normalizeQuery(searched.data());  // weights are 1: this is the row form

    float bestOutside = 1e30f;
    for (int f = 0; f < frameCount; ++f)
    {
        if (std::abs(f - frame) <= 3)
        {
            continue;
        }
        float cost = 0.0f;
        for (int d = 0; d < dims; ++d)
        {
            const float diff = searched[static_cast<size_t>(d)] - db.getFeatures(f)[d];
            cost += diff * diff;
        }
        bestOutside = std::min(bestOutside, cost);
    }

    const auto result = db.search(query.data(), 0, frame, 3);
    ASSERT_GE(result.frameIndex, 0);
    EXPECT_GT(std::abs(result.frameIndex - frame), 3);
    EXPECT_NEAR(result.cost, bestOutside, 1e-4f);
    EXPECT_LT(result.distanceEvaluations, frameCount);
}

// 3D_E-1216/3D_E-1232: the tree walk and the scan skip the excluded range,
// and both return the best frame outside it.
TEST(KDTreeTest, ExcludedRangeIsSkippedOnBothPaths_1232)
{
    const int numFrames = 6000;
    ASSERT_GE(numFrames, KDTree::MIN_FRAMES_FOR_TREE);
    const int dims = 6;
    std::vector<float> features(static_cast<size_t>(numFrames * dims));
    uint32_t seed = 7u;
    for (auto& v : features)
    {
        seed = seed * 1664525u + 1013904223u;
        v = static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
    }
    std::vector<uint32_t> tags(static_cast<size_t>(numFrames), 0x01u);
    for (size_t i = 0; i < tags.size(); i += 3)
    {
        tags[i] = 0x02u;
    }
    KDTree tree;
    tree.build(features.data(), numFrames, dims);

    for (const int frame : {10, 2500, numFrames - 2})
    {
        const float* query = &features[static_cast<size_t>(frame * dims)];
        const KDExcludedRange excluded{frame - 4, frame + 4};
        for (const uint32_t mask : {0u, 0x01u})
        {
            const KDSearchResult walked = tree.findNearest(query, mask, tags.data(), excluded);
            const KDSearchResult scanned = tree.bruteForceSearch(query, mask, tags.data(), excluded);
            ASSERT_GE(walked.frameIndex, 0);
            EXPECT_FALSE(excluded.contains(walked.frameIndex)) << "frame " << frame;
            EXPECT_EQ(walked.frameIndex, scanned.frameIndex) << "frame " << frame << " mask " << mask;
            EXPECT_FLOAT_EQ(walked.cost, scanned.cost) << "frame " << frame << " mask " << mask;
            EXPECT_LT(walked.distanceEvaluations, scanned.distanceEvaluations);
        }
    }
}

// 3D_E-1233: after its first search, a search allocates nothing: the tag
// lists and square-rooted weights are made at build time.
TEST_F(MotionDatabaseFixtureTest, SearchAllocatesNothingAfterWarmUp_1233)
{
    buildDb(2.0f, MotionTags::LOCOMOTION);
    const auto query = rawFeatures(db, 30);
    db.search(query.data(), 0, 30, 3);  // warm-up

    size_t allocations = 0;
    {
        Vestige::Test::AllocationCounter counter;
        db.search(query.data(), 0, 30, 3);
        db.search(query.data(), MotionTags::LOCOMOTION, 30, 3);
        db.search(query.data());
        allocations = counter.count();
    }
    EXPECT_EQ(allocations, 0u);
}

// 3D_E-1233/3D_E-1236: a matcher search builds its query in reused buffers,
// reading only the root and the schema's bones, and allocates nothing.
TEST(MotionMatcherTest, SearchAllocatesNothingAfterWarmUp_1236)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 2.0f, false);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    poseAt(animator, 0, 0.5f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    // Each 0.1 s update searches; the animator follows, so the best match
    // stays the frame playing and no transition (which seeks the animator)
    // happens in the counted updates.
    for (int i = 0; i < 2; ++i)  // the first match, then a warm-up search
    {
        matcher.update(kNoInput, 0.0f, 0.0f, 0.1f);
        animator.update(0.1f);
    }
    const int framesBefore = matcher.getFramesSinceTransition();

    size_t allocations = 0;
    for (int i = 0; i < 5; ++i)
    {
        {
            Vestige::Test::AllocationCounter counter;
            matcher.update(kNoInput, 0.0f, 0.0f, 0.1f);
            allocations += counter.count();
        }
        animator.update(0.1f);
    }
    ASSERT_EQ(matcher.getFramesSinceTransition(), framesBefore + 5);  // searched, never switched
    EXPECT_EQ(allocations, 0u);
}

// 3D_E-1238: a mirrored build extracts, normalises and indexes once, and
// gives the database that building then mirroring gives.
TEST(MotionPreprocessorTest, MirroredBuildIndexesOnce_1238)
{
    auto skeleton = createTestSkeleton();
    auto clip = createRampClip(2.0f);
    const FeatureSchema schema = FeatureSchema::createDefault(1, 2, 0);

    MotionPreprocessor preprocessor;
    preprocessor.addClip(clip, MotionTags::LOCOMOTION);
    MotionPreprocessConfig config;
    config.enableMirroring = true;
    config.mirrorBonePairs = {{1, 2}};
    auto db = preprocessor.build(schema, *skeleton, config);
    ASSERT_NE(db, nullptr);
    EXPECT_EQ(db->getSearchStructureBuildCount(), 1);

    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = clip;
    clips[0].defaultTags = MotionTags::LOCOMOTION;
    MotionDatabase twoPass;
    twoPass.build(schema, clips, *skeleton, 30.0f);
    twoPass.addMirroredFrames({{1, 2}});

    ASSERT_EQ(db->getFrameCount(), twoPass.getFrameCount());
    ASSERT_EQ(db->getFeatureCount(), twoPass.getFeatureCount());
    for (int f = 0; f < db->getFrameCount(); ++f)
    {
        const FrameInfo& a = db->getFrameInfo(f);
        const FrameInfo& b = twoPass.getFrameInfo(f);
        EXPECT_EQ(a.clipIndex, b.clipIndex) << "frame " << f;
        EXPECT_EQ(a.clipTime, b.clipTime) << "frame " << f;
        EXPECT_EQ(a.mirrored, b.mirrored) << "frame " << f;
        EXPECT_EQ(a.tags, b.tags) << "frame " << f;
        for (int d = 0; d < db->getFeatureCount(); ++d)
        {
            EXPECT_EQ(db->getFeatures(f)[d], twoPass.getFeatures(f)[d]) << "frame " << f << " feature " << d;
        }
    }
    const auto query = rawFeatures(twoPass, 70);
    EXPECT_EQ(db->search(query.data(), 0, 70, 3).frameIndex, twoPass.search(query.data(), 0, 70, 3).frameIndex);
}

// A root turning about +Y at @a turnRate rad/s, standing still.
static std::shared_ptr<AnimationClip> createTurningClip(float duration, float turnRate)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Turn";
    clip->m_duration = duration;
    AnimationChannel heading;
    heading.jointIndex = 0;
    heading.targetPath = AnimTargetPath::ROTATION;
    heading.interpolation = AnimInterpolation::LINEAR;
    const int numKeys = static_cast<int>(duration * 30.0f) + 1;
    for (int i = 0; i < numKeys; ++i)
    {
        const float t = static_cast<float>(i) / 30.0f;
        const glm::quat q = glm::angleAxis(turnRate * t, glm::vec3(0, 1, 0));
        heading.timestamps.push_back(t);
        heading.values.insert(heading.values.end(), {q.x, q.y, q.z, q.w});
    }
    clip->m_channels.push_back(std::move(heading));
    return clip;
}

// Forward axis: a character walking forward along its facing, in any
// heading, gives a query whose trajectory direction equals the database's.
// The schema holds that direction alone. The walk's frames all have the
// same one; a turning clip spreads the values so normalising is well posed.
TEST(MotionMatcherTest, WalkingForwardMatchesTheDatabaseDirection_ForwardAxis)
{
    auto skeleton = createTestSkeleton();
    FeatureSchema schema;
    schema.addTrajectorySample({0.33f, 0.0f, 1.0f});  // direction only
    auto ramp = createRampClip(2.0f);  // the root walks along +Z, unturned

    for (const float heading : {0.0f, glm::half_pi<float>()})
    {
        auto walk = createTurnedClip(*ramp, heading);
        auto db = std::make_shared<MotionDatabase>();
        std::vector<AnimClipEntry> clips(2);
        clips[0].clip = walk;
        clips[1].clip = createTurningClip(2.0f, glm::quarter_pi<float>());
        db->build(schema, clips, *skeleton, 30.0f);
        SkeletonAnimator animator;
        animator.setSkeleton(skeleton);
        animator.addClip(walk);
        poseAt(animator, 0, 1.0f);

        // Input along the walk's world direction, held until the predicted
        // facing has settled on it.
        const glm::vec2 input(std::sin(heading), std::cos(heading));
        MotionMatcher matcher;
        for (int i = 0; i < 300; ++i)
        {
            matcher.getTrajectoryPredictor().update(input, 1.75f, 0.0f, 1.0f / 60.0f);
        }
        matcher.setDatabase(db);
        matcher.setAnimator(&animator);
        matcher.update(input, 1.75f, 0.0f, 1.0f / 60.0f);
        ASSERT_GE(matcher.getLastMatchFrame(), 0);
        EXPECT_EQ(matcher.getLastMatchClip(), 0) << "heading " << heading;
        EXPECT_LT(matcher.getLastSearchCost(), 1e-3f) << "heading " << heading;
    }
}

// Review of part 2: a search whose exclusion covers every frame finds
// nothing, and the matcher keeps what it was playing.
TEST(MotionMatcherTest, EverythingExcludedFindsNothing)
{
    auto skeleton = createTestSkeleton();
    auto db = buildRampDatabase(*skeleton, 0.5f, false);
    const int frameCount = db->getFrameCount();
    ASSERT_GT(frameCount, 0);
    const auto query = rawFeatures(*db, frameCount / 2);
    const auto none = db->search(query.data(), 0, frameCount / 2, frameCount);
    EXPECT_EQ(none.frameIndex, -1);
    EXPECT_EQ(none.clipIndex, -1);
    EXPECT_EQ(none.distanceEvaluations, 0);

    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(0.5f));
    poseAt(animator, 0, 0.2f);
    MotionMatcher matcher;
    matcher.setSearchInterval(1.0f);  // excludes 30 frames each side: the whole clip
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);  // first match: nothing excluded yet
    ASSERT_GE(matcher.getCurrentFrame(), 0);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f);
    EXPECT_EQ(matcher.getLastMatchFrame(), -1);
    EXPECT_GT(matcher.getFramesSinceTransition(), 0);  // no transition to nothing
    EXPECT_GE(matcher.getCurrentFrame(), 0);
    EXPECT_LT(matcher.getCurrentFrame(), frameCount);
    EXPECT_EQ(animator.getActiveClipIndex(), 0);
}

// Review of part 2: on the tree path, the excluded window stops where its
// clip, or its clip's mirror side, ends. The next clip continues the ramp,
// so its first frame, one frame on, is the best match and must be found.
TEST(MotionDatabaseTest, ExclusionStopsAtClipAndMirrorBoundaries_TreePath)
{
    auto skeleton = createTestSkeleton();
    const float duration = 85.0f;  // two clips, both sides: over MIN_FRAMES_FOR_TREE
    auto first = createRampClip(duration);
    auto second = std::make_shared<AnimationClip>(*first);
    for (auto& channel : second->m_channels)
    {
        if (channel.jointIndex != 1)
        {
            continue;
        }
        for (size_t k = 2; k < channel.values.size(); k += 3)
        {
            channel.values[k] += 0.4f * duration;  // the left foot carries on
        }
    }
    std::vector<AnimClipEntry> clips(2);
    clips[0].clip = first;
    clips[1].clip = second;
    MotionDatabase db;
    db.build(footPositionSchema(), clips, *skeleton, 30.0f, {{1, 2}});
    const int frameCount = db.getFrameCount();
    ASSERT_GE(frameCount, KDTree::MIN_FRAMES_FOR_TREE);

    // The last frame of clip 0 on each side: the next frame is clip 1's first.
    std::vector<int> lastOfClip0;
    for (int f = 0; f + 1 < frameCount; ++f)
    {
        const FrameInfo& here = db.getFrameInfo(f);
        const FrameInfo& next = db.getFrameInfo(f + 1);
        if (here.clipIndex == 0 && next.clipIndex == 1)
        {
            ASSERT_EQ(here.mirrored, next.mirrored);
            lastOfClip0.push_back(f);
        }
    }
    ASSERT_EQ(lastOfClip0.size(), 2u);  // plain, then mirrored

    for (const int frame : lastOfClip0)
    {
        const auto result = db.search(rawFeatures(db, frame).data(), 0, frame, 3);
        EXPECT_EQ(result.frameIndex, frame + 1) << "frame " << frame;
        EXPECT_LT(result.distanceEvaluations, frameCount) << "frame " << frame;
    }
}

// Review of part 2: mirroring a mirrored database is refused, since it would
// copy the mirrored frames as a second mirrored run.
TEST_F(MotionDatabaseFixtureTest, SecondMirroringIsRefused)
{
    buildDb(1.0f);
    db.addMirroredFrames({{1, 2}});
    const int mirroredCount = db.getFrameCount();
    const int builds = db.getSearchStructureBuildCount();
    db.addMirroredFrames({{1, 2}});
    EXPECT_EQ(db.getFrameCount(), mirroredCount);
    EXPECT_EQ(db.getSearchStructureBuildCount(), builds);

    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createWalkClip(1.0f);
    MotionDatabase mirroredAtBuild;
    mirroredAtBuild.build(FeatureSchema::createDefault(1, 2, 0), clips, *skeleton, 30.0f, {{1, 2}});
    const int count = mirroredAtBuild.getFrameCount();
    mirroredAtBuild.addMirroredFrames({{1, 2}});
    EXPECT_EQ(mirroredAtBuild.getFrameCount(), count);
}

// ---------------------------------------------------------------------------
// Review 2026-12-03 batch 11: motion matching in the engine
// ---------------------------------------------------------------------------

// 3D_E-1412: a joint the new clip does not move goes back to its bind pose.
TEST(SkeletonAnimatorTest, AJointTheNewClipDoesNotMoveShowsItsBindPose_1412)
{
    auto skeleton = createTestSkeleton();
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));                       // moves the left foot
    animator.addClip(createTurningClip(2.0f, 0.0f));  // the root only
    poseAt(animator, 0, 2.0f);
    ASSERT_GT(std::abs(animator.getJointGlobalTransforms()[1][3].z
                       - animator.getJointGlobalTransforms()[0][3].z), 0.2f);
    poseAt(animator, 1, 1.0f);
    expectPositionsNear(animator.getJointGlobalTransforms(),
                        {{0.0f, 1.0f, 0.0f}, {-0.2f, 0.0f, 0.0f}, {0.2f, 0.0f, 0.0f}}, 1e-5f);
}

// 3D_E-1421: the facing turns to its goal without swinging past it.
TEST(TrajectoryPredictorTest, FacingSettlesWithinASecondWithoutOvershoot_1421)
{
    TrajectoryPredictor predictor;
    predictor.reset();
    float last = 0.0f;
    for (int i = 0; i < 60; ++i)
    {
        predictor.update(glm::vec2(1.0f, 0.0f), 1.0f, 0.0f, 1.0f / 60.0f);
        const float yaw = predictor.getFacingYaw();
        EXPECT_GE(yaw, last - 1e-5f) << "it turned back in frame " << i;
        EXPECT_LE(yaw, glm::half_pi<float>() + 1e-4f) << "frame " << i;
        last = yaw;
    }
    EXPECT_NEAR(last, glm::half_pi<float>(), 0.01f);
}

// The facing it foretells is the one it comes to.
TEST(TrajectoryPredictorTest, ThePredictedFacingIsWhereItEndsUp_1421)
{
    TrajectoryPredictor predictor;
    predictor.reset(glm::vec2(0.0f), 3.0f);  // the short way to -3 is over the seam at pi
    const glm::vec2 input(std::sin(-3.0f), std::cos(-3.0f));
    for (int i = 0; i < 6; ++i)
    {
        predictor.update(input, 1.0f, 0.0f, 1.0f / 60.0f);
    }
    const float time = 0.2f;
    glm::vec2 position(0.0f);
    glm::vec2 foretold(0.0f);
    predictor.predictTrajectory(&position, &foretold, &time, 1);
    for (int i = 0; i < 12; ++i)
    {
        predictor.update(input, 1.0f, 0.0f, 1.0f / 60.0f);
        EXPECT_GT(std::abs(predictor.getFacingYaw()), 2.9f) << "it went the long way round";
    }
    // One long step and many short ones differ by the spring's approximated decay.
    EXPECT_NEAR(foretold.x, predictor.getCurrentDirection().x, 5e-3f);
    EXPECT_NEAR(foretold.y, predictor.getCurrentDirection().y, 5e-3f);
}

static std::shared_ptr<MotionDatabase> buildLoopingDatabase(const FeatureSchema& schema,
                                                            const std::shared_ptr<AnimationClip>& clip,
                                                            const Skeleton& skeleton, bool mirrored = false)
{
    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = clip;
    clips[0].loops = true;
    db->build(schema, clips, skeleton, 30.0f,
              mirrored ? std::vector<std::pair<int, int>>{{1, 2}} : std::vector<std::pair<int, int>>{});
    return db;
}

// 3D_E-1413: past the end of a looping clip, the tracked frame is the one the
// animator shows again near the start.
TEST(MotionMatcherTest, TheTrackedFrameFollowsALoop_1413)
{
    auto skeleton = createTestSkeleton();
    auto clip = createRampClip(1.0f);
    auto db = buildLoopingDatabase(footPositionSchema(), clip, *skeleton);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(clip);
    poseAt(animator, 0, 0.5f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.setTransitionCost(1.0e6f);  // it stays with its first match
    animator.setSpeed(1.5f);
    for (int i = 0; i < 80; ++i)  // two seconds of the clip
    {
        matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
        const int frame = matcher.getCurrentFrame();
        if (i > 0 && i % 6 == 0)  // it has just searched
        {
            // One update behind: the search comes before the animator's.
            const float shown = animator.getCurrentTime();
            const float off = std::remainder(shown - db->getFrameInfo(frame).clipTime, 1.0f);
            EXPECT_LT(std::abs(off), 2.0f / 30.0f) << "update " << i;
        }
        animator.update(1.0f / 60.0f);
    }
    EXPECT_EQ(matcher.getFramesSinceTransition(), 79) << "a clip that loops needs no other after a second";
}

// 3D_E-1413: nothing comes before frame 0, but it moves all the same.
TEST(MotionDatabaseTest, TheFirstFrameHasAVelocity_1413)
{
    auto skeleton = createTestSkeleton();
    MotionDatabase db;
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createRampClip(1.0f);
    db.build(footPositionSchema(), clips, *skeleton, 30.0f);
    EXPECT_NEAR(db.getPose(0).velocities[0].z, 1.75f, 1e-3f);
    EXPECT_NEAR(db.getPose(0).velocities[1].z, 2.15f, 1e-3f);
    clips[0].clip = createTurningClip(1.0f, 0.5f);
    db.build(footPositionSchema(), clips, *skeleton, 30.0f);
    EXPECT_NEAR(db.getPose(0).angularVelocities[0].y, 0.5f, 1e-3f);
}

// 3D_E-1413: a short loop foretells what it does when it plays on, not that it
// stops at its end.
TEST(MotionDatabaseTest, TheLookAheadRunsThroughTheLoopPoint_1413)
{
    auto skeleton = createTestSkeleton();
    FeatureSchema schema;
    schema.addTrajectorySample({1.0f, 1.0f, 1.0f});

    // 0.45 s: the loop point falls between two frames.
    auto straight = std::make_shared<AnimationClip>(*createRampClip(0.5f));
    straight->m_duration = 0.45f;
    auto db = buildLoopingDatabase(schema, straight, *skeleton);
    for (int f = 0; f < db->getFrameCount(); ++f)
    {
        const auto row = rawFeatures(*db, f);
        EXPECT_NEAR(row[0], 0.0f, 1e-3f) << "frame " << f;
        EXPECT_NEAR(row[1], 1.75f, 0.01f) << "frame " << f;
    }

    // Turning: each round starts as far turned as the last one ended.
    db = buildLoopingDatabase(schema, createTurningClip(0.5f, 1.0f), *skeleton, true);
    for (int f = 0; f < db->getFrameCount(); ++f)
    {
        const float side = db->getFrameInfo(f).mirrored ? -1.0f : 1.0f;
        const auto row = rawFeatures(*db, f);
        EXPECT_NEAR(row[2], side * std::sin(1.0f), 0.01f) << "frame " << f;
        EXPECT_NEAR(row[3], std::cos(1.0f), 0.01f) << "frame " << f;
    }

    // A long loop keeps its own path, and runs through too.
    db = buildLoopingDatabase(schema, createRampClip(3.0f), *skeleton);
    for (int f = 0; f < db->getFrameCount(); ++f)
    {
        EXPECT_NEAR(rawFeatures(*db, f)[1], 1.75f, 0.01f) << "frame " << f;
    }
}

/// A walk of 0.75 s whose hips sway and twist with each step, as real ones do.
static std::shared_ptr<AnimationClip> createSwayingWalk()
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Sway";
    AnimationChannel place;
    place.jointIndex = 0;
    place.targetPath = AnimTargetPath::TRANSLATION;
    place.interpolation = AnimInterpolation::LINEAR;
    AnimationChannel heading = place;
    heading.targetPath = AnimTargetPath::ROTATION;
    AnimationChannel feet[2] = {place, place};
    const int keys = 24;
    for (int i = 0; i <= keys; ++i)
    {
        const float t = 0.75f * static_cast<float>(i) / static_cast<float>(keys);
        const float phase = 2.0f * glm::pi<float>() * static_cast<float>(i) / static_cast<float>(keys);
        place.timestamps.push_back(t);
        place.values.insert(place.values.end(), {0.03f * std::sin(phase), 1.0f, 1.2f * t});
        const glm::quat q = glm::angleAxis(0.15f * std::cos(phase), glm::vec3(0, 1, 0));
        heading.timestamps.push_back(t);
        heading.values.insert(heading.values.end(), {q.x, q.y, q.z, q.w});
        for (int side = 0; side < 2; ++side)
        {
            const float sign = side == 0 ? -1.0f : 1.0f;
            feet[side].jointIndex = 1 + side;
            feet[side].timestamps.push_back(t);
            feet[side].values.insert(feet[side].values.end(),
                {0.2f * sign, -1.0f + 0.05f * std::sin(phase), 0.3f * sign * std::cos(phase)});
        }
    }
    clip->m_channels = {place, heading, feet[0], feet[1]};
    clip->computeDuration();
    return clip;
}

// 3D_E-1413: the sway of a step is no part of where the character goes: every
// moment of a walk foretells the same way.
TEST(MotionDatabaseTest, AWalkForetellsAnEvenWay_1413)
{
    auto skeleton = createTestSkeleton();
    FeatureSchema schema;
    schema.addTrajectorySample({0.33f, 1.0f, 1.0f});
    auto db = buildLoopingDatabase(schema, createSwayingWalk(), *skeleton, true);
    ASSERT_GT(db->getFrameCount(), 40);
    for (int f = 0; f < db->getFrameCount(); ++f)
    {
        const auto row = rawFeatures(*db, f);
        EXPECT_NEAR(row[0], 0.0f, 0.005f) << "frame " << f;
        EXPECT_NEAR(row[1], 1.2f * 0.33f, 0.005f) << "frame " << f;
        EXPECT_NEAR(row[2], 0.0f, 0.005f) << "frame " << f;
        EXPECT_NEAR(row[3], 1.0f, 0.005f) << "frame " << f;
    }
}

// 3D_E-1411: a walk that suits the wish plays on, round after round, though the
// model has the same walk twice.
TEST(MotionMatcherTest, AWalkThatSuitsPlaysOn_1411)
{
    auto skeleton = createTestSkeleton();
    auto walk = createSwayingWalk();
    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(3);
    clips[0].clip = walk;
    clips[1].clip = std::make_shared<AnimationClip>(*walk);
    clips[2].clip = createTurningClip(2.0f, 0.5f);
    clips[0].loops = clips[1].loops = true;
    db->build(FeatureSchema::createDefault(1, 2, 0, 8.0f), clips, *skeleton, 30.0f, {{1, 2}});
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    for (const auto& entry : clips)
    {
        animator.addClip(entry.clip);
    }
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    poseAt(animator, 0, 0.1f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    for (int i = 0; i < 480; ++i)
    {
        matcher.update(glm::vec2(0.0f, 1.0f), 1.2f, 0.0f, 1.0f / 60.0f);
        animator.update(1.0f / 60.0f);
        matcher.applyPoseCorrections();
    }
    EXPECT_NE(matcher.getLastMatchClip(), 2);
    EXPECT_GT(matcher.getFramesSinceTransition(), 240);
}

TEST(MotionDatabaseTest, ASeamlessLoopIsRecognised)
{
    auto skeleton = createTestSkeleton();
    auto walk = std::make_shared<AnimationClip>();
    AnimationChannel root;
    root.jointIndex = 0;
    root.targetPath = AnimTargetPath::TRANSLATION;
    root.interpolation = AnimInterpolation::LINEAR;
    root.timestamps = {0.0f, 1.0f};
    root.values = {0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.5f};
    AnimationChannel foot = root;
    foot.jointIndex = 1;
    foot.timestamps = {0.0f, 0.5f, 1.0f};
    foot.values = {-0.2f, -1.0f, 0.3f, -0.2f, -1.0f, -0.3f, -0.2f, -1.0f, 0.3f};
    walk->m_channels = {root, foot};
    walk->computeDuration();
    EXPECT_TRUE(MotionDatabase::isSeamlessLoop(*walk, *skeleton)) << "its travel is no seam";
    EXPECT_TRUE(MotionDatabase::isSeamlessLoop(*createTurningClip(1.0f, 0.5f), *skeleton));
    EXPECT_FALSE(MotionDatabase::isSeamlessLoop(*createRampClip(1.0f), *skeleton));
    EXPECT_FALSE(MotionDatabase::isSeamlessLoop(AnimationClip{}, *skeleton));
}

// 3D_E-1411 (1): with root motion on, the pose shown stays in place, so a
// transition between frames metres apart must not throw the character about.
TEST(MotionMatcherTest, ATransitionCarriesNoRootTravel_1411)
{
    auto skeleton = createTestSkeleton();
    auto clip = createTurnedClip(*createRampClip(2.0f), glm::half_pi<float>());
    auto straight = createRampClip(2.0f);
    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(2);
    clips[0].clip = straight;
    clips[1].clip = clip;
    db->build(footPositionSchema(), clips, *skeleton, 30.0f);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(straight);
    animator.addClip(clip);
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    poseAt(animator, 0, 0.3f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.setSearchInterval(1.0f / 60.0f);
    matcher.setInertializationHalflife(100.0f);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    animator.update(1.0f / 60.0f);

    for (const int target : {0, 1})
    {
        poseAt(animator, target, 1.5f - 0.6f * static_cast<float>(target));
        matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
        ASSERT_EQ(matcher.getFramesSinceTransition(), 0);
        ASSERT_TRUE(matcher.getInertialization().isActive());
        animator.update(1.0f / 60.0f);
        matcher.applyPoseCorrections();
        const glm::mat4& root = animator.getJointGlobalTransforms()[0];
        EXPECT_NEAR(root[3].x, 0.0f, 0.02f);
        EXPECT_NEAR(root[3].z, 0.0f, 0.02f);
        EXPECT_NEAR(root[2].x, 0.0f, 0.02f) << "it turned";
    }
}

// 3D_E-1411 (1): the wish is a world direction. A character that faces it walks
// straight on, whichever way that is.
TEST(MotionMatcherTest, TheQueryIsSeenFromTheCharactersHeading_1411)
{
    auto skeleton = createTestSkeleton();
    FeatureSchema schema;
    schema.addTrajectorySample({0.33f, 0.0f, 1.0f});
    auto walk = createRampClip(2.0f);
    auto turning = createTurningClip(2.0f, glm::quarter_pi<float>());
    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(2);
    clips[0].clip = walk;
    clips[1].clip = turning;
    db->build(schema, clips, *skeleton, 30.0f);
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(walk);
    animator.addClip(turning);
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    poseAt(animator, 0, 1.0f);

    MotionMatcher matcher;
    matcher.getTrajectoryPredictor().reset(glm::vec2(0.0f), glm::half_pi<float>());
    matcher.setCharacterYaw(glm::half_pi<float>());
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(glm::vec2(1.0f, 0.0f), 1.75f, 0.0f, 1.0f / 60.0f);
    EXPECT_EQ(matcher.getLastMatchClip(), 0);
    EXPECT_LT(matcher.getLastSearchCost(), 1e-3f);
}

// A root joint at rest need not be unrotated: ours points sideways and leans.
// Taking its travel and turn out leaves both, and what hangs from it.
TEST(SkeletonAnimatorTest, RootMotionKeepsTheRootsRestRotation_1411)
{
    auto skeleton = createTestSkeleton();
    const glm::quat rest = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 1, 0))
                         * glm::angleAxis(0.2f, glm::vec3(0, 0, 1));
    glm::mat4& bind = skeleton->m_joints[0].localBindTransform;
    bind = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0)) * glm::mat4_cast(rest);
    auto clip = createTurningClip(1.0f, 1.0f);  // from unrotated: make each key a turn of the rest
    auto& channel = clip->m_channels[0];
    for (size_t k = 0; k < channel.values.size(); k += 4)
    {
        const glm::quat turned = glm::quat(channel.values[k + 3], channel.values[k],
                                           channel.values[k + 1], channel.values[k + 2]) * rest;
        channel.values[k] = turned.x;
        channel.values[k + 1] = turned.y;
        channel.values[k + 2] = turned.z;
        channel.values[k + 3] = turned.w;
    }
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(clip);
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    poseAt(animator, 0, 0.7f);
    const glm::vec3 foot(bind * glm::vec4(-0.2f, -1.0f, 0.0f, 1.0f));
    const glm::vec3 other(bind * glm::vec4(0.2f, -1.0f, 0.0f, 1.0f));
    expectPositionsNear(animator.getJointGlobalTransforms(), {{0, 1, 0}, foot, other}, 1e-3f);

    // The database takes them out the same way.
    MotionDatabase db;
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = clip;
    db.build(footPositionSchema(), clips, *skeleton, 30.0f);
    SkeletonPose pose = db.getPose(21);
    EXPECT_NEAR(db.rootHeading(pose.rotations[0]), 0.7f, 1e-3f);
    db.makeRootRelative(pose);
    expectPositionsNear(animator.getJointGlobalTransforms(), pose.positions, 1e-3f);
}

// 3D_E-1411 (2): a mirrored match reports mirrored root motion.
TEST(MotionMatcherTest, AMirroredMatchReportsMirroredRootMotion_1411)
{
    auto skeleton = createTestSkeleton();
    auto ramp = createRampClip(2.0f);
    auto turning = std::make_shared<AnimationClip>(*ramp);
    for (size_t k = 0; k < turning->m_channels[0].values.size(); k += 3)
    {
        turning->m_channels[0].values[k] = static_cast<float>(k / 3) / 30.0f * 0.6f;  // to +X
    }
    turning->m_channels.push_back(createTurningClip(2.0f, 0.5f)->m_channels[0]);
    ClipEvent step;
    step.time = 1.0f;
    step.name = "footstep_L";
    step.mirroredName = "footstep_R";
    turning->m_events = {step};
    auto db = std::make_shared<MotionDatabase>();
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = turning;
    db->build(footPositionSchema(), clips, *skeleton, 30.0f, {{1, 2}});
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(turning);
    animator.addClip(createMirroredClip(*ramp));
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    poseAt(animator, 1, 0.9f);

    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(&animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_TRUE(db->getFrameInfo(matcher.getCurrentFrame()).mirrored);
    const float dt = 1.0f / 60.0f;
    bool stepped = false;
    for (int i = 0; i < 10; ++i)
    {
        animator.update(dt);
        matcher.applyPoseCorrections();
        if (i > 0)  // the first update after a seek only takes its bearings
        {
            EXPECT_NEAR(animator.getRootMotionDeltaPosition().x, -0.6f * dt, 1e-4f);
            EXPECT_NEAR(animator.getRootMotionDeltaPosition().z, 1.75f * dt, 1e-4f);
            EXPECT_NEAR(2.0f * animator.getRootMotionDeltaRotation().y, -0.5f * dt, 1e-4f);
        }
        for (const PassedClipEvent& passed : animator.getPassedEvents())
        {
            stepped = true;
            EXPECT_EQ(passed.name(), "footstep_R");
        }
    }
    EXPECT_TRUE(stepped);
}

// 3D_E-1411 (3): IK bends the pose that is shown, after the mirroring.
TEST(MotionMatcherTest, IkBendsTheCorrectedPose_1411)
{
    auto skeleton = createTestSkeleton();
    auto ramp = createRampClip(2.0f);
    auto db = buildRampDatabase(*skeleton, 2.0f, true);
    Entity entity("Character");
    auto* animator = entity.addComponent<SkeletonAnimator>();
    animator->setSkeleton(skeleton);
    animator->addClip(ramp);
    animator->addClip(createMirroredClip(*ramp));
    poseAt(*animator, 1, 1.0f);
    MotionMatcher matcher;
    matcher.setDatabase(db);
    matcher.setAnimator(animator);
    matcher.update(kNoInput, 0.0f, 0.0f, 1.0f / 60.0f);
    ASSERT_TRUE(db->getFrameInfo(matcher.getCurrentFrame()).mirrored);

    auto* ik = entity.addComponent<IKComponent>();
    ik->mode = IKComponent::Mode::LOOK_AT;
    ik->startJoint = "LeftFoot";
    ik->maxAngleDeg = 180.0f;
    ik->targetPosition = glm::vec3(-5.0f, 0.0f, 1.75f);
    animator->update(1.0f / 60.0f);
    matcher.applyPoseCorrections();
    // Unturned at rest, these joints face the character's front with their +Z.
    const auto lookOf = [](const glm::mat4& joint) { return glm::normalize(glm::vec3(joint[2])); };
    const auto& globals = animator->getJointGlobalTransforms();
    const glm::vec3 toTarget = glm::normalize(ik->targetPosition - glm::vec3(globals[1][3]));
    EXPECT_GT(glm::dot(lookOf(globals[1]), toTarget), 0.999f);
    EXPECT_GT(lookOf(globals[2]).z, 0.999f) << "the other foot turned";

    // Handed back, the animator bends its own pose again.
    matcher.setAnimator(nullptr);
    animator->setDriven(false);
    poseAt(*animator, 0, 1.0f);
    const glm::mat4& foot = animator->getJointGlobalTransforms()[1];
    EXPECT_GT(glm::dot(lookOf(foot), glm::normalize(ik->targetPosition - glm::vec3(foot[3]))),
              0.999f);
}

// --- Clip events ---

class ClipEventTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto clip = createRampClip(1.0f);
        clip->m_events = {{0.0f, "start", "start", ""}, {0.25f, "footstep_L", "footstep_R", "walk"},
                          {0.75f, "footstep_R", "footstep_L", "walk"}};
        auto silent = createRampClip(1.0f);
        silent->m_events = {{0.05f, "other", "other", ""}};
        m_animator.setSkeleton(createTestSkeleton());
        m_animator.addClip(clip);
        m_animator.addClip(silent);
    }

    /// Runs the animator and lists what it passed, one letter per event.
    std::string passedIn(int updates, float dt)
    {
        std::string passed;
        for (int i = 0; i < updates; ++i)
        {
            m_animator.update(dt);
            for (const PassedClipEvent& event : m_animator.getPassedEvents())
            {
                passed += event.name() == "footstep_L" ? 'L' : event.name() == "footstep_R" ? 'R'
                        : event.name() == "start" ? 's' : 'o';
            }
        }
        return passed;
    }

    SkeletonAnimator m_animator;
};

TEST_F(ClipEventTest, EachIsPassedOnceARound)
{
    m_animator.playIndex(0);
    EXPECT_EQ(passedIn(150, 1.0f / 60.0f), "sLRsLRsL");  // two and a half rounds
    m_animator.playIndex(0);
    EXPECT_EQ(passedIn(4, 0.25f), "sLR") << "a step that ends on one leaves it to the next";
}

TEST_F(ClipEventTest, SpeedAndDirectionCount)
{
    m_animator.playIndex(0);
    m_animator.setSpeed(2.0f);
    EXPECT_EQ(passedIn(59, 1.0f / 60.0f), "sLRsLR");
    m_animator.playIndex(0);
    m_animator.setCurrentTime(0.5f);
    m_animator.setSpeed(-1.0f);
    EXPECT_EQ(passedIn(47, 1.0f / 60.0f), "LsR");
    m_animator.playIndex(0);
    m_animator.setSpeed(0.0f);
    EXPECT_EQ(passedIn(5, 1.0f / 60.0f), "");
}

TEST_F(ClipEventTest, AHitchPassesEachAtMostOnce)
{
    m_animator.playIndex(0);
    m_animator.setCurrentTime(0.3f);
    EXPECT_EQ(passedIn(1, 6.8f), "RsL");  // to 0.1 s, seven rounds on
}

TEST_F(ClipEventTest, OneStepListsThemInTheOrderPassed)
{
    m_animator.playIndex(0);
    m_animator.setCurrentTime(0.3f);
    EXPECT_EQ(passedIn(1, 0.98f), "RsL") << "over the loop point, to 0.28 s";
    m_animator.playIndex(0);
    m_animator.setSpeed(-1.0f);
    m_animator.setCurrentTime(0.9f);
    EXPECT_EQ(passedIn(1, 0.7f), "RL") << "backwards";
    m_animator.setCurrentTime(0.3f);
    EXPECT_EQ(passedIn(1, 0.6f), "LsR") << "backwards over the loop point, to 0.7 s";
}

// Whoever still has to publish them can outlive what the animator plays.
TEST_F(ClipEventTest, APassedEventKeepsItsOwnClip)
{
    m_animator.playIndex(0);
    m_animator.update(0.1f);
    ASSERT_EQ(m_animator.getPassedEvents().size(), 1u);
    const PassedClipEvent passed = m_animator.getPassedEvents().front();
    m_animator.playIndex(1);
    EXPECT_EQ(passed.clip, m_animator.getClip(0));
    m_animator.setModel("", nullptr, {});
    EXPECT_EQ(passed.name(), "start");
}

TEST_F(ClipEventTest, ASeekPassesNone)
{
    m_animator.playIndex(0);
    m_animator.update(0.1f);
    m_animator.setCurrentTime(0.5f);
    EXPECT_EQ(passedIn(1, 0.1f), "");
    m_animator.setPaused(true);
    EXPECT_EQ(passedIn(60, 0.1f), "");
}

TEST_F(ClipEventTest, AClipThatStopsPassesItsLastInstant)
{
    m_animator.getClip(0)->m_events.push_back({1.0f, "end", "end", ""});
    m_animator.setLooping(false);
    m_animator.playIndex(0);
    EXPECT_EQ(passedIn(90, 1.0f / 60.0f), "sLRo");
}

TEST_F(ClipEventTest, ACrossfadePassesOnlyTheNewClips)
{
    m_animator.playIndex(0);
    m_animator.update(0.2f);
    m_animator.crossfadeToIndex(1, 0.5f);
    EXPECT_EQ(passedIn(20, 1.0f / 60.0f), "o");
}

TEST_F(ClipEventTest, OneFlagSaysWhetherAnyWasPassed)
{
    SkeletonAnimator::takeAnyEventPassed();
    m_animator.playIndex(0);
    m_animator.setCurrentTime(0.3f);
    m_animator.update(0.1f);
    EXPECT_FALSE(SkeletonAnimator::takeAnyEventPassed());
    m_animator.update(0.5f);
    EXPECT_TRUE(SkeletonAnimator::takeAnyEventPassed());
    EXPECT_FALSE(SkeletonAnimator::takeAnyEventPassed());
}

// --- 3D_E-1420: the search ---

// Walks, runs and strafes with their own step length, sway and turn, as a
// motion-capture session gives them. No capture data is at hand; this has its
// shape: a few hundred frames a take, neighbours alike, takes far apart.
static std::shared_ptr<AnimationClip> createTake(std::mt19937& random, float duration)
{
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    const float speed = 5.0f * unit(random);
    const float turnRate = 2.0f * unit(random) - 1.0f;
    const float drift = unit(random) < 0.3f ? 3.0f * unit(random) - 1.5f : 0.0f;  // a strafe
    const float stepRate = 0.9f + 0.25f * speed + 0.2f * unit(random);
    const float width = 0.08f + 0.1f * unit(random);
    float phase = 6.28f * unit(random);

    auto clip = std::make_shared<AnimationClip>();
    AnimationChannel root;
    root.jointIndex = 0;
    root.targetPath = AnimTargetPath::TRANSLATION;
    root.interpolation = AnimInterpolation::LINEAR;
    AnimationChannel left = root;
    left.jointIndex = 1;
    AnimationChannel right = root;
    right.jointIndex = 2;
    AnimationChannel heading = root;
    heading.targetPath = AnimTargetPath::ROTATION;
    glm::vec2 place(0.0f);
    float yaw = 0.0f;
    const int keys = static_cast<int>(duration * 30.0f) + 1;
    for (int i = 0; i < keys; ++i)
    {
        const float time = static_cast<float>(i) / 30.0f;
        const float now = std::max(0.0f, speed * (1.0f + 0.4f * std::sin(0.7f * time + phase)));
        const float sway = 0.03f * std::sin(phase);
        root.timestamps.push_back(time);
        root.values.insert(root.values.end(),
                           {place.x + sway, 1.0f + 0.03f * std::sin(2.0f * phase), place.y});
        const glm::quat q = glm::angleAxis(yaw + 0.05f * std::sin(phase), glm::vec3(0, 1, 0));
        heading.timestamps.push_back(time);
        heading.values.insert(heading.values.end(), {q.x, q.y, q.z, q.w});
        const float stride = now / stepRate * 0.5f;
        for (const float side : {-1.0f, 1.0f})
        {
            AnimationChannel& foot = side < 0.0f ? left : right;
            const float at = phase + (side < 0.0f ? 0.0f : glm::pi<float>());
            foot.timestamps.push_back(time);
            foot.values.insert(foot.values.end(),
                               {side * width - sway,
                                -0.95f + (0.05f + 0.05f * now) * std::max(0.0f, std::sin(at)),
                                0.5f * stride * std::cos(at)});
        }
        phase += 6.28f * stepRate / 30.0f;
        place += FeatureExtractor::headingDirection(yaw + drift) * now / 30.0f;
        yaw += turnRate / 30.0f;
    }
    clip->m_channels = {root, heading, left, right};
    clip->computeDuration();
    return clip;
}

struct TakesDatabase
{
    std::shared_ptr<Skeleton> skeleton = createTestSkeleton();
    std::vector<std::shared_ptr<AnimationClip>> clips;
    std::shared_ptr<MotionDatabase> database = std::make_shared<MotionDatabase>();

    TakesDatabase(int takes, float seconds, bool mirrored)
    {
        std::mt19937 random(7u);
        std::vector<AnimClipEntry> entries;
        for (int i = 0; i < takes; ++i)
        {
            clips.push_back(createTake(random, seconds));
            entries.push_back({clips.back(), 0u, false});
        }
        database->build(FeatureSchema::createDefault(1, 2, 0), entries, *skeleton, 30.0f,
                        mirrored ? std::vector<std::pair<int, int>>{{1, 2}}
                                 : std::vector<std::pair<int, int>>{});
    }
};

/// Drives a matcher with a wish that changes twice a second and calls
/// @a afterSearch after each search.
template <typename AfterSearch>
static void walkAbout(const TakesDatabase& takes, int searches, AfterSearch afterSearch)
{
    SkeletonAnimator animator;
    animator.setSkeleton(takes.skeleton);
    for (const auto& clip : takes.clips)
    {
        animator.addClip(clip);
    }
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator.playIndex(0);
    animator.update(0.0f);
    MotionMatcher matcher;
    matcher.setDatabase(takes.database);
    matcher.setAnimator(&animator);
    std::mt19937 random(11u);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    glm::vec2 wish(0.0f, 1.0f);
    float speed = 1.0f;
    for (int i = 0; i < searches; ++i)
    {
        if (i % 5 == 0)
        {
            wish = FeatureExtractor::headingDirection(6.28f * unit(random));
            speed = 5.0f * unit(random);
        }
        matcher.setCharacterYaw(matcher.getTrajectoryPredictor().getFacingYaw());
        matcher.update(wish, speed, 0.0f, 0.1f);  // a search every update
        animator.update(0.1f);
        matcher.applyPoseCorrections();
        afterSearch(matcher);
    }
}

// The matcher's wishes lie far from every frame, where pruning on one split
// plane at a time visited all of them.
TEST(KDTreeTest, AQueryFarFromEveryFrameVisitsFew_1420)
{
    const TakesDatabase takes(20, 10.0f, false);
    const MotionDatabase& db = *takes.database;
    const int frames = db.getFrameCount();
    ASSERT_GE(frames, KDTree::MIN_FRAMES_FOR_TREE);
    KDTree tree;
    tree.build(db.getFeatures(0), frames, db.getFeatureCount());

    std::mt19937 random(3u);
    std::uniform_int_distribution<int> pick(0, frames - 1);
    std::vector<uint32_t> tags(static_cast<size_t>(frames));
    for (size_t f = 0; f < tags.size(); ++f)
    {
        tags[f] = f / 300 % 2 == 0 ? 1u : 2u;
    }
    long visited = 0;
    for (int q = 0; q < 100; ++q)
    {
        // The pose of one frame with the future of another.
        std::vector<float> query;
        const float* pose = db.getFeatures(pick(random));
        const float* future = db.getFeatures(pick(random));
        query.assign(pose, pose + 15);
        query.insert(query.end(), future + 15, future + db.getFeatureCount());
        const uint32_t mask = q % 3 == 0 ? 1u : 0u;
        const KDSearchResult walked = tree.findNearest(query.data(), mask, tags.data());
        const KDSearchResult scanned = tree.bruteForceSearch(query.data(), mask, tags.data());
        EXPECT_EQ(walked.frameIndex, scanned.frameIndex) << "query " << q;
        EXPECT_NEAR(walked.cost, scanned.cost, 1e-3f * (1.0f + scanned.cost)) << "query " << q;
        visited += walked.distanceEvaluations;
    }
    EXPECT_LT(static_cast<double>(visited) / 100.0, 0.3 * frames);
}

// 3D_E-1420's budget: 50 us for the matcher's own search at 24,000 frames, in 99
// searches of 100. A Release build on a quiet machine gives that reading, in the
// log beside the load. The median is what the test holds to the budget: other
// work on the machine lands in a high percentile, not in the median.
TEST(MotionMatchingBenchmark, TheSearchHoldsItsBudget_1420)
{
#if !defined(NDEBUG)
    const bool reading = false;
#else
    const bool reading = true;
#endif
    // GitHub's machines take four times as long as the development computer.
    const bool isReferenceMachine =
        Vestige::Test::budgetsApplyToThisMachine(Vestige::Test::gatedPreset());
    double load = 0.0;
    std::ifstream("/proc/loadavg") >> load;
    for (const bool mirrored : {false, true})
    {
        const TakesDatabase takes(reading ? 60 : 4, 400.0f / 30.0f, mirrored);
        std::vector<double> micros;
        walkAbout(takes, reading ? 3000 : 60, [&](const MotionMatcher& matcher)
        {
            micros.push_back(static_cast<double>(matcher.getSearchTimeMicros()));
        });
        micros.erase(micros.begin(), micros.begin() + static_cast<long>(micros.size() / 10));
        std::sort(micros.begin(), micros.end());
        const double p50 = micros[micros.size() / 2];
        const double p99 = micros[micros.size() * 99 / 100];
        std::cout << "[ BENCH    ] motion search, " << takes.database->getFrameCount() << " frames x "
                  << takes.database->getFeatureCount() << " features, " << micros.size()
                  << " searches, load " << load << (reading ? "" : ", not a reading: a debug build")
                  << "\n[ BENCH    ]   p50 " << p50 << " us (budget 50)\n[ BENCH    ]   p99 " << p99
                  << " us\n[ BENCH    ]   max " << micros.back() << " us" << std::endl;
        if (reading && isReferenceMachine)
        {
            EXPECT_LE(p50, 50.0);
        }
    }
}

// --- What build() cannot use ---

/// A clip of two keys that long.
static std::shared_ptr<AnimationClip> createClipOfLength(const std::string& name, float seconds)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = name;
    AnimationChannel place;
    place.jointIndex = 0;
    place.targetPath = AnimTargetPath::TRANSLATION;
    place.interpolation = AnimInterpolation::LINEAR;
    place.timestamps = {0.0f, seconds};
    place.values = {0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 2.0f};
    clip->m_channels = {place};
    clip->computeDuration();
    return clip;
}

static int warningsAbout(const std::string& text)
{
    int count = 0;
    for (const LogEntry& entry : Logger::getEntries())
    {
        count += entry.message.find(text) != std::string::npos ? 1 : 0;
    }
    return count;
}

TEST(MotionDatabaseTest, AClipThatIsTooLongIsLeftOut)
{
    const auto skeleton = createTestSkeleton();
    std::vector<AnimClipEntry> clips(5);
    clips[0].clip = createClipOfLength("a day", 86400.0f);
    clips[1].clip = createClipOfLength("for ever", 1.0f);
    clips[1].clip->m_duration = std::numeric_limits<float>::infinity();
    clips[2].clip = createRampClip(1.0f);
    clips[3].clip = createClipOfLength("one too many", 40.0f);
    clips[4].clip = createClipOfLength("a day", 1.0e6f);
    Logger::clearEntries();
    MotionDatabase db;
    db.build(footPositionSchema(), clips, *skeleton, 1000.0f, {{1, 2}});
    ASSERT_TRUE(db.isBuilt());
    EXPECT_EQ(db.getClipSpan(0).frameCount, 0);
    EXPECT_EQ(db.getClipSpan(1).frameCount, 0);
    EXPECT_NEAR(db.getClipSpan(2).frameCount, 1000, 1);
    EXPECT_EQ(db.getClipSpan(3).frameCount, 0) << "its mirrored frames count too";
    EXPECT_EQ(db.getFrameCount(), 2 * db.getClipSpan(2).frameCount);
    EXPECT_EQ(warningsAbout("\"a day\" is left out: it is longer"), 2);
    EXPECT_EQ(warningsAbout("\"for ever\" is left out"), 1);
    EXPECT_EQ(warningsAbout("\"one too many\" is left out"), 1);
}

TEST(MotionDatabaseTest, AClipWithABadKeyIsLeftOut)
{
    const auto skeleton = createTestSkeleton();
    const auto good = createRampClip(1.0f);
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(),
                            std::numeric_limits<float>::infinity(), 1.0e30f})
    {
        auto broken = createRampClip(1.0f);
        broken->m_name = "broken";
        broken->m_channels[0].values[31] = bad;
        std::vector<AnimClipEntry> clips(2);
        clips[0].clip = broken;
        clips[1].clip = good;
        Logger::clearEntries();
        MotionDatabase db;
        db.build(footPositionSchema(), clips, *skeleton);
        ASSERT_TRUE(db.isBuilt());
        EXPECT_EQ(warningsAbout("\"broken\" is left out"), 1);
        EXPECT_EQ(db.getClipSpan(0).frameCount, 0);
        EXPECT_EQ(db.getFrameCount(), db.getClipSpan(1).frameCount);
        const std::vector<float> query = rawFeatures(db, 5);
        const MotionSearchResult found = db.search(query.data());
        EXPECT_GE(found.frameIndex, 0) << "one bad key spoils every search";
        EXPECT_LT(found.cost, 1e-3f);
        clips.pop_back();
        MotionDatabase none;
        none.build(footPositionSchema(), clips, *skeleton);
        EXPECT_FALSE(none.isBuilt());
    }
}

// A bad number that none of the sampled poses shows breaks the drawn one all the same.
TEST(MotionDatabaseTest, ABadKeyIsFoundWhereverItIs)
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    const auto skeleton = createTestSkeleton();
    AnimationChannel turn;
    turn.jointIndex = 1;  // no joint hangs from it
    turn.targetPath = AnimTargetPath::ROTATION;
    turn.interpolation = AnimInterpolation::LINEAR;
    turn.timestamps = {0.0f, 1.0f};
    turn.values = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, NOT_A_NUMBER, 1.0f};
    AnimationChannel size = turn;
    size.targetPath = AnimTargetPath::SCALE;
    size.values = {1.0f, 1.0f, 1.0f, 1.0f, NOT_A_NUMBER, 1.0f};
    AnimationChannel between = size;  // frames are taken at 0.5 and 0.533 s
    between.timestamps = {0.0f, 0.505f, 0.51f, 0.515f, 1.0f};
    between.values.assign(15, 1.0f);
    AnimationChannel when = between;
    between.values[7] = NOT_A_NUMBER;
    when.timestamps[2] = NOT_A_NUMBER;
    AnimationChannel face = turn;
    face.jointIndex = -1;
    face.targetPath = AnimTargetPath::WEIGHTS;
    face.values = {0.0f, NOT_A_NUMBER};
    for (const AnimationChannel& bad : {turn, size, between, when, face})
    {
        std::vector<AnimClipEntry> clips(2);
        clips[0].clip = createRampClip(1.0f);
        clips[1].clip = createRampClip(1.0f);
        clips[0].clip->m_channels.push_back(bad);
        MotionDatabase db;
        db.build(footPositionSchema(), clips, *skeleton);
        EXPECT_EQ(db.getClipSpan(0).frameCount, 0) << static_cast<int>(bad.targetPath);
        EXPECT_GT(db.getClipSpan(1).frameCount, 0);
    }
    // Usable keys that multiply to a number no pose can have.
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createRampClip(1.0f);
    size.values.assign(6, 9.0e5f);
    size.jointIndex = 0;
    clips[0].clip->m_channels.push_back(size);
    size.jointIndex = 1;
    clips[0].clip->m_channels.push_back(size);
    MotionDatabase db;
    db.build(footPositionSchema(), clips, *skeleton);
    EXPECT_FALSE(db.isBuilt());
}

TEST(MotionDatabaseTest, AClipThatLeapsIsLeftOut)
{
    const auto skeleton = createTestSkeleton();
    std::vector<AnimClipEntry> clips(3);
    clips[0].clip = createRampClip(1.0f);
    clips[1].clip = createClipOfLength("a blink", 0.001f);  // one frame, 2 m
    clips[2].clip = createRampClip(1.0f);
    clips[2].clip->m_name = "a leap";
    std::vector<float>& way = clips[2].clip->m_channels[0].values;
    for (std::size_t z = 47; z < way.size(); z += 3)
    {
        way[z] += 5.0f;
    }
    Logger::clearEntries();
    MotionDatabase db;
    db.build(footPositionSchema(), clips, *skeleton);
    EXPECT_GT(db.getClipSpan(0).frameCount, 0);
    EXPECT_EQ(db.getClipSpan(1).frameCount, 0);
    EXPECT_EQ(db.getClipSpan(2).frameCount, 0);
    EXPECT_EQ(warningsAbout("\"a blink\" is left out: its first joint moves faster"), 1);
    EXPECT_EQ(warningsAbout("\"a leap\" is left out: its first joint moves faster"), 1);

    // The same leap is a stride for a model made in centimetres.
    auto large = std::make_shared<Skeleton>(*skeleton);
    for (Joint& joint : large->m_joints)
    {
        joint.localBindTransform[3] *= glm::vec4(glm::vec3(100.0f), 1.0f);
    }
    std::vector<AnimClipEntry> inCentimetres(1);
    inCentimetres[0].clip = createRampClip(1.0f);
    for (AnimationChannel& channel : inCentimetres[0].clip->m_channels)
    {
        for (float& value : channel.values)
        {
            value *= 100.0f;
        }
    }
    db.build(footPositionSchema(), inCentimetres, *large);
    EXPECT_GT(db.getClipSpan(0).frameCount, 0);
}

TEST(MotionDatabaseTest, ABuildThatThrowsIsReported)
{
    SharedMotionDatabase shared;
    EXPECT_FALSE(shared.isReady() || shared.hasFailed());
    shared.finish([]() -> std::shared_ptr<MotionDatabase> { throw std::bad_alloc(); });
    EXPECT_TRUE(shared.hasFailed());
    EXPECT_FALSE(shared.isReady());
    SharedMotionDatabase empty;
    empty.finish([]() { return std::make_shared<MotionDatabase>(); });
    EXPECT_TRUE(empty.hasFailed()) << "it holds no frames";
}

// --- Look-ahead and neighbours ---

TEST(MotionDatabaseTest, AClipThatEndsLooksAheadBetweenItsFrames)
{
    const auto skeleton = createTestSkeleton();
    FeatureSchema schema;
    schema.addTrajectorySample({0.05f, 1.0f, 1.0f});  // one and a half frames
    std::vector<AnimClipEntry> clips(1);
    clips[0].clip = createClipOfLength("ends", 1.02f);  // its last frame is at 1 s
    MotionDatabase db;
    db.build(schema, clips, *skeleton);
    ASSERT_EQ(db.getFrameCount(), 31);
    const float speed = 2.0f / 1.02f;
    EXPECT_NEAR(rawFeatures(db, 10)[1], 0.05f * speed, 1e-4f);
    EXPECT_NEAR(rawFeatures(db, 30)[1], 0.02f * speed, 1e-4f) << "to the clip's end, no further";
}

// The frame after a loop's last is its first.
TEST(MotionDatabaseTest, NeighboursGoRoundTheLoopPoint)
{
    const auto skeleton = createTestSkeleton();
    for (const bool mirrored : {false, true})
    {
        const auto db = buildLoopingDatabase(footPositionSchema(), createSwayingWalk(), *skeleton, true);
        const int count = db->getClipSpan(0).frameCount;
        const int first = mirrored ? count : 0;
        const int last = first + count - 1;
        const std::vector<float> beside = rawFeatures(*db, first + 6);
        MotionSearchResult found = db->search(beside.data(), 0, first + 5, 3);
        EXPECT_LT(found.currentFrameCost, 1e-4f) << "what is shown lies between two frames";
        const std::vector<float> start = rawFeatures(*db, first);
        found = db->search(start.data(), 0, last, 3);
        EXPECT_LT(found.currentFrameCost, 1e-4f) << "the first frame speaks for the last";
        EXPECT_GT(found.cost, 1e-4f);
        for (int next = 0; next < 3; ++next)
        {
            const std::vector<float> query = rawFeatures(*db, first + next);
            EXPECT_NE(db->search(query.data(), 0, last, 3).frameIndex, first + next);
        }
        const std::vector<float> end = rawFeatures(*db, last - 1);
        found = db->search(end.data(), 0, first, 3);
        EXPECT_NE(found.frameIndex, last - 1);
        EXPECT_LT(found.currentFrameCost, 1e-4f);
        // Fewer frames than the radius takes: every one of the clip's is left out.
        found = db->search(end.data(), 0, first, 2 * count);
        EXPECT_TRUE(found.frameIndex < first || found.frameIndex > last) << found.frameIndex;
    }
}

// With root motion on, the shown pose faces ahead whichever way its clip was made to go.
TEST(MotionMatcherTest, AClipThatGoesSidewaysSuitsItself)
{
    const auto skeleton = createTestSkeleton();
    for (const float angle : {0.0f, glm::half_pi<float>()})
    {
        const auto walk = createTurnedClip(*createWalkClip(2.0f), angle);
        auto db = std::make_shared<MotionDatabase>();
        std::vector<AnimClipEntry> clips(1);
        clips[0].clip = walk;
        db->build(FeatureSchema::createDefault(1, 2, 0), clips, *skeleton);
        SkeletonAnimator animator;
        animator.setSkeleton(skeleton);
        animator.addClip(walk);
        animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
        animator.playIndex(0);
        MotionMatcher matcher;
        matcher.setDatabase(db);
        matcher.setAnimator(&animator);
        matcher.restartFromPlaying();
        const float dt = 1.0f / 60.0f;
        int scored = 0;
        for (int i = 0; i < 60; ++i)
        {
            // The clip's own speed, so its look-ahead is what is wished.
            matcher.update(glm::vec2(0.0f, 1.0f), 1.75f, 0.0f, dt);
            animator.update(dt);
            matcher.applyPoseCorrections();
            if (i > 50 && matcher.getLastPlayingCost() < 1e29f)
            {
                ++scored;
                EXPECT_LT(matcher.getLastPlayingCost(), 0.5f) << "turned " << angle << ", frame " << i;
            }
        }
        EXPECT_GT(scored, 0);
    }
}

TEST(MotionMatcherTest, ALongFrameOwesOneSearch)
{
    const auto skeleton = createTestSkeleton();
    SkeletonAnimator animator;
    animator.setSkeleton(skeleton);
    animator.addClip(createRampClip(2.0f));
    MotionMatcher matcher;
    matcher.setDatabase(buildRampDatabase(*skeleton, 2.0f, false));
    matcher.setAnimator(&animator);
    const float dt = 1.0f / 60.0f;
    matcher.update(kNoInput, 0.0f, 0.0f, dt);
    EXPECT_EQ(matcher.getSearchCount(), 1u);
    matcher.update(kNoInput, 0.0f, 0.0f, 0.25f);
    EXPECT_EQ(matcher.getSearchCount(), 2u);
    matcher.update(kNoInput, 0.0f, 0.0f, dt);
    EXPECT_EQ(matcher.getSearchCount(), 2u) << "it makes up for the frames that were missed";
}
