// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_weld.cpp
/// @brief Finding the vertices that stand for one point (3D_E-1604).
#include "physics/triangle_weld.h"
#include "utils/weld.h"

#include <gtest/gtest.h>

#include <array>
#include <limits>

namespace Vestige::Test
{

TEST(Weld, EachItemNamesTheFirstWithItsKey)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<std::array<float, 2>> points = {
        {1.0f, 2.0f}, {1.0f, 3.0f}, {1.0f, 2.0f}, {nan, 0.0f}, {1.0f, 2.0f}, {nan, 0.0f}};
    EXPECT_EQ(firstWithSameKey(points.size(), [&points](std::size_t i) { return points[i]; }),
              (std::vector<std::uint32_t>{0, 1, 0, 3, 0, 3}));
}

using Triangles = std::vector<std::array<std::uint32_t, 3>>;

TEST(Weld, TrianglesThatMeetShareVertices)
{
    // The last triangle runs through its edge with the second the wrong way round.
    const WeldedTriangles mesh = weldTriangles(
        {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {-0.0f, 0, 0}, {1, 1, 0}, {0, 1, 0}, {1, 1, 0},
         {0, 1, 0}, {0, 2, 0}},
        {0, 1, 2, 3, 4, 5, 6, 7, 8});
    EXPECT_EQ(mesh.triangles, (Triangles{{0, 1, 2}, {0, 2, 5}, {2, 5, 8}}));
    EXPECT_EQ(mesh.vertices.size(), 9u);
}

TEST(Weld, TheTwoSidesOfAMeshShareNoVertex)
{
    // A square, then its triangles reversed, each side in another order.
    const WeldedTriangles mesh = weldTriangles({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}},
        {0, 1, 2, 2, 1, 0, 3, 2, 0, 0, 2, 3});
    EXPECT_EQ(mesh.triangles, (Triangles{{0, 1, 2}, {4, 5, 6}, {7, 4, 6}, {0, 2, 3}}));
    EXPECT_EQ(mesh.vertices.size(), 8u);
}

TEST(Weld, AnIndexPastTheVerticesAndAnEmptyTriangleStay)
{
    const WeldedTriangles mesh = weldTriangles({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}},
        {0, 1, 9, 9, 1, 0, 1, 1, 2});
    EXPECT_EQ(mesh.triangles, (Triangles{{0, 1, 9}, {9, 3, 4}, {1, 1, 2}}));
    EXPECT_TRUE(weldTriangles({}, {}).triangles.empty());
}

TEST(Weld, NothingGivesNothing)
{
    EXPECT_TRUE(firstWithSameKey(0, [](std::size_t) { return std::array<float, 1>{}; }).empty());
}

} // namespace Vestige::Test
