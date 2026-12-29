// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gi_bake_setup.cpp
/// @brief Grid sizing for the editor's global-illumination bake
/// (3D_E-1062, finding D-19).
#include "renderer/gi_bake_setup.h"

#include <gtest/gtest.h>

using namespace Vestige;

TEST(GiBakeSetup, EmptySceneHasNoBounds)
{
    SceneRenderData data;
    AABB b;
    EXPECT_FALSE(sceneRenderBounds(data, b));
}

TEST(GiBakeSetup, BoundsUnionOpaqueAndTransparentItems)
{
    SceneRenderData data;
    SceneRenderData::RenderItem a{};
    a.worldBounds = AABB{glm::vec3(-5.0f, 0.0f, -2.0f), glm::vec3(1.0f, 3.0f, 2.0f)};
    SceneRenderData::RenderItem t{};
    t.worldBounds = AABB{glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(9.0f, 2.0f, 4.0f)};
    data.renderItems.push_back(a);
    data.transparentItems.push_back(t);

    AABB b;
    ASSERT_TRUE(sceneRenderBounds(data, b));
    EXPECT_EQ(b.min, glm::vec3(-5.0f, -1.0f, -2.0f));
    EXPECT_EQ(b.max, glm::vec3(9.0f, 3.0f, 4.0f));
}

TEST(GiBakeSetup, GridCoversBoundsWithMarginAtAboutTwoMetres)
{
    const AABB bounds{glm::vec3(0.0f), glm::vec3(20.0f, 4.0f, 10.0f)};
    const SHGridConfig g = makeSHGridConfigForBounds(bounds);
    EXPECT_LE(g.worldMin.x, bounds.min.x);
    EXPECT_GE(g.worldMax.z, bounds.max.z);
    EXPECT_GE(g.resolution.x, 10);
    EXPECT_LE(g.resolution.x, kGiBakeMaxProbesPerAxis);
    EXPECT_GE(g.resolution.y, 2);
}

TEST(GiBakeSetup, ProbesStandNoFurtherApartThanAskedBelowTheCap_1654)
{
    for (const float width : {0.5f, 4.0f, 11.0f, 20.0f, 25.9f})
    {
        const SHGridConfig g = makeSHGridConfigForBounds(
            AABB{glm::vec3(0.0f), glm::vec3(width)});
        ASSERT_LE(g.resolution.x, kGiBakeMaxProbesPerAxis);
        const float spacing = (g.worldMax.x - g.worldMin.x) / static_cast<float>(g.resolution.x - 1);
        EXPECT_LE(spacing, kGiBakeProbeSpacing) << width << " m wide";
    }
}

TEST(GiBakeSetup, HugeSceneStaysUnderTheProbeCap)
{
    const AABB bounds{glm::vec3(0.0f), glm::vec3(5000.0f, 100.0f, 5000.0f)};
    const SHGridConfig g = makeSHGridConfigForBounds(bounds);
    EXPECT_LE(g.resolution.x, kGiBakeMaxProbesPerAxis);
    EXPECT_LE(g.resolution.z, kGiBakeMaxProbesPerAxis);
    EXPECT_GE(g.resolution.x, 2);
}
