// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_lod_scale.cpp
/// @brief 3D_E-1191 — the LOD-range scale reaches terrain node selection
///        (a larger scale selects finer nodes, a smaller one coarser).

#include "gl_test_fixture.h"

#include "environment/terrain.h"
#include "renderer/camera.h"

#include <gtest/gtest.h>

#include <vector>

namespace Vestige
{
namespace
{

class TerrainLodScaleTest : public Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_config.width = 513;
        m_config.depth = 513;
        ASSERT_TRUE(m_terrain.initialize(m_config));
    }

    TerrainConfig m_config;
    Terrain m_terrain;
};

TEST_F(TerrainLodScaleTest, LodScaleReachesNodeSelection_1191)
{
    Camera camera;
    // At a corner of the terrain (origin is that corner), looking diagonally
    // across it, so visible nodes sit at many distances. Nodes under the
    // camera always subdivide, so compare several heights.
    camera.setYaw(45.0f);
    camera.setPitch(-15.0f);
    bool finerSomewhere = false;
    int heightsSeen = 0;
    for (float height : {5.0f, 15.0f, 30.0f, 60.0f})
    {
        camera.setPosition(m_config.origin + glm::vec3(2.0f, height, 2.0f));
        std::vector<TerrainDrawNode> full;
        std::vector<TerrainDrawNode> defaulted;
        std::vector<TerrainDrawNode> finer;
        m_terrain.selectNodes(camera, 1.0f, full, 1.0f);
        m_terrain.selectNodes(camera, 1.0f, defaulted);
        // At the default ranges this small terrain subdivides only the nodes
        // under the camera, so a smaller scale cannot select fewer; a larger
        // one must select more, which proves the scale reaches node selection.
        m_terrain.selectNodes(camera, 1.0f, finer, 8.0f);

        if (full.empty())
        {
            continue;  // terrain out of view from this height
        }
        ++heightsSeen;
        EXPECT_EQ(full.size(), defaulted.size()) << "height " << height;
        EXPECT_GE(finer.size(), full.size()) << "height " << height;
        finerSomewhere = finerSomewhere || finer.size() > full.size();
    }
    EXPECT_GT(heightsSeen, 0);
    EXPECT_TRUE(finerSomewhere);
}

} // namespace
} // namespace Vestige
