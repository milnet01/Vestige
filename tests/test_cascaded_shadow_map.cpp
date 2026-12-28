// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cascaded_shadow_map.cpp
/// @brief Unit tests for cascaded shadow map frustum splitting and matrix computation.
#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "core/event_bus.h"
#include "renderer/camera.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/debug_draw.h"
#include "renderer/light.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "scene/scene.h"

#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "shader_parity_helpers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

// =============================================================================
// Split distance tests
// =============================================================================

TEST(CascadedShadowMapTest, SplitDistancesMonotonicallyIncreasing)
{
    auto splits = CascadedShadowMap::computeSplitDistances(0.1f, 150.0f, 4, 0.5f);
    ASSERT_EQ(splits.size(), 4u);

    EXPECT_GT(splits[0], 0.1f);
    for (size_t i = 1; i < splits.size(); i++)
    {
        EXPECT_GT(splits[i], splits[i - 1]);
    }
}

TEST(CascadedShadowMapTest, SplitDistancesWithinRange)
{
    float near = 0.1f;
    float far = 200.0f;
    auto splits = CascadedShadowMap::computeSplitDistances(near, far, 4, 0.5f);

    for (float s : splits)
    {
        EXPECT_GE(s, near);
        EXPECT_LE(s, far);
    }
}

TEST(CascadedShadowMapTest, LastSplitEqualsFarPlane)
{
    auto splits = CascadedShadowMap::computeSplitDistances(0.1f, 100.0f, 4, 0.5f);
    EXPECT_FLOAT_EQ(splits.back(), 100.0f);
}

TEST(CascadedShadowMapTest, PureLinearSplits)
{
    float near = 1.0f;
    float far = 100.0f;
    auto splits = CascadedShadowMap::computeSplitDistances(near, far, 4, 0.0f);

    // Linear: near + (far - near) * (i+1)/N
    for (int i = 0; i < 4; i++)
    {
        float expected = near + (far - near) * static_cast<float>(i + 1) / 4.0f;
        EXPECT_NEAR(splits[static_cast<size_t>(i)], expected, 0.001f);
    }
}

TEST(CascadedShadowMapTest, PureLogarithmicSplits)
{
    float near = 1.0f;
    float far = 100.0f;
    auto splits = CascadedShadowMap::computeSplitDistances(near, far, 4, 1.0f);

    // Logarithmic: near * (far/near)^((i+1)/N)
    for (int i = 0; i < 4; i++)
    {
        float p = static_cast<float>(i + 1) / 4.0f;
        float expected = near * std::pow(far / near, p);
        EXPECT_NEAR(splits[static_cast<size_t>(i)], expected, 0.001f);
    }
}

TEST(CascadedShadowMapTest, LogarithmicFrontLoaded)
{
    float near = 0.1f;
    float far = 150.0f;
    auto logSplits = CascadedShadowMap::computeSplitDistances(near, far, 4, 1.0f);
    auto linSplits = CascadedShadowMap::computeSplitDistances(near, far, 4, 0.0f);

    // Logarithmic puts more resolution near the camera (smaller first split)
    EXPECT_LT(logSplits[0], linSplits[0]);
}

TEST(CascadedShadowMapTest, SingleCascadeSplit)
{
    auto splits = CascadedShadowMap::computeSplitDistances(0.1f, 100.0f, 1, 0.5f);
    ASSERT_EQ(splits.size(), 1u);
    EXPECT_FLOAT_EQ(splits[0], 100.0f);
}

TEST(CascadedShadowMapTest, CascadeCountConfigurations)
{
    for (int n = 1; n <= 4; n++)
    {
        auto splits = CascadedShadowMap::computeSplitDistances(0.1f, 100.0f, n, 0.5f);
        EXPECT_EQ(static_cast<int>(splits.size()), n);
    }
}

// =============================================================================
// Frustum corner tests
// =============================================================================

TEST(CascadedShadowMapTest, FrustumCornersCount)
{
    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 0.0f, 5.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 100.0f);

    auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);
    EXPECT_EQ(corners.size(), 8u);
}

TEST(CascadedShadowMapTest, FrustumCornersAreFinite)
{
    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 0.0f, 5.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 10.0f);

    auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);

    for (const auto& c : corners)
    {
        EXPECT_FALSE(std::isnan(c.x));
        EXPECT_FALSE(std::isnan(c.y));
        EXPECT_FALSE(std::isnan(c.z));
        EXPECT_FALSE(std::isinf(c.x));
        EXPECT_FALSE(std::isinf(c.y));
        EXPECT_FALSE(std::isinf(c.z));
    }
}

TEST(CascadedShadowMapTest, FrustumCornersFormNonZeroVolume)
{
    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 0.0f, 5.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 10.0f);

    auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);

    glm::vec3 bboxMin(std::numeric_limits<float>::max());
    glm::vec3 bboxMax(std::numeric_limits<float>::lowest());
    for (const auto& c : corners)
    {
        bboxMin = glm::min(bboxMin, c);
        bboxMax = glm::max(bboxMax, c);
    }

    glm::vec3 extent = bboxMax - bboxMin;
    EXPECT_GT(extent.x, 0.0f);
    EXPECT_GT(extent.y, 0.0f);
    EXPECT_GT(extent.z, 0.0f);
}

TEST(CascadedShadowMapTest, NarrowFrustumSmallerThanWideFrustum)
{
    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 0.0f, 5.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));

    glm::mat4 narrowProj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 5.0f);
    glm::mat4 wideProj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 50.0f);

    auto narrowCorners = CascadedShadowMap::computeFrustumCorners(narrowProj * view);
    auto wideCorners = CascadedShadowMap::computeFrustumCorners(wideProj * view);

    auto computeVolume = [](const std::array<glm::vec3, 8>& corners) -> float
    {
        glm::vec3 mn(std::numeric_limits<float>::max());
        glm::vec3 mx(std::numeric_limits<float>::lowest());
        for (const auto& c : corners)
        {
            mn = glm::min(mn, c);
            mx = glm::max(mx, c);
        }
        glm::vec3 ext = mx - mn;
        return ext.x * ext.y * ext.z;
    };

    EXPECT_LT(computeVolume(narrowCorners), computeVolume(wideCorners));
}

// =============================================================================
// Light-space matrix tests
// =============================================================================

TEST(CascadedShadowMapTest, CascadeMatrixEncompassesFrustum)
{
    DirectionalLight light;
    light.direction = glm::vec3(-0.2f, -1.0f, -0.3f);

    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 5.0f, 10.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 20.0f);

    auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);
    glm::mat4 cascadeMatrix = CascadedShadowMap::computeCascadeMatrix(light, corners, 2048);

    // All frustum corners should project inside the cascade's NDC [-1,1]
    for (const auto& corner : corners)
    {
        glm::vec4 clip = cascadeMatrix * glm::vec4(corner, 1.0f);
        glm::vec3 ndc = glm::vec3(clip) / clip.w;

        // Allow a small margin for texel snapping
        EXPECT_GE(ndc.x, -1.1f) << "Corner outside left: " << ndc.x;
        EXPECT_LE(ndc.x,  1.1f) << "Corner outside right: " << ndc.x;
        EXPECT_GE(ndc.y, -1.1f) << "Corner outside bottom: " << ndc.y;
        EXPECT_LE(ndc.y,  1.1f) << "Corner outside top: " << ndc.y;
    }
}

// 3D_E-1629: the depth range handed to glm::ortho was mirrored, so a small
// slice (cascade 0 close to the camera) lay outside it and drew unshadowed.
TEST(CascadedShadowMapTest, EveryCornerOfASmallSliceIsInsideTheDepthRange)
{
    const std::pair<float, float> slices[] = {{0.1f, 0.6f}, {0.1f, 2.0f}, {2.0f, 5.0f},
                                              {40.0f, 150.0f}};
    const glm::vec3 suns[] = {{0.0f, -1.0f, 0.0f}, {-0.2f, -1.0f, -0.3f}, {0.9f, -0.3f, 0.2f}};
    const glm::mat4 view = glm::lookAt(glm::vec3(3.0f, 1.7f, -4.0f), glm::vec3(0.0f, 1.0f, 0.0f),
                                       glm::vec3(0.0f, 1.0f, 0.0f));
    for (const auto& [nearDepth, farDepth] : slices)
    {
        const glm::mat4 proj =
            glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, nearDepth, farDepth);
        const auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);
        for (const glm::vec3& sun : suns)
        {
            DirectionalLight light;
            light.direction = sun;
            const glm::mat4 cascade =
                CascadedShadowMap::computeCascadeMatrix(light, corners, 2048);
            for (const glm::vec3& corner : corners)
            {
                const float depth = (cascade * glm::vec4(corner, 1.0f)).z;
                EXPECT_GE(depth, -1.0f) << "slice " << nearDepth << " to " << farDepth;
                EXPECT_LE(depth, 1.0f) << "slice " << nearDepth << " to " << farDepth;
            }
            // Farther along the light is deeper.
            const glm::vec3 lit = corners[0] + glm::normalize(sun) * 0.1f;
            EXPECT_GT((cascade * glm::vec4(lit, 1.0f)).z,
                      (cascade * glm::vec4(corners[0], 1.0f)).z);
        }
    }
}

TEST(CascadedShadowMapTest, CascadeMatrixIsInvertible)
{
    DirectionalLight light;
    light.direction = glm::vec3(0.0f, -1.0f, 0.0f);

    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 0.0f, 5.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 10.0f);

    auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);
    glm::mat4 cascadeMatrix = CascadedShadowMap::computeCascadeMatrix(light, corners, 2048);

    const float det = glm::determinant(cascadeMatrix);
    EXPECT_TRUE(std::isfinite(det) && det != 0.0f) << "determinant " << det;
}

TEST(CascadedShadowMapTest, CloserCascadeHasHigherTexelDensity)
{
    DirectionalLight light;
    light.direction = glm::vec3(-0.2f, -1.0f, -0.3f);

    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 5.0f, 10.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));

    // Near cascade: 0.1 to 5
    glm::mat4 nearProj = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 5.0f);
    auto nearCorners = CascadedShadowMap::computeFrustumCorners(nearProj * view);
    glm::mat4 nearMatrix = CascadedShadowMap::computeCascadeMatrix(light, nearCorners, 2048);

    // Far cascade: 50 to 150
    glm::mat4 farProj = glm::perspective(glm::radians(45.0f), 1.0f, 50.0f, 150.0f);
    auto farCorners = CascadedShadowMap::computeFrustumCorners(farProj * view);
    glm::mat4 farMatrix = CascadedShadowMap::computeCascadeMatrix(light, farCorners, 2048);

    // Near cascade should have larger scale (more texels per world unit)
    glm::vec4 testDir(1.0f, 0.0f, 0.0f, 0.0f);
    float nearScale = glm::length(glm::vec3(nearMatrix * testDir));
    float farScale = glm::length(glm::vec3(farMatrix * testDir));

    EXPECT_GT(nearScale, farScale);
}

// 3D_E-0874 lane-04: the texel-grid snap of the origin only holds still if
// the texel size does too. A camera turning in place gives the same frustum
// shape every frame, so the cascade's width must not move by float noise.
TEST(CascadedShadowMapTest, TurningCameraKeepsTheCascadeWidthExactly)
{
    DirectionalLight light;
    // Straight down: the light's rotation is then exact (0 and +-1 only), so
    // the matrix scale below is the cascade width and nothing else.
    light.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 12.0f);
    const glm::vec3 eye(3.0f, 1.7f, -4.0f);

    float firstScale = 0.0f;
    for (int step = 0; step < 36; ++step)
    {
        const float yaw = glm::radians(10.0f * static_cast<float>(step) + 0.37f);
        const glm::vec3 forward(std::cos(yaw), -0.1f, std::sin(yaw));
        glm::mat4 view = glm::lookAt(eye, eye + forward, glm::vec3(0.0f, 1.0f, 0.0f));
        auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);
        glm::mat4 m = CascadedShadowMap::computeCascadeMatrix(light, corners, 2048);
        // Row 0 of the 3x3 is the ortho x scale (1 / radius) times a row of
        // the light's rotation, so its length is 1 / radius.
        const float scale = glm::length(glm::vec3(m[0][0], m[1][0], m[2][0]));
        if (step == 0)
        {
            firstScale = scale;
        }
        EXPECT_EQ(scale, firstScale) << "yaw step " << step;
    }
}

TEST(CascadedShadowMapTest, VerticalLightDirectionDoesNotDegenerate)
{
    DirectionalLight light;
    light.direction = glm::vec3(0.0f, -1.0f, 0.0f);

    glm::mat4 view = glm::lookAt(
        glm::vec3(0.0f, 5.0f, 10.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 1.0f, 20.0f);

    auto corners = CascadedShadowMap::computeFrustumCorners(proj * view);
    glm::mat4 cascadeMatrix = CascadedShadowMap::computeCascadeMatrix(light, corners, 2048);

    const float det = glm::determinant(cascadeMatrix);
    EXPECT_TRUE(std::isfinite(det) && det != 0.0f) << "determinant " << det;
}

// =============================================================================
// Split boundary tests
// =============================================================================

// Slice 18 Ts4: dropped `SplitsAdjacentCascadesAreContiguous` — strict
// monotonic increase is already pinned by
// `SplitDistancesMonotonicallyIncreasing` above, and the range pin
// (`SplitDistancesWithinRange`) together with monotonic-increase
// implies "contiguous adjacent splits". All three would flip together.

TEST(CascadedShadowMapTest, LambdaBlendsBetweenLinearAndLog)
{
    float near = 0.1f;
    float far = 150.0f;
    auto logSplits = CascadedShadowMap::computeSplitDistances(near, far, 4, 1.0f);
    auto linSplits = CascadedShadowMap::computeSplitDistances(near, far, 4, 0.0f);
    auto blendSplits = CascadedShadowMap::computeSplitDistances(near, far, 4, 0.5f);

    // Blended splits should be between linear and logarithmic (for first split)
    float minFirst = std::min(logSplits[0], linSplits[0]);
    float maxFirst = std::max(logSplits[0], linSplits[0]);
    EXPECT_GE(blendSplits[0], minFirst - 0.001f);
    EXPECT_LE(blendSplits[0], maxFirst + 0.001f);
}

// =============================================================================
// Bake shadow volume (3D_E-0731)
// =============================================================================

// A probe bake renders from positions all over the scene, so its one shadow
// volume must contain the whole box it is fitted to: a corner outside the
// volume is a receiver the bake treats as unshadowed.
TEST(CascadedShadowMapTest, BoundsMatrixContainsEveryCornerOfTheBox)
{
    DirectionalLight light;
    light.direction = glm::normalize(glm::vec3(-0.4f, -1.0f, 0.3f));

    AABB box;                                  // a long, low courtyard
    box.min = glm::vec3(-15.0f, -0.5f, -40.0f);
    box.max = glm::vec3(15.0f, 8.0f, 20.0f);

    const glm::mat4 m = CascadedShadowMap::computeBoundsMatrix(light, box, 2048);

    for (int i = 0; i < 8; i++)
    {
        const glm::vec3 corner((i & 1) ? box.max.x : box.min.x,
                               (i & 2) ? box.max.y : box.min.y,
                               (i & 4) ? box.max.z : box.min.z);
        const glm::vec4 clip = m * glm::vec4(corner, 1.0f);
        EXPECT_GE(clip.x, -1.0f) << "corner " << i;
        EXPECT_LE(clip.x, 1.0f) << "corner " << i;
        EXPECT_GE(clip.y, -1.0f) << "corner " << i;
        EXPECT_LE(clip.y, 1.0f) << "corner " << i;
        EXPECT_GE(clip.z, -1.0f) << "corner " << i;
        EXPECT_LE(clip.z, 1.0f) << "corner " << i;
    }

    // And it is fitted, not merely huge: a point three box-lengths away is outside.
    const glm::vec4 far = m * glm::vec4(0.0f, 0.0f, 250.0f, 1.0f);
    EXPECT_TRUE(std::abs(far.x) > 1.0f || std::abs(far.y) > 1.0f || std::abs(far.z) > 1.0f);
}

// =============================================================================
// Staggered cascade rebuilds (3D_E-0029) and the casters-per-cascade statistic
// =============================================================================

TEST(CascadedShadowMapTest, NearCascadesRebuildEveryFrameFarOnesInTurn)
{
    // After the first four frames, cascade 2 rebuilds on frames 0 mod 4 and
    // cascade 3 on frames 2 mod 4; cascades 0 and 1 rebuild every frame.
    for (uint32_t frame = 5; frame <= 12; ++frame)
    {
        EXPECT_TRUE(CascadedShadowMap::rebuildsOnFrame(0, 4, frame, false));
        EXPECT_TRUE(CascadedShadowMap::rebuildsOnFrame(1, 4, frame, false));
        EXPECT_EQ(CascadedShadowMap::rebuildsOnFrame(2, 4, frame, false), frame % 4 == 0);
        EXPECT_EQ(CascadedShadowMap::rebuildsOnFrame(3, 4, frame, false), frame % 4 == 2);
    }
}

TEST(CascadedShadowMapTest, EveryCascadeRebuildsOnTheFirstFrames)
{
    for (uint32_t frame = 1; frame <= 4; ++frame)
    {
        for (int c = 0; c < 4; ++c)
        {
            EXPECT_TRUE(CascadedShadowMap::rebuildsOnFrame(c, 4, frame, false));
        }
    }
}

TEST(CascadedShadowMapTest, BakeRebuildsCascadeZeroOnly)
{
    EXPECT_TRUE(CascadedShadowMap::rebuildsOnFrame(0, 4, 8, true));
    for (int c = 1; c < 4; ++c)
    {
        EXPECT_FALSE(CascadedShadowMap::rebuildsOnFrame(c, 4, 8, true));
    }
}

TEST(CascadedShadowMapTest, CastersPerCascadeCountsOnlyRebuiltCascades)
{
    // Frame 6: cascades 0, 1 and 3 drew 30 casters between them; 2 skipped.
    EXPECT_EQ(CascadedShadowMap::castersPerRebuiltCascade(30, 4, 6, false), 10);
    // Frame 7: only cascades 0 and 1 drew.
    EXPECT_EQ(CascadedShadowMap::castersPerRebuiltCascade(30, 4, 7, false), 15);
    // First frames: all four drew.
    EXPECT_EQ(CascadedShadowMap::castersPerRebuiltCascade(40, 4, 1, false), 10);
    // A bake draws cascade 0 only.
    EXPECT_EQ(CascadedShadowMap::castersPerRebuiltCascade(12, 4, 0, true), 12);
    EXPECT_EQ(CascadedShadowMap::castersPerRebuiltCascade(12, 0, 6, false), 0);
}

// =============================================================================
// Cascade light-volume culling (vegetation casters, 3D_E-1166)
// =============================================================================

namespace
{
// Axis-aligned orthographic cascade: clip x = world x / 10, clip y = world y / 10.
const glm::mat4 kAxisCascade = glm::ortho(-10.0f, 10.0f, -10.0f, 10.0f, -50.0f, 50.0f);

AABB box(const glm::vec3& lo, const glm::vec3& hi)
{
    return AABB{lo, hi};
}
} // namespace

TEST(CascadedShadowMapTest, BoundsInsideCascadeOverlap)
{
    EXPECT_TRUE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box(glm::vec3(-1.0f), glm::vec3(1.0f))));
}

TEST(CascadedShadowMapTest, BoundsBesideCascadeAreCulled)
{
    EXPECT_FALSE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({11.0f, 0.0f, 0.0f}, {12.0f, 1.0f, 1.0f})));
    EXPECT_FALSE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({-12.0f, 0.0f, 0.0f}, {-11.0f, 1.0f, 1.0f})));
    EXPECT_FALSE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({0.0f, 10.5f, 0.0f}, {1.0f, 30.0f, 1.0f})));
}

TEST(CascadedShadowMapTest, BoundsStraddlingOrTouchingAnEdgeOverlap)
{
    EXPECT_TRUE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({9.0f, 0.0f, 0.0f}, {12.0f, 1.0f, 1.0f})));
    EXPECT_TRUE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({10.0f, 0.0f, 0.0f}, {11.0f, 1.0f, 1.0f})));
}

TEST(CascadedShadowMapTest, BoundsOutsideDepthRangeAreNotCulled)
{
    // The shadow pass clamps depth, so a caster in front of the near plane or
    // past the far plane still draws.
    EXPECT_TRUE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({0.0f, 0.0f, 500.0f}, {1.0f, 1.0f, 501.0f})));
    EXPECT_TRUE(CascadedShadowMap::boundsOverlapCascadeXY(
        kAxisCascade, box({0.0f, 0.0f, -501.0f}, {1.0f, 1.0f, -500.0f})));
}

TEST(CascadedShadowMapTest, BoundsCullMatchesProjectedCornersOnTiltedCascade)
{
    DirectionalLight light;
    light.direction = glm::normalize(glm::vec3(-0.3f, -1.0f, -0.2f));
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 2.0f, 0.0f),
                                       glm::vec3(10.0f, 2.0f, 5.0f),
                                       glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 15.0f);
    const glm::mat4 cascade = CascadedShadowMap::computeCascadeMatrix(
        light, CascadedShadowMap::computeFrustumCorners(proj * view), 2048);

    // The culling test must agree exactly with the clip-space X/Y extent of the
    // box's eight corners (an orthographic matrix maps the box to that extent).
    uint32_t seed = 12345u;
    auto next = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
    };
    int kept = 0;
    int culled = 0;
    for (int i = 0; i < 2000; ++i)
    {
        const glm::vec3 centre(next() * 80.0f - 40.0f, next() * 40.0f - 20.0f,
                               next() * 80.0f - 40.0f);
        const glm::vec3 half(next() * 6.0f, next() * 6.0f, next() * 6.0f);
        const AABB b{centre - half, centre + half};

        glm::vec2 lo(std::numeric_limits<float>::max());
        glm::vec2 hi(std::numeric_limits<float>::lowest());
        for (int c = 0; c < 8; ++c)
        {
            const glm::vec3 p((c & 1) ? b.max.x : b.min.x, (c & 2) ? b.max.y : b.min.y,
                              (c & 4) ? b.max.z : b.min.z);
            const glm::vec4 clip = cascade * glm::vec4(p, 1.0f);
            lo = glm::min(lo, glm::vec2(clip));
            hi = glm::max(hi, glm::vec2(clip));
        }
        const bool expected = !(lo.x > 1.0f || hi.x < -1.0f || lo.y > 1.0f || hi.y < -1.0f);
        // Skip boxes within float noise of a slab edge.
        const float margin = std::min({std::abs(lo.x - 1.0f), std::abs(hi.x + 1.0f),
                                       std::abs(lo.y - 1.0f), std::abs(hi.y + 1.0f)});
        if (margin < 1.0e-4f)
        {
            continue;
        }
        EXPECT_EQ(CascadedShadowMap::boundsOverlapCascadeXY(cascade, b), expected)
            << "box " << i;
        (expected ? kept : culled)++;
    }
    // Both outcomes must actually be exercised.
    EXPECT_GT(kept, 50);
    EXPECT_GT(culled, 50);
}

// =============================================================================
// A skipped cascade's split stays in lockstep with its matrix (3D_E-1287, C-498)
// =============================================================================

class CascadedShadowMapGLTest : public Vestige::Test::GLTestFixture {};

// A cascade whose update-mask bit is clear keeps the matrix built for the view
// depths it covered then. The shader picks a cascade by the splits, so while
// SDSM bounds move the splits, every skipped cascade must still be picked only
// for depths inside the range its matrix was built for.
TEST_F(CascadedShadowMapGLTest, SkippedCascadeIsPickedOnlyInsideTheRangeItsMatrixCovers)
{
    CascadedShadowConfig cfg;
    cfg.resolution = 64;   // the depth layers are never drawn here
    CascadedShadowMap csm(cfg);
    DirectionalLight light;
    Camera camera;
    const float aspect = 16.0f / 9.0f;
    const int count = cfg.cascadeCount;

    // The view-depth range the shader selects cascade c for.
    auto rangeOf = [&csm](int c) {
        const float nearDepth = (c == 0) ? 0.0f : csm.getCascadeSplit(c - 1);
        return std::make_pair(nearDepth, csm.getCascadeSplit(c));
    };

    csm.update(light, camera, aspect);   // every cascade built
    std::vector<std::pair<float, float>> built;
    for (int c = 0; c < count; ++c)
    {
        built.push_back(rangeOf(c));
    }

    // Depth bounds that jump both nearer and farther, so splits move both ways.
    const std::pair<float, float> bounds[] = {
        {20.0f, 140.0f}, {1.0f, 15.0f}, {30.0f, 60.0f}, {2.0f, 40.0f}};
    for (uint32_t frame = 5; frame <= 16; ++frame)
    {
        const auto& b = bounds[frame % 4];
        csm.setDepthBounds(b.first, b.second);
        uint32_t mask = 0;
        for (int c = 0; c < count; ++c)
        {
            if (CascadedShadowMap::rebuildsOnFrame(c, count, frame, false))
            {
                mask |= CascadedShadowMap::cascadeBit(c);
            }
        }
        csm.update(light, camera, aspect, mask);

        for (int c = 0; c < count; ++c)
        {
            const auto now = rangeOf(c);
            if ((mask & CascadedShadowMap::cascadeBit(c)) != 0)
            {
                EXPECT_LT(now.first, now.second)
                    << "rebuilt cascade " << c << " has an empty range, frame " << frame;
                built[static_cast<size_t>(c)] = now;
                continue;
            }
            const auto& then = built[static_cast<size_t>(c)];
            EXPECT_GE(now.first, then.first)
                << "skipped cascade " << c << " picked nearer than its matrix covers, frame "
                << frame;
            EXPECT_LE(now.second, then.second)
                << "skipped cascade " << c << " picked farther than its matrix covers, frame "
                << frame;
        }
    }
}

// 3D_E-1376: a skipped cascade can keep a matrix that does not reach back to
// the seam. Its map reads as lit there, so blending it in faded real shadows.
TEST_F(CascadedShadowMapGLTest, SeamBlendsOnlyWithACascadeThatHoldsThePoint)
{
    // The shipped blend over two stand-in cascades: the first says shadowed,
    // the second lit.
    const std::string scene = Vestige::Test::readShaderFile("scene.frag.glsl");
    std::string shader =
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "const int u_cascadeCount = 2;\n"
        "const float u_cascadeSplits[4] = float[4](10.0, 100.0, 0.0, 0.0);\n"
        "const vec3 v_fragPosition = vec3(0.5, 0.0, 0.0);\n"
        "uniform float v_viewDepth;\n"
        "uniform float u_nextCascadeScale;\n"
        "mat4 u_cascadeLightSpaceMatrices[4];\n"
        "float calcShadowForCascade(int cascade, vec3 normal, vec3 lightDir)"
        " { return cascade == 0 ? 1.0 : 0.0; }\n";
    for (const char* name : {"getCascadeIndex", "cascadeCovers", "calcShadow"})
    {
        shader += Vestige::Test::extractGlslFunction(scene, name) + "\n";
    }
    shader +=
        "void main()\n"
        "{\n"
        "    for (int i = 0; i < 4; i++) u_cascadeLightSpaceMatrices[i] = mat4(1.0);\n"
        "    u_cascadeLightSpaceMatrices[1] ="
        " mat4(mat3(u_nextCascadeScale));\n"
        "    outColor = vec4(calcShadow(vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0)));\n"
        "}\n";
    Vestige::Test::ShaderProgram program(shader);
    ASSERT_TRUE(program.valid());

    const auto shadowAt = [&program](float viewDepth, float nextCascadeScale)
    {
        return program.run({{"v_viewDepth", viewDepth},
                            {"u_nextCascadeScale", nextCascadeScale}}).r;
    };
    // The blend runs over the last fifth of the first cascade: 8 to 10.
    EXPECT_NEAR(shadowAt(5.0f, 1.0f), 1.0f, 1e-4f);
    EXPECT_NEAR(shadowAt(9.5f, 1.0f), 0.25f, 1e-4f) << "the seam is no longer blended";
    EXPECT_NEAR(shadowAt(9.5f, 4.0f), 1.0f, 1e-4f)
        << "a map that does not hold the point faded the shadow";
}

// =============================================================================
// Casters between the sun and a cascade (3D_E-1629)
// =============================================================================

// The shadow pass clamps depth, so a roof far above the view must still land in
// the map. It was culled against the cascade's near plane instead.
TEST_F(CascadedShadowMapGLTest, CasterFarTowardTheSunIsDrawnIntoTheCascade)
{
    // llvmpipe keeps process-lifetime pipe state from the first draw: not ours.
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    // Lines an earlier test queued and never drew must not reach this test.
    DebugDraw().flush(glm::mat4(1.0f));
    std::string assets = VESTIGE_SHADER_DIR;
    assets = assets.substr(0, assets.rfind('/'));
    EventBus bus;
    Renderer renderer(bus);
    ASSERT_TRUE(renderer.loadShaders(assets));
    renderer.initFramebuffers(256, 256, 1);

    Material material;
    Mesh roof = Mesh::createCube();
    SceneRenderData data;
    data.hasDirectionalLight = true;
    data.directionalLight.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    SceneRenderData::RenderItem item{};
    item.mesh = &roof;
    item.material = &material;
    item.entityId = 1;
    const Camera camera(glm::vec3(0.0f, 1.7f, 0.0f), -90.0f, 0.0f);

    // Texels of cascade 0 (rebuilt every frame) that hold a caster.
    const auto shadowedTexels = [&](const glm::vec3& centre)
    {
        const glm::vec3 half(200.0f, 0.5f, 200.0f);
        item.worldMatrix = glm::scale(glm::translate(glm::mat4(1.0f), centre), half * 2.0f);
        item.worldBounds = AABB{centre - half, centre + half};
        data.renderItems.assign(1, item);
        // The first frames after start-up skip culling.
        do
        {
            renderer.beginFrame();
            renderer.renderScene(data, camera, 1.0f);
            renderer.endFrame();
        } while (renderer.isWarmingUp());
        renderer.beginFrame();
        renderer.renderScene(data, camera, 1.0f);
        const GLuint texture = renderer.getCascadedShadowMap()->depthTextureArray();
        const int size = renderer.getCascadedShadowMap()->getConfig().resolution;
        std::vector<float> depth(static_cast<size_t>(size) * static_cast<size_t>(size));
        glGetTextureSubImage(texture, 0, 0, 0, 0, size, size, 1, GL_DEPTH_COMPONENT, GL_FLOAT,
                             static_cast<GLsizei>(depth.size() * sizeof(float)), depth.data());
        renderer.endFrame();
        return std::count_if(depth.begin(), depth.end(), [](float d) { return d < 0.999f; });
    };

    EXPECT_GT(shadowedTexels(glm::vec3(0.0f, 5000.0f, 0.0f)), 0)
        << "a roof 5 km up, over the whole view, cast no shadow";
    EXPECT_EQ(shadowedTexels(glm::vec3(3000.0f, 5000.0f, 0.0f)), 0)
        << "a caster beside the cascade was drawn into it";
}
