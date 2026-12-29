// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ground_under_cursor.cpp
/// @brief 3D_E-1555: painted plants and placed objects stand on the terrain
///        under the cursor, not on the flat plane beneath it.
#include "gl_test_fixture.h"

#include "editor/command_history.h"
#include "editor/tools/brush_tool.h"
#include "environment/foliage_manager.h"
#include "environment/ground_query.h"
#include "environment/terrain.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Vestige::Test
{
namespace
{

constexpr int kTexels = 65;

Ray rayBetween(const glm::vec3& from, const glm::vec3& to)
{
    return Ray{from, glm::normalize(to - from)};
}

class GroundUnderCursorTest : public GLTestFixture
{
protected:
    Terrain m_terrain;
    FoliageManager m_foliage;
    CommandHistory m_history;
    BrushTool m_brush;

    /// A 64 m square map centred on the origin that climbs towards +X, with
    /// a ripple along Z, so no two instances of a stamp share a height.
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        TerrainConfig config;
        config.width = kTexels;
        config.depth = kTexels;
        config.origin = glm::vec3(-32.0f, 0.0f, -32.0f);
        ASSERT_TRUE(m_terrain.initialize(config));
        for (int z = 0; z < kTexels; ++z)
        {
            for (int x = 0; x < kTexels; ++x)
            {
                m_terrain.setRawHeight(x, z, 0.1f + 0.005f * static_cast<float>(x)
                                       + 0.01f * std::sin(static_cast<float>(z) * 0.4f));
            }
        }
        m_terrain.updateNormalMapRegion(0, 0, kTexels, kTexels);
        m_brush.setEnabled(true, m_foliage, m_history);
        m_brush.radius = 3.0f;
        m_brush.falloff = 0.0f;
    }

    glm::vec3 onGround(float x, float z) const
    {
        return glm::vec3(x, m_terrain.getHeight(x, z), z);
    }

    /// One press and release of the brush, aimed at a spot on the hill from
    /// the low side, as a camera would see it.
    void stampAt(const glm::vec3& target)
    {
        const Ray ray = rayBetween(glm::vec3(-25.0f, 45.0f, 3.0f), target);
        m_brush.processInput(ray, true, 0.016f, m_foliage, m_history, &m_terrain);
        m_brush.processInput(ray, false, 0.016f, m_foliage, m_history, &m_terrain);
    }

    void expectStandsInStamp(const glm::vec3& position, const glm::vec3& target) const
    {
        EXPECT_NEAR(position.y, m_terrain.getHeight(position.x, position.z), 1e-4f)
            << "at " << position.x << ", " << position.z;
        EXPECT_LE(glm::length(glm::vec2(position.x - target.x, position.z - target.z)),
                  m_brush.radius + 0.01f);
    }
};

} // namespace

TEST_F(GroundUnderCursorTest, PaintedGrassStandsOnTheHill_1555)
{
    const glm::vec3 target = onGround(12.0f, -4.0f);
    ASSERT_GT(target.y, 10.0f);
    stampAt(target);

    int found = 0;
    for (const FoliageChunk* chunk : m_foliage.getAllChunks())
    {
        for (const FoliageInstance& plant : chunk->getFoliage(0))
        {
            expectStandsInStamp(plant.position, target);
            ++found;
        }
    }
    EXPECT_GT(found, 0);

    glm::vec3 ringPoint;
    glm::vec3 ringNormal;
    ASSERT_TRUE(m_brush.getHitPoint(ringPoint, ringNormal));
    EXPECT_NEAR(glm::distance(ringPoint, target), 0.0f, 0.02f);
    EXPECT_LT(ringNormal.x, -0.1f) << "the ring lies flat instead of along the slope";

    m_history.undo();
    EXPECT_EQ(m_foliage.getTotalFoliageCount(), 0);
}

TEST_F(GroundUnderCursorTest, PaintedObjectsAndTreesStandOnTheHill_1555)
{
    const glm::vec3 target = onGround(12.0f, -4.0f);
    m_brush.mode = BrushTool::Mode::SCATTER;
    stampAt(target);
    m_brush.mode = BrushTool::Mode::TREE;
    stampAt(target);

    int objects = 0;
    int trees = 0;
    for (const FoliageChunk* chunk : m_foliage.getAllChunks())
    {
        for (const ScatterInstance& object : chunk->getScatter())
        {
            expectStandsInStamp(object.position, target);
            ++objects;
        }
        for (const TreeInstance& tree : chunk->getTrees())
        {
            EXPECT_NEAR(glm::distance(tree.position, target), 0.0f, 0.02f);
            ++trees;
        }
    }
    EXPECT_GT(objects, 0);
    EXPECT_EQ(trees, 1);
}

// 3D_E-1554: scatter objects stood upright whatever the Surface Alignment
// slider said, and all faced the same way.
TEST_F(GroundUnderCursorTest, SurfaceAlignmentTiltsObjectsToTheSlope_1554)
{
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    for (const float alignment : {0.0f, 0.5f, 1.0f})
    {
        ScatterTypeConfig config;
        config.surfaceAlignment = alignment;
        const auto painted = m_foliage.paintScatter(config, 0, onGround(12.0f, -4.0f), 3.0f, 1.0f,
                                                    0.0f, nullptr, &m_terrain);
        ASSERT_GT(painted.size(), 5u);
        float leastTurn = 1.0f;
        for (const auto& [key, object] : painted)
        {
            const glm::vec3 normal = m_terrain.getNormal(object.position.x, object.position.z);
            const float slope = std::acos(normal.y);
            ASSERT_GT(slope, 0.1f);
            const glm::vec3 objectUp = object.rotation * up;
            EXPECT_NEAR(std::acos(glm::clamp(objectUp.y, -1.0f, 1.0f)), slope * alignment, 0.01f);
            EXPECT_NEAR(std::acos(glm::clamp(glm::dot(objectUp, normal), -1.0f, 1.0f)),
                        slope * (1.0f - alignment), 0.01f);
            leastTurn = std::min(leastTurn, (object.rotation * glm::vec3(1.0f, 0.0f, 0.0f)).x);
        }
        EXPECT_LT(leastTurn, 0.5f) << "every object faces the same way";
    }
}

// The terrain ends at its edge. Past it the ground is the flat plane, for the
// cursor and for the instances of a stamp that overlaps the edge.
TEST_F(GroundUnderCursorTest, PastTheEdgeTheGroundIsTheFlatPlane_1555)
{
    GroundHit hit;
    ASSERT_TRUE(groundUnderRay(rayBetween({40.0f, 30.0f, 0.0f}, {50.0f, 0.0f, 0.0f}),
                               &m_terrain, hit));
    EXPECT_NEAR(glm::distance(hit.point, glm::vec3(50.0f, 0.0f, 0.0f)), 0.0f, 0.01f);
    EXPECT_FLOAT_EQ(groundHeightAt(&m_terrain, 33.0f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(groundHeightAt(nullptr, 0.0f, 0.0f), 0.0f);

    // From outside, over the high edge and down onto the map.
    const glm::vec3 inside = onGround(20.0f, 5.0f);
    ASSERT_TRUE(groundUnderRay(rayBetween({60.0f, 60.0f, 5.0f}, inside), &m_terrain, hit));
    EXPECT_NEAR(glm::distance(hit.point, inside), 0.0f, 0.02f);

    // Straight down, and up at the sky.
    const glm::vec3 below = onGround(-7.3f, 2.6f);
    ASSERT_TRUE(groundUnderRay(Ray{{-7.3f, 80.0f, 2.6f}, {0.0f, -1.0f, 0.0f}}, &m_terrain, hit));
    EXPECT_NEAR(glm::distance(hit.point, below), 0.0f, 0.01f);
    EXPECT_FALSE(groundUnderRay(rayBetween({0.0f, 40.0f, 0.0f}, {5.0f, 60.0f, 0.0f}),
                                &m_terrain, hit));
}

} // namespace Vestige::Test
