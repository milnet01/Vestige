// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_size_caps.cpp
/// @brief Phase 10.9 Slice 5 D8 — pin Terrain::deserializeSettings size caps.
///
/// `width * depth * sizeof(float)` on uncapped JSON could request up
/// to ~320 GB heap (width=depth=2^17). D8 hard-caps width/depth ≤ 8193
/// and gridResolution ≤ 257 and maxLodLevels ≤ 10 to close the OOM-kill
/// vector. The limit tests ask the validator alone: if a limit broke, a test
/// going through deserializeSettings would allocate that terrain for real.

#include <gtest/gtest.h>
#include "environment/terrain.h"

#include <nlohmann/json.hpp>

#include <limits>
#include <string>

namespace Vestige::TerrainSizeCap::Test
{

TEST(TerrainSizeCaps, ValidateRejectsExcessiveWidth_D8)
{
    nlohmann::json j;
    j["width"] = 100000;
    j["depth"] = 8193;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, ValidateRejectsExcessiveDepth_D8)
{
    nlohmann::json j;
    j["width"] = 8193;
    j["depth"] = 100000;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, ValidateRejectsNegativeWidth_D8)
{
    nlohmann::json j;
    j["width"] = -1;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, ValidateRejectsZeroDimension_D8)
{
    nlohmann::json j;
    j["width"] = 0;
    j["depth"] = 0;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, ValidateRejectsExcessiveGridResolution_D8)
{
    nlohmann::json j;
    j["width"] = 257;
    j["depth"] = 257;
    j["gridResolution"] = 100000;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, ValidateRejectsExcessiveMaxLodLevels_D8)
{
    nlohmann::json j;
    j["width"] = 257;
    j["depth"] = 257;
    j["maxLodLevels"] = 100;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, ValidateRejectsZeroMaxLodLevels_D8)
{
    nlohmann::json j;
    j["maxLodLevels"] = 0;
    EXPECT_FALSE(Terrain::validateJsonConfig(j));
}

// /test-audit 2026-05-17 Ts19-CG3: a complete reject-list is only one
// half of validator coverage; without a happy-path test the acceptance
// branch is unexercised and a bug like "validator always returns false
// for every input" would slip past the existing reject-only tests.
//
// `deserializeSettings(...)` tail-calls `initialize(config)`, which
// needs a GL context to allocate textures + compile shaders — too
// heavyweight for a validator-only check. The validator was extracted
// into the static `Terrain::validateJsonConfig()` so the acceptance
// branch is directly testable here without bringing GL into the suite.
TEST(TerrainSizeCaps, ValidateJsonConfigAcceptsWithinLimits_CG3)
{
    nlohmann::json j;
    // Smallest valid grid (3×3) with the smallest valid grid resolution
    // and one LOD level — exercises every cap simultaneously.
    j["width"]          = 3;
    j["depth"]          = 3;
    j["gridResolution"] = 3;
    j["maxLodLevels"]   = 1;
    EXPECT_TRUE(Terrain::validateJsonConfig(j));
}

// deserializeSettings refuses what the validator refuses, before it touches the
// terrain. A single LOD level too many keeps this cheap if the check breaks.
TEST(TerrainSizeCaps, DeserializeSettingsUsesTheLimits_D8)
{
    Terrain t;
    nlohmann::json j;
    j["width"] = 3;
    j["depth"] = 3;
    j["maxLodLevels"] = 11;
    EXPECT_FALSE(t.deserializeSettings(j));
    EXPECT_FALSE(t.isInitialized());
}

// 3D_E-1098: a zero, negative, tiny or overflowing spacing would make lookups
// divide by zero or a terrain raycast step forever.
TEST(TerrainSizeCaps, RejectsUnusableSpacing_1098)
{
    for (const char* axis : {"spacingX", "spacingZ"})
    {
        for (double spacing : {0.0, -1.0, 1e-6, 1e37})
        {
            nlohmann::json j;
            j[axis] = spacing;
            EXPECT_FALSE(Terrain::validateJsonConfig(j)) << axis << " = " << spacing;
        }
    }
    nlohmann::json j;
    j["spacingX"] = 0.01;
    EXPECT_TRUE(Terrain::validateJsonConfig(j));
}

TEST(TerrainSizeCaps, RejectsWrongTypedAndUnusableSettings_1098)
{
    const auto accepts = [](const char* key, const nlohmann::json& value)
    {
        nlohmann::json j;
        j[key] = value;
        return Terrain::validateJsonConfig(j);
    };
    EXPECT_FALSE(accepts("width", "wide"));
    EXPECT_FALSE(accepts("spacingX", "1"));
    EXPECT_FALSE(accepts("baseLodDistance", 0.0));
    EXPECT_FALSE(accepts("heightScale", 1e300));
    EXPECT_FALSE(accepts("origin", nlohmann::json::array({1.0, 2.0})));
    EXPECT_FALSE(accepts("origin", nlohmann::json::array({1.0, nullptr, 2.0})));
    EXPECT_FALSE(Terrain::validateJsonConfig(nlohmann::json::array()));
    EXPECT_TRUE(accepts("origin", nlohmann::json::array({1.0, 2.0, 3.0})));
}

// The message names the setting, so the user knows what to correct.
TEST(TerrainSizeCaps, ConfigProblemNamesTheSetting_1098)
{
    TerrainConfig config;
    EXPECT_EQ(Terrain::configProblem(config), "");
    config.spacingZ = std::numeric_limits<float>::quiet_NaN();
    EXPECT_NE(Terrain::configProblem(config).find("spacing"), std::string::npos);
    config = TerrainConfig{};
    config.depth = 2;
    EXPECT_NE(Terrain::configProblem(config).find("depth"), std::string::npos);
}

}  // namespace Vestige::TerrainSizeCap::Test
