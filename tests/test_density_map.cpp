// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_density_map.cpp
/// @brief Unit tests for DensityMap, path clearing, and bank blending.

#include "editor/command_history.h"
#include "editor/commands/density_paint_command.h"
#include "editor/tools/brush_tool.h"
#include "environment/density_map.h"
#include "environment/foliage_manager.h"
#include "environment/spline_path.h"
#include "environment/terrain.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <vector>

using namespace Vestige;

// =============================================================================
// DensityMap basic functionality
// =============================================================================

TEST(DensityMapTest, DefaultUninitialized)
{
    DensityMap map;
    EXPECT_FALSE(map.isInitialized());
    EXPECT_FLOAT_EQ(map.sample(0.0f, 0.0f), 1.0f);  // Returns 1.0 when not initialized
}

TEST(DensityMapTest, InitializeSetsDefaults)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 10.0f, 10.0f, 1.0f);
    EXPECT_TRUE(map.isInitialized());
    EXPECT_EQ(map.getWidth(), 10);
    EXPECT_EQ(map.getHeight(), 10);
    EXPECT_FLOAT_EQ(map.getTexelsPerMeter(), 1.0f);

    // All values should be 1.0 (full density) by default
    EXPECT_FLOAT_EQ(map.sample(5.0f, 5.0f), 1.0f);
    EXPECT_FLOAT_EQ(map.getTexel(0, 0), 1.0f);
    EXPECT_FLOAT_EQ(map.getTexel(9, 9), 1.0f);
}

TEST(DensityMapTest, HigherResolution)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 10.0f, 10.0f, 2.0f);
    EXPECT_EQ(map.getWidth(), 20);
    EXPECT_EQ(map.getHeight(), 20);
}

TEST(DensityMapTest, SetAndGetTexel)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 10.0f, 10.0f, 1.0f);

    map.setTexel(5, 5, 0.3f);
    EXPECT_FLOAT_EQ(map.getTexel(5, 5), 0.3f);

    // Writing outside the map changes nothing, the nearest edge texels included
    map.setTexel(-1, 0, 0.5f);
    map.setTexel(100, 0, 0.5f);
    map.setTexel(0, -1, 0.5f);
    map.setTexel(0, 100, 0.5f);
    EXPECT_FLOAT_EQ(map.getTexel(0, 0), 1.0f);
    EXPECT_FLOAT_EQ(map.getTexel(map.getWidth() - 1, 0), 1.0f);
    EXPECT_FLOAT_EQ(map.getTexel(0, map.getHeight() - 1), 1.0f);
    EXPECT_FLOAT_EQ(map.getTexel(-1, 0), 1.0f);  // Returns default for out-of-bounds
}

TEST(DensityMapTest, SampleBilinear)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 4.0f, 4.0f, 1.0f);

    // Set a 2x2 region to zero
    map.setTexel(1, 1, 0.0f);
    map.setTexel(2, 1, 0.0f);
    map.setTexel(1, 2, 0.0f);
    map.setTexel(2, 2, 0.0f);

    // Sample at center of the zero region — should be close to 0
    float val = map.sample(2.0f, 2.0f);
    EXPECT_LT(val, 0.5f);

    // Sample at a corner far from the zero region — should be close to 1
    float corner = map.sample(0.0f, 0.0f);
    EXPECT_GT(corner, 0.5f);
}

TEST(DensityMapTest, SampleOutsideBounds)
{
    DensityMap map;
    map.initialize(10.0f, 10.0f, 5.0f, 5.0f, 1.0f);

    // Outside the map bounds → returns 1.0
    EXPECT_FLOAT_EQ(map.sample(0.0f, 0.0f), 1.0f);
    EXPECT_FLOAT_EQ(map.sample(100.0f, 100.0f), 1.0f);
}

TEST(DensityMapTest, FillSetsAllTexels)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 5.0f, 5.0f, 1.0f);

    map.fill(0.5f);
    for (int z = 0; z < map.getHeight(); ++z)
    {
        for (int x = 0; x < map.getWidth(); ++x)
        {
            EXPECT_FLOAT_EQ(map.getTexel(x, z), 0.5f);
        }
    }

    map.fill(0.0f);
    EXPECT_FLOAT_EQ(map.getTexel(0, 0), 0.0f);
}

TEST(DensityMapTest, PaintCircle)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 20.0f, 20.0f, 1.0f);

    // Paint zero density at center (10, 10) with radius 3
    map.paint(glm::vec3(10.0f, 0.0f, 10.0f), 3.0f, 0.0f, 1.0f, 0.0f);

    // Center should be 0
    EXPECT_NEAR(map.getTexel(10, 10), 0.0f, 0.01f);

    // Far outside the circle should still be 1.0
    EXPECT_FLOAT_EQ(map.getTexel(0, 0), 1.0f);
    EXPECT_FLOAT_EQ(map.getTexel(19, 19), 1.0f);
}

TEST(DensityMapTest, PaintWithFalloff)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 20.0f, 20.0f, 1.0f);

    // Paint zero density at center with falloff
    map.paint(glm::vec3(10.0f, 0.0f, 10.0f), 5.0f, 0.0f, 1.0f, 1.0f);

    // Center should be fully affected
    float center = map.getTexel(10, 10);
    EXPECT_NEAR(center, 0.0f, 0.05f);

    // Edge should be less affected (falloff)
    float edge = map.getTexel(14, 10);  // 4m from center, near edge of 5m radius
    EXPECT_GT(edge, center);
}

TEST(DensityMapTest, PaintStrengthPartial)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 10.0f, 10.0f, 1.0f);

    // Paint with partial strength
    map.paint(glm::vec3(5.0f, 0.0f, 5.0f), 2.0f, 0.0f, 0.5f, 0.0f);

    // Center should be partially affected (not fully zero)
    float val = map.getTexel(5, 5);
    EXPECT_GT(val, 0.0f);
    EXPECT_LT(val, 1.0f);
}

TEST(DensityMapTest, ValuesClamped)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 5.0f, 5.0f, 1.0f);

    map.setTexel(0, 0, -0.5f);
    EXPECT_FLOAT_EQ(map.getTexel(0, 0), 0.0f);

    map.setTexel(0, 0, 2.0f);
    EXPECT_FLOAT_EQ(map.getTexel(0, 0), 1.0f);
}

// =============================================================================
// DensityMap serialization
// =============================================================================

TEST(DensityMapTest, SerializeDeserialize)
{
    DensityMap original;
    original.initialize(5.0f, 10.0f, 20.0f, 30.0f, 2.0f);
    original.setTexel(5, 5, 0.25f);
    original.setTexel(10, 10, 0.75f);

    auto json = original.serialize();

    DensityMap loaded;
    loaded.deserialize(json);

    EXPECT_TRUE(loaded.isInitialized());
    EXPECT_EQ(loaded.getWidth(), original.getWidth());
    EXPECT_EQ(loaded.getHeight(), original.getHeight());
    EXPECT_FLOAT_EQ(loaded.getTexelsPerMeter(), 2.0f);
    EXPECT_FLOAT_EQ(loaded.getOrigin().x, 5.0f);
    EXPECT_FLOAT_EQ(loaded.getOrigin().y, 10.0f);
    EXPECT_FLOAT_EQ(loaded.getTexel(5, 5), 0.25f);
    EXPECT_FLOAT_EQ(loaded.getTexel(10, 10), 0.75f);
}

// =============================================================================
// Path clearing in density map
// =============================================================================

TEST(DensityMapTest, ClearAlongPath)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 30.0f, 30.0f, 1.0f);

    SplinePath path;
    path.width = 2.0f;
    path.addWaypoint(glm::vec3(5.0f, 0.0f, 15.0f));
    path.addWaypoint(glm::vec3(25.0f, 0.0f, 15.0f));

    map.clearAlongPath(path, 0.5f);

    // Along the path center, density should be zero
    EXPECT_NEAR(map.sample(10.0f, 15.0f), 0.0f, 0.01f);
    EXPECT_NEAR(map.sample(15.0f, 15.0f), 0.0f, 0.01f);
    EXPECT_NEAR(map.sample(20.0f, 15.0f), 0.0f, 0.01f);

    // Far from the path, density should be 1.0
    EXPECT_FLOAT_EQ(map.sample(15.0f, 0.0f), 1.0f);
    EXPECT_FLOAT_EQ(map.sample(15.0f, 29.0f), 1.0f);
}

// 3D_E-0874 — samples were spread evenly over the waypoints, not over the
// distance, so one long stretch after many short ones got too few and was
// left with uncleared gaps wider than the brush.
TEST(DensityMapTest, ClearAlongPathLeavesNoGapOnALongStretch_0874)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 420.0f, 10.0f, 1.0f);

    SplinePath path;
    path.width = 2.0f;
    for (int i = 0; i < 20; ++i)
    {
        path.addWaypoint(glm::vec3(5.0f + 0.05f * static_cast<float>(i), 0.0f, 5.0f));
    }
    path.addWaypoint(glm::vec3(405.0f, 0.0f, 5.0f));

    map.clearAlongPath(path, 0.5f);

    float worst = 0.0f;
    for (float x = 10.0f; x <= 400.0f; x += 1.0f)
    {
        worst = std::max(worst, map.sample(x, 5.0f));
    }
    EXPECT_NEAR(worst, 0.0f, 0.01f) << "part of the path centre was not cleared";
}

TEST(DensityMapTest, ClearAlongPathTooFewWaypoints)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 10.0f, 10.0f, 1.0f);

    SplinePath path;
    path.addWaypoint(glm::vec3(5.0f, 0.0f, 5.0f));

    // Should not crash, no clearing with < 2 waypoints
    map.clearAlongPath(path, 0.5f);
    EXPECT_FLOAT_EQ(map.getTexel(5, 5), 1.0f);
}

// =============================================================================
// FoliageManager path clearing
// =============================================================================

// Finding each sample by its distance walks the spline once per sample, 256
// steps each; one walk must serve them all. Timed against that many plain
// evaluations of the same curve, so the machine's speed cancels out.
TEST(FoliageManagerPathClearTest, ALongPathIsWalkedOnce_1557)
{
    SplinePath path;
    path.width = 0.5f;
    for (int i = 0; i <= 50; ++i)
    {
        path.addWaypoint(glm::vec3(20.0f * static_cast<float>(i), 0.0f, 0.0f));
    }
    const auto fastestOf5 = [](const auto& work)
    {
        double best = 1.0e9;
        for (int i = 0; i < 5; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            work();
            const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - start;
            best = std::min(best, spent.count());
        }
        return best;
    };
    FoliageManager empty;
    const double clearing = fastestOf5([&]() { empty.clearAlongPath(path, 0.0f); });
    // 1 km in steps of half the 0.5 m reach.
    float sum = 0.0f;
    const double evaluating = fastestOf5([&]()
    {
        for (int i = 0; i < 4000; ++i)
        {
            sum += path.evaluate(static_cast<float>(i) / 4000.0f).x;
        }
    });
    EXPECT_GT(sum, 0.0f);
    EXPECT_LT(clearing, 30.0 * evaluating) << "the spline is walked again for every sample";
}

TEST(FoliageManagerPathClearTest, ClearAlongPath)
{
    FoliageManager manager;
    FoliageTypeConfig config;
    config.minScale = 1.0f;
    config.maxScale = 1.0f;

    // Paint foliage along the Y=0 plane
    manager.paintFoliage(0, glm::vec3(15.0f, 0.0f, 15.0f), 10.0f, 5.0f, 0.0f, config);
    int before = manager.getTotalFoliageCount();
    EXPECT_GT(before, 0);

    // Clear along a path through the center
    SplinePath path;
    path.width = 3.0f;
    path.addWaypoint(glm::vec3(5.0f, 0.0f, 15.0f));
    path.addWaypoint(glm::vec3(25.0f, 0.0f, 15.0f));

    int removed = manager.clearAlongPath(path, 1.0f);
    EXPECT_GT(removed, 0);
    EXPECT_LT(manager.getTotalFoliageCount(), before);
}

// =============================================================================
// FoliageManager density map modulation
// =============================================================================

TEST(FoliageDensityModulationTest, DensityMapReducesSpawns)
{
    FoliageManager manager;
    FoliageTypeConfig config;
    config.minScale = 1.0f;
    config.maxScale = 1.0f;

    // Paint without density map
    auto withoutMap = manager.paintFoliage(
        0, glm::vec3(0.0f), 5.0f, 10.0f, 0.0f, config, nullptr);
    int countWithout = static_cast<int>(withoutMap.size());

    manager.clear();

    // Paint with density map set to 0 (should block all)
    DensityMap zeroMap;
    zeroMap.initialize(-10.0f, -10.0f, 20.0f, 20.0f, 1.0f);
    zeroMap.fill(0.0f);

    auto withZeroMap = manager.paintFoliage(
        0, glm::vec3(0.0f), 5.0f, 10.0f, 0.0f, config, &zeroMap);
    int countZero = static_cast<int>(withZeroMap.size());

    EXPECT_GT(countWithout, 0);
    EXPECT_EQ(countZero, 0);
}

TEST(FoliageDensityModulationTest, FullDensityMapNoEffect)
{
    FoliageManager manager;
    FoliageTypeConfig config;
    config.minScale = 1.0f;
    config.maxScale = 1.0f;

    // Paint with density map at 1.0 (should not reduce spawns)
    DensityMap fullMap;
    fullMap.initialize(-10.0f, -10.0f, 20.0f, 20.0f, 1.0f);
    fullMap.fill(1.0f);

    auto added = manager.paintFoliage(
        0, glm::vec3(0.0f), 5.0f, 5.0f, 0.0f, config, &fullMap);

    // With no edge taper every planned plant is placed, so a full map must
    // give exactly the count of a stroke without one.
    FoliageManager unmasked;
    const auto expected = unmasked.paintFoliage(
        0, glm::vec3(0.0f), 5.0f, 5.0f, 0.0f, config);
    ASSERT_GT(expected.size(), 0u);
    EXPECT_EQ(added.size(), expected.size());
}

// =============================================================================
// Bank blending
// =============================================================================

// Phase 10.9 Slice 18 Ts1 cleanup: dropped `BankBlendTest.BasicBlend`
// — body never invoked any blend operation; it round-tripped a
// `BankBlendConfig` struct, which is covered by `ConfigDefaults`
// below. The actual blend math lives behind a GL context and is
// exercised at engine launch.

TEST(BankBlendTest, ConfigDefaults)
{
    Terrain::BankBlendConfig config;
    EXPECT_FLOAT_EQ(config.blendWidth, 3.0f);
    EXPECT_EQ(config.bankChannel, 3);
    EXPECT_FLOAT_EQ(config.bankStrength, 0.8f);
}

// 3D_E-0874: a density stroke is one undo step, like every other brush stroke.
TEST(DensityMapTest, DensityStrokeCanBeUndone)
{
    DensityMap map;
    map.initialize(-8.0f, -8.0f, 16.0f, 16.0f, 1.0f);
    map.fill(1.0f);

    BrushTool brush;
    FoliageManager manager;
    CommandHistory history;
    brush.setEnabled(true, manager, history);
    brush.mode = BrushTool::Mode::DENSITY;
    brush.densityMap = &map;
    brush.densityPaintValue = 0.0f;
    brush.densityPaintStrength = 1.0f;
    brush.radius = 2.0f;

    Ray ray;
    ray.origin = glm::vec3(0.0f, 10.0f, 0.0f);
    ray.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    brush.processInput(ray, true, 0.016f, manager, history);
    brush.processInput(ray, false, 0.016f, manager, history);
    ASSERT_LT(map.sample(0.0f, 0.0f), 1.0f) << "the stroke painted nothing";

    ASSERT_TRUE(history.canUndo());
    history.undo();
    EXPECT_FLOAT_EQ(map.sample(0.0f, 0.0f), 1.0f);
}


// paint() treats texel x as centred on world (x + 0.5) / texelsPerMeter, so
// sample() must too: a one-texel hole reads 0 at its centre and the same on
// either side of it.
TEST(DensityMapTest, SampleAgreesWithPaintOnTexelCentres)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 10.0f, 10.0f, 1.0f);

    map.paint(glm::vec3(5.5f, 0.0f, 5.5f), 0.4f, 0.0f, 1.0f, 0.0f);

    EXPECT_NEAR(map.sample(5.5f, 5.5f), 0.0f, 1e-5f);
    EXPECT_NEAR(map.sample(5.0f, 5.5f), 0.5f, 1e-5f);
    EXPECT_NEAR(map.sample(6.0f, 5.5f), 0.5f, 1e-5f);
    EXPECT_NEAR(map.sample(5.5f, 5.0f), 0.5f, 1e-5f);
    EXPECT_NEAR(map.sample(5.5f, 6.0f), 0.5f, 1e-5f);
}

// 3D_E-1027: the extent and resolution come from the scene file; their product
// sized the texel grid with no limit.
TEST(DensityMapTest, DeserializeCapsTheGridSize)
{
    DensityMap map;
    map.deserialize(nlohmann::json{{"worldWidth", 1.0e6f}, {"worldDepth", 1.0f},
                                   {"texelsPerMeter", 1.0f}});
    EXPECT_LE(map.getWidth(), 8192);
    EXPECT_GE(map.getHeight(), 1);

    DensityMap negative;
    negative.deserialize(nlohmann::json{{"worldWidth", -5.0f}, {"worldDepth", 4.0f},
                                        {"texelsPerMeter", 1.0f}});
    EXPECT_GE(negative.getWidth(), 1);
    EXPECT_LE(negative.getWidth(), 8192);
}

// =============================================================================
// Damaged scene data and undo
// =============================================================================

// 3D_E-1097, 3D_E-1143: one bad value stays at full density; the rest load.
TEST(DensityMapTest, BadValueIsSkipped_1097_1143)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 4.0f, 4.0f, 1.0f);
    map.fill(0.25f);
    nlohmann::json j = map.serialize();
    j["data"][2] = "wet";

    DensityMap loaded;
    EXPECT_EQ(loaded.deserialize(j), 1);
    EXPECT_FLOAT_EQ(loaded.getTexel(1, 0), 0.25f);
    EXPECT_FLOAT_EQ(loaded.getTexel(2, 0), 1.0f);
    EXPECT_FLOAT_EQ(loaded.getTexel(3, 0), 0.25f);
}

// Missing values read as full density, so a list of the wrong length is told.
TEST(DensityMapTest, MissingValuesAreReported)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 4.0f, 4.0f, 1.0f);
    map.fill(0.25f);
    nlohmann::json shortList = map.serialize();
    shortList["data"].erase(shortList["data"].size() - 1);
    nlohmann::json none = map.serialize();
    none.erase("data");

    DensityMap loaded;
    EXPECT_EQ(loaded.deserialize(map.serialize()), 0);
    EXPECT_EQ(loaded.deserialize(shortList), 1);
    EXPECT_FLOAT_EQ(loaded.getTexel(0, 0), 0.25f);
    EXPECT_EQ(loaded.deserialize(none), 1);
}

// A map whose place or size is unreadable cannot be put anywhere.
TEST(DensityMapTest, BadHeaderSkipsTheMap_1097_1143)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 4.0f, 4.0f, 1.0f);
    nlohmann::json j = map.serialize();
    j["worldWidth"] = "wide";

    DensityMap loaded;
    EXPECT_EQ(loaded.deserialize(j), 1);
    EXPECT_FALSE(loaded.isInitialized());
}

// A stroke's undo keeps the texels it changed, not the whole map.
TEST(DensityPaintCommandTest, KeepsOnlyTheChangedRectangle)
{
    DensityMap map;
    map.initialize(0.0f, 0.0f, 100.0f, 50.0f, 1.0f);
    const std::vector<float> before = map.snapshot();
    map.setTexel(10, 20, 0.5f);
    map.setTexel(13, 24, 0.25f);
    const std::vector<float> after = map.snapshot();
    DensityPaintCommand command(map, before, after);

    EXPECT_EQ(command.getStoredTexelCount(), 2u * 4u * 5u);
    command.undo();
    EXPECT_EQ(map.snapshot(), before);
    command.execute();
    EXPECT_EQ(map.snapshot(), after);
}
