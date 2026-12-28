// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_weld.cpp
/// @brief Finding the vertices that stand for one point (3D_E-1604).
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

TEST(Weld, NothingGivesNothing)
{
    EXPECT_TRUE(firstWithSameKey(0, [](std::size_t) { return std::array<float, 1>{}; }).empty());
}

} // namespace Vestige::Test
