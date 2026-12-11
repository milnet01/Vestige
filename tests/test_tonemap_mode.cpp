// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_tonemap_mode.cpp
/// @brief The one tone-map name table the editor, the F2 cycle and frame
///        diagnostics share.

#include <gtest/gtest.h>

#include "renderer/tonemap_mode.h"

#include <set>
#include <string>

using namespace Vestige;

TEST(TonemapMode, EveryModeHasItsOwnName)
{
    std::set<std::string> names;
    for (int i = 0; i < TONEMAP_MODE_COUNT; ++i)
    {
        const std::string name = tonemapModeName(static_cast<TonemapMode>(i));
        EXPECT_NE(name, "Unknown") << "mode " << i << " has no name";
        names.insert(name);
    }
    EXPECT_EQ(names.size(), static_cast<std::size_t>(TONEMAP_MODE_COUNT));
}

TEST(TonemapMode, NamesFollowEnumValues)
{
    EXPECT_STREQ(tonemapModeName(TonemapMode::Reinhard), "Reinhard");
    EXPECT_STREQ(tonemapModeName(TonemapMode::AcesFilmic), "ACES Filmic");
    EXPECT_STREQ(tonemapModeName(TonemapMode::None), "None (linear clamp)");
    EXPECT_EQ(static_cast<int>(TonemapMode::None), TONEMAP_MODE_COUNT - 1);
}

TEST(TonemapMode, OutOfRangeIsUnknown)
{
    EXPECT_STREQ(tonemapModeName(static_cast<TonemapMode>(TONEMAP_MODE_COUNT)), "Unknown");
    EXPECT_STREQ(tonemapModeName(static_cast<TonemapMode>(-1)), "Unknown");
}
