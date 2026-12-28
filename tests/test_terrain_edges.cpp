// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_edges.cpp
/// @brief The terrain's edges: the heightmap's edge texels repeat outward
///        (clamp-to-edge), so border normals and the smooth brush do not
///        see a false drop to height 0 outside the grid (3D_E-0858), and the
///        skirts that hide gaps between nodes face outward (3D_E-1634).

#include "gl_test_fixture.h"

#include "environment/terrain.h"
#include "renderer/terrain_renderer.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace Vestige
{
namespace
{

class TerrainEdgeTest : public Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_config.width = 33;
        m_config.depth = 33;
        ASSERT_TRUE(m_terrain.initialize(m_config));
        // A flat plateau well above 0: every normal should point straight up.
        for (int z = 0; z < m_config.depth; ++z)
        {
            for (int x = 0; x < m_config.width; ++x)
            {
                m_terrain.setRawHeight(x, z, 0.6f);
            }
        }
        m_terrain.updateNormalMapRegion(0, 0, m_config.width, m_config.depth);
    }

    TerrainConfig m_config;
    Terrain m_terrain;
};

// Before initialize() there is no grid to clamp into: reads return 0.
TEST(TerrainEdge, UninitialisedReadsReturnZero_0858)
{
    Terrain terrain;
    EXPECT_FLOAT_EQ(terrain.getRawHeight(0, 0), 0.0f);
    EXPECT_FLOAT_EQ(terrain.getRawHeight(-4, 9), 0.0f);
}

// 3D_E-1634: back faces are culled, so a skirt wound inward hides no gap.
TEST(TerrainSkirt, EveryTriangleFacesUpOrOutOfTheNode)
{
    std::vector<glm::vec3> vertices;
    std::vector<uint32_t> indices;
    TerrainRenderer::buildGridMesh(5, vertices, indices);
    ASSERT_EQ(indices.size() % 3, 0u);

    // The vertex shader's placement: a skirt vertex hangs below its twin.
    const auto place = [&vertices](uint32_t i)
    { return glm::vec3(vertices[i].x, -vertices[i].z, vertices[i].y); };

    int skirts = 0;
    for (size_t i = 0; i < indices.size(); i += 3)
    {
        const glm::vec3 a = place(indices[i]);
        const glm::vec3 b = place(indices[i + 1]);
        const glm::vec3 c = place(indices[i + 2]);
        const glm::vec3 normal = glm::cross(b - a, c - a);
        const bool isSkirt = a.y < 0.0f || b.y < 0.0f || c.y < 0.0f;
        const glm::vec3 fromCentre = (a + b + c) / 3.0f - glm::vec3(0.5f, 0.0f, 0.5f);
        const glm::vec3 wanted = isSkirt ? glm::vec3(fromCentre.x, 0.0f, fromCentre.z)
                                         : glm::vec3(0.0f, 1.0f, 0.0f);
        skirts += isSkirt ? 1 : 0;
        EXPECT_GT(glm::dot(normal, wanted), 0.0f)
            << (isSkirt ? "skirt" : "ground") << " triangle " << i / 3 << " near ("
            << fromCentre.x + 0.5f << ", " << fromCentre.z + 0.5f << ")";
    }
    EXPECT_EQ(skirts, 4 * 4 * 2) << "four edges of four segments, two triangles each";
}

TEST_F(TerrainEdgeTest, OutOfRangeReadsRepeatTheEdge_0858)
{
    EXPECT_FLOAT_EQ(m_terrain.getRawHeight(-1, 5), 0.6f);
    EXPECT_FLOAT_EQ(m_terrain.getRawHeight(m_config.width, 5), 0.6f);
    EXPECT_FLOAT_EQ(m_terrain.getRawHeight(5, -3), 0.6f);
    EXPECT_FLOAT_EQ(m_terrain.getRawHeight(5, m_config.depth + 2), 0.6f);
}

TEST_F(TerrainEdgeTest, FlatPlateauHasUprightNormalsAtEveryEdge_0858)
{
    const float maxX = static_cast<float>(m_config.width - 1) * m_config.spacingX;
    const float maxZ = static_cast<float>(m_config.depth - 1) * m_config.spacingZ;
    const float mid = maxX * 0.5f;
    for (const auto& [x, z] : {std::pair{0.0f, mid}, std::pair{maxX, mid},
                               std::pair{mid, 0.0f}, std::pair{mid, maxZ},
                               std::pair{0.0f, 0.0f}, std::pair{maxX, maxZ}})
    {
        const glm::vec3 n = m_terrain.getNormal(x, z);
        EXPECT_NEAR(n.y, 1.0f, 1e-5f) << "at (" << x << ", " << z << ")";
    }
}

// 3D_E-1116: the last row and column are read as themselves, and a position off
// the map reads the nearest edge point rather than extending the slope there.
// A position that is not a number must not become an index far outside the map.
TEST_F(TerrainEdgeTest, NotANumberReadsTheMapsFirstCorner)
{
    m_terrain.setRawHeight(0, 0, 0.5f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FLOAT_EQ(m_terrain.getHeight(nan, nan), 0.5f * m_config.heightScale);
    EXPECT_FALSE(std::isnan(m_terrain.getNormal(nan, nan).y));
}

TEST_F(TerrainEdgeTest, HeightAtAndBeyondTheEdgeIsTheEdgeHeight_1116)
{
    const int lastX = m_config.width - 1;
    const int lastZ = m_config.depth - 1;
    for (int z = 0; z <= lastZ; ++z)
    {
        for (int x = 0; x <= lastX; ++x)
        {
            m_terrain.setRawHeight(x, z, static_cast<float>(x + z) / 100.0f);
        }
    }
    m_terrain.updateNormalMapRegion(0, 0, m_config.width, m_config.depth);

    const auto heightAt = [this](float texelX, float texelZ)
    {
        return m_terrain.getHeight(m_config.origin.x + texelX * m_config.spacingX,
                                   m_config.origin.z + texelZ * m_config.spacingZ);
    };
    const float scale = m_config.heightScale;
    const float maxX = static_cast<float>(lastX);
    const float maxZ = static_cast<float>(lastZ);
    EXPECT_NEAR(heightAt(maxX, maxZ), (maxX + maxZ) / 100.0f * scale, 1e-3f);
    EXPECT_NEAR(heightAt(maxX, 4.0f), (maxX + 4.0f) / 100.0f * scale, 1e-3f);
    EXPECT_NEAR(heightAt(4.5f, maxZ), (4.5f + maxZ) / 100.0f * scale, 1e-3f);
    EXPECT_NEAR(heightAt(maxX + 3.0f, 4.0f), heightAt(maxX, 4.0f), 1e-3f);
    EXPECT_NEAR(heightAt(-3.0f, 4.0f), heightAt(0.0f, 4.0f), 1e-3f);
    EXPECT_NEAR(heightAt(4.0f, -0.5f), heightAt(4.0f, 0.0f), 1e-3f);
    EXPECT_NEAR(heightAt(4.0f, maxZ + 9.0f), heightAt(4.0f, maxZ), 1e-3f);

    const glm::vec3 inside = m_terrain.getNormal(m_config.origin.x, m_config.origin.z);
    const glm::vec3 outside = m_terrain.getNormal(m_config.origin.x - 2.0f * m_config.spacingX,
                                                  m_config.origin.z - 2.0f * m_config.spacingZ);
    EXPECT_NEAR(glm::distance(inside, outside), 0.0f, 1e-5f);
}

// 3D_E-1098: a refused configuration leaves the terrain that was there.
TEST_F(TerrainEdgeTest, InitializeRefusesBadSpacingAndKeepsTheTerrain_1098)
{
    TerrainConfig bad = m_config;
    bad.spacingX = 0.0f;
    EXPECT_FALSE(m_terrain.initialize(bad));
    EXPECT_TRUE(m_terrain.isInitialized());
    EXPECT_FLOAT_EQ(m_terrain.getRawHeight(3, 3), 0.6f);
}

} // namespace
} // namespace Vestige
