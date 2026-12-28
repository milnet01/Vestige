// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_depth_sort.cpp
/// @brief 3D_E-1507 — the particle depth sort orders far to near, keeps equal
///        depths in place, and allocates nothing once warm.
#include "renderer/depth_sort.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

using namespace Vestige;

namespace
{

std::vector<DepthSortEntry> entriesFor(const std::vector<float>& depths)
{
    std::vector<DepthSortEntry> entries;
    for (float z : depths)
    {
        entries.push_back({depthSortKey(z), static_cast<uint32_t>(entries.size())});
    }
    return entries;
}

std::vector<uint32_t> indicesOf(const std::vector<DepthSortEntry>& entries)
{
    std::vector<uint32_t> indices;
    for (const DepthSortEntry& e : entries)
    {
        indices.push_back(e.index);
    }
    return indices;
}

} // namespace

TEST(DepthSort, OrdersEverySignAndSizeFarthestFirst)
{
    const float infinity = std::numeric_limits<float>::infinity();
    std::vector<DepthSortEntry> entries = entriesFor(
        {0.5f, -1.0f, -1000.0f, infinity, 0.0f, -1.0001f, 7.0f, -infinity, -0.0001f,
         std::numeric_limits<float>::quiet_NaN()});
    std::vector<DepthSortEntry> scratch;
    sortByDepthKey(entries, scratch);
    EXPECT_EQ(indicesOf(entries), (std::vector<uint32_t>{9, 7, 2, 5, 1, 8, 4, 0, 6, 3}));
}

// Particles at one depth that swapped places from frame to frame would flicker.
TEST(DepthSort, MatchesAStableSortWithManyEqualDepths)
{
    std::mt19937 random(7);
    std::uniform_int_distribution<int> step(-40, 5);
    std::vector<float> depths(5000);
    for (float& z : depths)
    {
        z = static_cast<float>(step(random)) * 0.25f;
    }
    depths[10] = -0.0f;
    depths[20] = 0.0f;

    std::vector<uint32_t> expected(depths.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        expected[i] = static_cast<uint32_t>(i);
    }
    std::stable_sort(expected.begin(), expected.end(),
                     [&depths](uint32_t a, uint32_t b) { return depths[a] < depths[b]; });

    std::vector<DepthSortEntry> entries = entriesFor(depths);
    std::vector<DepthSortEntry> scratch;
    sortByDepthKey(entries, scratch);
    EXPECT_EQ(indicesOf(entries), expected);
}

TEST(DepthSort, ASortNoLargerThanAnEarlierOneAllocatesNothing)
{
    std::vector<DepthSortEntry> entries = entriesFor(std::vector<float>(1000, -1.0f));
    std::vector<DepthSortEntry> scratch;
    sortByDepthKey(entries, scratch);
    std::vector<const DepthSortEntry*> before = {entries.data(), scratch.data()};
    std::sort(before.begin(), before.end());

    entries.resize(400);
    sortByDepthKey(entries, scratch);
    entries.resize(1000);
    sortByDepthKey(entries, scratch);
    std::vector<const DepthSortEntry*> after = {entries.data(), scratch.data()};
    std::sort(after.begin(), after.end());
    EXPECT_EQ(after, before) << "a buffer was allocated again";
}
