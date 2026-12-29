// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_foliage_chunk.cpp
/// @brief Unit tests for FoliageChunk and FoliageManager.
#include <gtest/gtest.h>

#include "environment/foliage_chunk.h"
#include "environment/foliage_manager.h"
#include "environment/spline_path.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "test_helpers.h"

using namespace Vestige;

// --- FoliageChunk tests ---

TEST(FoliageChunkTest, EmptyOnCreation)
{
    FoliageChunk chunk(0, 0);
    EXPECT_TRUE(chunk.isEmpty());
    EXPECT_EQ(chunk.getTotalInstanceCount(), 0);
}

TEST(FoliageChunkTest, AddFoliage)
{
    FoliageChunk chunk(0, 0);

    FoliageInstance inst;
    inst.position = glm::vec3(2.0f, 0.0f, 3.0f);
    inst.rotation = 1.0f;
    inst.scale = 1.0f;
    inst.colorTint = glm::vec3(1.0f);

    chunk.addFoliage(0, inst);
    EXPECT_FALSE(chunk.isEmpty());
    EXPECT_EQ(chunk.getTotalInstanceCount(), 1);
    EXPECT_EQ(chunk.getFoliage(0).size(), 1u);
}

TEST(FoliageChunkTest, AddMultipleTypes)
{
    FoliageChunk chunk(0, 0);

    FoliageInstance inst;
    inst.position = glm::vec3(1.0f, 0.0f, 1.0f);
    inst.scale = 1.0f;
    inst.colorTint = glm::vec3(1.0f);

    chunk.addFoliage(0, inst);
    chunk.addFoliage(0, inst);
    chunk.addFoliage(1, inst);

    EXPECT_EQ(chunk.getTotalInstanceCount(), 3);
    EXPECT_EQ(chunk.getFoliage(0).size(), 2u);
    EXPECT_EQ(chunk.getFoliage(1).size(), 1u);
    EXPECT_EQ(chunk.getFoliage(99).size(), 0u);  // Non-existent type
}

TEST(FoliageChunkTest, RemoveFoliageInRadius)
{
    FoliageChunk chunk(0, 0);

    // Add instances at known positions
    FoliageInstance near;
    near.position = glm::vec3(1.0f, 0.0f, 1.0f);
    near.scale = 1.0f;
    near.colorTint = glm::vec3(1.0f);

    FoliageInstance far;
    far.position = glm::vec3(10.0f, 0.0f, 10.0f);
    far.scale = 1.0f;
    far.colorTint = glm::vec3(1.0f);

    chunk.addFoliage(0, near);
    chunk.addFoliage(0, far);
    EXPECT_EQ(chunk.getTotalInstanceCount(), 2);

    // Remove within 3m of origin — should remove 'near' but not 'far'
    int removed = chunk.removeFoliageInRadius(0, glm::vec3(0.0f), 3.0f);
    EXPECT_EQ(removed, 1);
    EXPECT_EQ(chunk.getFoliage(0).size(), 1u);
}

TEST(FoliageChunkTest, GetBounds)
{
    FoliageChunk chunk(1, 2);
    AABB bounds = chunk.getBounds();

    // Chunk at grid (1,2) => world X: [16, 32], Z: [32, 48]
    EXPECT_FLOAT_EQ(bounds.min.x, 16.0f);
    EXPECT_FLOAT_EQ(bounds.max.x, 32.0f);
    EXPECT_FLOAT_EQ(bounds.min.z, 32.0f);
    EXPECT_FLOAT_EQ(bounds.max.z, 48.0f);
}

TEST(FoliageChunkTest, NegativeGridCoords)
{
    FoliageChunk chunk(-1, -2);
    AABB bounds = chunk.getBounds();

    EXPECT_FLOAT_EQ(bounds.min.x, -16.0f);
    EXPECT_FLOAT_EQ(bounds.max.x, 0.0f);
    EXPECT_FLOAT_EQ(bounds.min.z, -32.0f);
    EXPECT_FLOAT_EQ(bounds.max.z, -16.0f);
}

// Phase 10.9 E4: Y range is now derived from instance positions instead
// of the old magic [-100, 200] ceiling. A populated chunk's bounds must
// hug the instances (with a tree-height ceiling margin) rather than
// span 300m vertically.
TEST(FoliageChunkTest, BoundsTrackInstanceYRange_E4)
{
    FoliageChunk chunk(0, 0);

    FoliageInstance grass;
    grass.position = glm::vec3(2.0f, 5.0f, 3.0f);
    chunk.addFoliage(0, grass);

    TreeInstance tree;
    tree.position = glm::vec3(8.0f, 7.0f, 9.0f);
    chunk.addTree(tree);

    const AABB bounds = chunk.getBounds();
    // Min Y must be at or below the lowest instance (5.0); max Y must be
    // above the highest instance (7.0) by at most a sane tree-height
    // margin. Crucially, the old [-100, 200] range must be gone.
    EXPECT_LE(bounds.min.y, 5.0f);
    EXPECT_GT(bounds.min.y, -10.0f) << "lower bound must be tight, not -100";
    EXPECT_GE(bounds.max.y, 7.0f);
    EXPECT_LT(bounds.max.y, 100.0f) << "upper bound must be tight, not 200";
}

TEST(FoliageChunkTest, EmptyChunkBoundsAreCompact_E4)
{
    // Empty chunks are filtered out upstream by FoliageManager + renderer,
    // but the fallback bounds should still be sane (small range around 0)
    // rather than the old magic [-100, 200].
    FoliageChunk chunk(0, 0);
    const AABB bounds = chunk.getBounds();

    EXPECT_GT(bounds.min.y, -10.0f);
    EXPECT_LT(bounds.max.y,  10.0f);
}

namespace
{

/// The bounds getBounds() returned before 3D_E-1153 cached the Y range:
/// a full scan of every instance, with the same margins. The cached path
/// must match it after any sequence of adds and removes.
AABB scannedBounds(const FoliageChunk& chunk)
{
    float minY = std::numeric_limits<float>::max();
    float maxY = std::numeric_limits<float>::lowest();
    auto extend = [&](float y) { minY = std::min(minY, y); maxY = std::max(maxY, y); };
    for (uint32_t typeId : chunk.getFoliageTypeIds())
    {
        for (const auto& inst : chunk.getFoliage(typeId)) { extend(inst.position.y); }
    }
    for (const auto& inst : chunk.getScatter()) { extend(inst.position.y); }
    for (const auto& inst : chunk.getTrees())   { extend(inst.position.y); }
    if (minY > maxY)
    {
        minY = -1.0f;
        maxY = 1.0f;
    }
    else
    {
        minY -= 1.0f;
        maxY += 50.0f;
    }
    const float x = static_cast<float>(chunk.getGridX()) * FoliageChunk::CHUNK_SIZE;
    const float z = static_cast<float>(chunk.getGridZ()) * FoliageChunk::CHUNK_SIZE;
    return AABB{glm::vec3(x, minY, z),
                glm::vec3(x + FoliageChunk::CHUNK_SIZE, maxY, z + FoliageChunk::CHUNK_SIZE)};
}

void expectSameBounds(const FoliageChunk& chunk, int step)
{
    const AABB got = chunk.getBounds();
    const AABB want = scannedBounds(chunk);
    EXPECT_EQ(got.min, want.min) << "after step " << step;
    EXPECT_EQ(got.max, want.max) << "after step " << step;
}

} // namespace

// 3D_E-1153 / 3D_E-1155: the Y range is cached, so every way an instance
// enters or leaves a chunk must keep it equal to a full rescan.
TEST(FoliageChunkTest, CachedBoundsMatchRescanAfterEveryChange)
{
    FoliageChunk chunk(2, -3);
    std::mt19937 rng(1153u);
    std::uniform_real_distribution<float> xz(0.0f, FoliageChunk::CHUNK_SIZE);
    std::uniform_real_distribution<float> y(-20.0f, 40.0f);
    std::uniform_int_distribution<int> op(0, 8);
    auto randomPos = [&]
    {
        return glm::vec3(32.0f + xz(rng), y(rng), -48.0f + xz(rng));
    };

    for (int step = 0; step < 2000; ++step)
    {
        switch (op(rng))
        {
        case 0:
        case 1:
        {
            FoliageInstance f;
            f.position = randomPos();
            chunk.addFoliage(static_cast<uint32_t>(step % 3), f);
            break;
        }
        case 2:
        {
            ScatterInstance s;
            s.position = randomPos();
            chunk.addScatter(s);
            break;
        }
        case 3:
        {
            TreeInstance t;
            t.position = randomPos();
            chunk.addTree(t);
            break;
        }
        case 4:
            chunk.removeFoliageInRadius(static_cast<uint32_t>(step % 3), randomPos(), 3.0f);
            break;
        case 5:
            chunk.removeScatterInRadius(randomPos(), 3.0f);
            break;
        case 6:
            chunk.removeTreesInRadius(randomPos(), 3.0f);
            break;
        case 7:
        {
            // Remove one existing instance exactly, the undo/redo path; the
            // three kinds take turns. The highest one is taken, so the
            // cached range must shrink.
            auto highest = [](const auto& list)
            {
                return std::max_element(list.begin(), list.end(),
                    [](const auto& a, const auto& b) { return a.position.y < b.position.y; });
            };
            const uint32_t type = static_cast<uint32_t>(step % 3);
            const auto& f = chunk.getFoliage(type);
            const auto& trees = chunk.getTrees();
            const auto& scatter = chunk.getScatter();
            switch ((step / 9) % 3)
            {
            case 0:
                if (!f.empty())
                {
                    EXPECT_EQ(chunk.removeFoliageAt(type, {highest(f)->position}), 1);
                }
                break;
            case 1:
                if (!trees.empty())
                {
                    EXPECT_EQ(chunk.removeTreesAt({highest(trees)->position}), 1);
                }
                break;
            default:
                if (!scatter.empty())
                {
                    EXPECT_EQ(chunk.removeScatterAt({highest(scatter)->position}), 1);
                }
                break;
            }
            break;
        }
        default:
        {
            // A round trip through JSON rebuilds the chunk from scratch.
            FoliageChunk copy(2, -3);
            copy.deserialize(chunk.serialize());
            expectSameBounds(copy, step);
            break;
        }
        }
        expectSameBounds(chunk, step);
        if (HasFailure())
        {
            return;
        }
    }
}

TEST(FoliageChunkTest, CenterXZIsTheGridCellCentre)
{
    const FoliageChunk chunk(-1, 2);
    EXPECT_EQ(chunk.getCenterXZ(), glm::vec2(-8.0f, 40.0f));
    const AABB bounds = chunk.getBounds();
    EXPECT_FLOAT_EQ(chunk.getCenterXZ().x, bounds.getCenter().x);
    EXPECT_FLOAT_EQ(chunk.getCenterXZ().y, bounds.getCenter().z);
}

TEST(FoliageChunkTest, ScatterAddRemove)
{
    FoliageChunk chunk(0, 0);

    ScatterInstance inst;
    inst.position = glm::vec3(2.0f, 0.0f, 2.0f);
    inst.scale = 1.0f;

    chunk.addScatter(inst);
    EXPECT_EQ(chunk.getScatter().size(), 1u);
    EXPECT_FALSE(chunk.isEmpty());

    int removed = chunk.removeScatterInRadius(glm::vec3(2.0f, 0.0f, 2.0f), 1.0f);
    EXPECT_EQ(removed, 1);
    EXPECT_TRUE(chunk.isEmpty());
}

TEST(FoliageChunkTest, TreeAddRemove)
{
    FoliageChunk chunk(0, 0);

    TreeInstance tree;
    tree.position = glm::vec3(5.0f, 0.0f, 5.0f);
    tree.scale = 1.0f;

    chunk.addTree(tree);
    EXPECT_EQ(chunk.getTrees().size(), 1u);

    // Remove with radius that doesn't reach
    int removed = chunk.removeTreesInRadius(glm::vec3(0.0f), 2.0f);
    EXPECT_EQ(removed, 0);
    EXPECT_EQ(chunk.getTrees().size(), 1u);

    // Remove with radius that does reach
    removed = chunk.removeTreesInRadius(glm::vec3(5.0f, 0.0f, 5.0f), 1.0f);
    EXPECT_EQ(removed, 1);
    EXPECT_TRUE(chunk.isEmpty());
}

TEST(FoliageChunkTest, SerializeDeserialize)
{
    FoliageChunk chunk(3, -1);

    FoliageInstance grass;
    grass.position = glm::vec3(50.0f, 0.0f, -10.0f);
    grass.rotation = 1.5f;
    grass.scale = 0.9f;
    grass.colorTint = glm::vec3(0.9f, 1.0f, 0.8f);
    chunk.addFoliage(0, grass);

    ScatterInstance rock;
    rock.position = glm::vec3(51.0f, 0.0f, -11.0f);
    rock.rotation = glm::quat(1, 0, 0, 0);
    rock.scale = 1.2f;
    rock.meshIndex = 2;
    chunk.addScatter(rock);

    TreeInstance tree;
    tree.position = glm::vec3(52.0f, 0.0f, -12.0f);
    tree.rotation = 2.0f;
    tree.scale = 1.5f;
    tree.speciesIndex = 1;
    chunk.addTree(tree);

    // Serialize
    nlohmann::json j = chunk.serialize();

    // Deserialize into a new chunk
    FoliageChunk loaded(3, -1);
    loaded.deserialize(j);

    // Verify foliage
    EXPECT_EQ(loaded.getFoliage(0).size(), 1u);
    const auto& loadedGrass = loaded.getFoliage(0)[0];
    EXPECT_NEAR(loadedGrass.position.x, 50.0f, 0.01f);
    EXPECT_NEAR(loadedGrass.rotation, 1.5f, 0.01f);
    EXPECT_NEAR(loadedGrass.scale, 0.9f, 0.01f);

    // Verify scatter
    EXPECT_EQ(loaded.getScatter().size(), 1u);
    EXPECT_EQ(loaded.getScatter()[0].meshIndex, 2u);

    // Verify trees
    EXPECT_EQ(loaded.getTrees().size(), 1u);
    EXPECT_EQ(loaded.getTrees()[0].speciesIndex, 1u);
    EXPECT_NEAR(loaded.getTrees()[0].scale, 1.5f, 0.01f);
}

// --- FoliageManager tests ---

// Contract for paintFoliage(typeId, center, radius, density, falloff, config):
// density = instances per square metre inside the brush footprint;
// falloff = edge taper in [0,1] (0 = sharp circle, 1 = full taper to centre);
// scale range comes from config.{minScale,maxScale} (jitter applied per-instance).

// Painting a 5 m brush at the origin with density 2/m² and 0.3 falloff
// should populate at least one instance — verifies the painter spawned
// foliage and the manager's total count tracks it.
TEST(FoliageManagerTest, PaintCreatesInstances)
{
    FoliageManager manager;

    FoliageTypeConfig config;
    config.minScale = 0.8f;
    config.maxScale = 1.2f;

    auto added = manager.paintFoliage(0, glm::vec3(0.0f), 5.0f, 2.0f, 0.3f, config);
    EXPECT_GT(added.size(), 0u);
    EXPECT_GT(manager.getTotalFoliageCount(), 0);
}

// 3D_E-1557: the seed came from the centre alone, so painting twice on one spot
// stacked exact copies, and every plant type took the same positions.
TEST(FoliageManagerTest, EveryStampPlacesNewPositions_1557)
{
    FoliageManager manager;
    const glm::vec3 center(3.0f, 0.0f, -2.0f);
    const FoliageTypeConfig config;
    const ScatterTypeConfig scatterConfig;

    const auto first = manager.paintFoliage(0, center, 5.0f, 2.0f, 0.0f, config);
    const auto again = manager.paintFoliage(0, center, 5.0f, 2.0f, 0.0f, config);
    const auto otherType = manager.paintFoliage(1, center, 5.0f, 2.0f, 0.0f, config);
    ASSERT_FALSE(first.empty());
    ASSERT_FALSE(again.empty());
    ASSERT_FALSE(otherType.empty());
    EXPECT_NE(first[0].instance.position, again[0].instance.position);
    EXPECT_NE(first[0].instance.position, otherType[0].instance.position);

    const auto rocks = manager.paintScatter(scatterConfig, 0, center, 5.0f, 2.0f, 0.0f);
    const auto moreRocks = manager.paintScatter(scatterConfig, 0, center, 5.0f, 2.0f, 0.0f);
    ASSERT_FALSE(rocks.empty());
    ASSERT_FALSE(moreRocks.empty());
    EXPECT_NE(rocks[0].second.position, moreRocks[0].second.position);
}

// Erasing a 3 m brush inside a 5 m paint footprint must reduce the count.
// Paint uses sharp-edge falloff (0.0) so the footprint is fully populated;
// erase doesn't require falloff because it removes any instance in range.
TEST(FoliageManagerTest, EraseRemovesInstances)
{
    FoliageManager manager;

    FoliageTypeConfig config;
    config.minScale = 0.8f;
    config.maxScale = 1.2f;

    manager.paintFoliage(0, glm::vec3(0.0f), 5.0f, 5.0f, 0.0f, config);
    int countBefore = manager.getTotalFoliageCount();
    EXPECT_GT(countBefore, 0);

    auto removed = manager.eraseFoliage(0, glm::vec3(0.0f), 3.0f);
    EXPECT_GT(removed.size(), 0u);
    EXPECT_LT(manager.getTotalFoliageCount(), countBefore);
}

// Undo/redo contract: removeFoliage(added) takes total to 0,
// restoreFoliage(added) brings it back to the post-paint count.
// Uses scale range [1,1] (no jitter) so the inverse is exact.
TEST(FoliageManagerTest, RestoreAndRemoveForUndo)
{
    FoliageManager manager;

    FoliageTypeConfig config;
    config.minScale = 1.0f;
    config.maxScale = 1.0f;

    auto added = manager.paintFoliage(0, glm::vec3(0.0f), 3.0f, 2.0f, 0.0f, config);
    int countAfterPaint = manager.getTotalFoliageCount();

    // Undo the paint (remove the added instances)
    manager.removeFoliage(added);
    EXPECT_EQ(manager.getTotalFoliageCount(), 0);

    // Redo the paint (restore the removed instances)
    manager.restoreFoliage(added);
    EXPECT_EQ(manager.getTotalFoliageCount(), countAfterPaint);
}

// packChunkKey/unpackChunkKey must be inverses for negative grid coords.
// (-5, 42) probes the sign-extension boundary; pure positives wouldn't.
TEST(FoliageManagerTest, PackUnpackChunkKey)
{
    int gx = -5;
    int gz = 42;
    uint64_t key = FoliageManager::packChunkKey(gx, gz);

    int outX, outZ;
    FoliageManager::unpackChunkKey(key, outX, outZ);
    EXPECT_EQ(outX, gx);
    EXPECT_EQ(outZ, gz);
}

// Two distinct foliage types painted into well-separated chunks survive
// a JSON round-trip with the same total instance count. Doesn't probe
// per-instance position/scale parity — just count preservation.
TEST(FoliageManagerTest, SerializeDeserialize)
{
    FoliageManager manager;

    FoliageTypeConfig config;
    config.minScale = 0.8f;
    config.maxScale = 1.2f;

    manager.paintFoliage(0, glm::vec3(10.0f, 0.0f, 10.0f), 5.0f, 3.0f, 0.3f, config);
    manager.paintFoliage(1, glm::vec3(-10.0f, 0.0f, -10.0f), 5.0f, 3.0f, 0.3f, config);
    int originalCount = manager.getTotalFoliageCount();

    nlohmann::json j = manager.serialize();

    FoliageManager loaded;
    loaded.deserialize(j);

    EXPECT_EQ(loaded.getTotalFoliageCount(), originalCount);
}

// clear() drops both instances and the chunk lookup — not just instances.
// Guards against an early implementation that emptied per-chunk vectors
// but left dead chunk entries behind (would have left getChunkCount() > 0).
TEST(FoliageManagerTest, ClearRemovesAll)
{
    FoliageManager manager;

    FoliageTypeConfig config;
    manager.paintFoliage(0, glm::vec3(0.0f), 5.0f, 3.0f, 0.0f, config);
    EXPECT_GT(manager.getTotalFoliageCount(), 0);

    manager.clear();
    EXPECT_EQ(manager.getTotalFoliageCount(), 0);
    EXPECT_EQ(manager.getChunkCount(), 0);
}

// --- Density map travels with the scene (3D_E-0632) -------------------------
//
// The mask used to live on the editor's EnvironmentPanel, which the scene
// serialiser cannot reach — so DensityMap::serialize() had no caller and every
// painted mask was discarded on save. FoliageManager owns it now, and these two
// pin the halves that made that a silent loss rather than an obvious one.

TEST(FoliageManagerTest, DensityMapSurvivesSerializeRoundTrip)
{
    FoliageManager manager;
    DensityMap& mask = manager.getDensityMap();
    mask.initialize(-16.0f, -16.0f, 32.0f, 32.0f, 1.0f);
    mask.fill(1.0f);
    // Paint a hole so the round-trip has something to lose beyond "initialised".
    mask.paint(glm::vec3(0.0f, 0.0f, 0.0f), 4.0f, 0.0f, 1.0f, 0.0f);

    const float paintedCentre = mask.sample(0.0f, 0.0f);
    const float untouchedEdge = mask.sample(14.0f, 14.0f);
    ASSERT_LT(paintedCentre, untouchedEdge);

    FoliageManager loaded;
    loaded.deserialize(manager.serialize());

    EXPECT_TRUE(loaded.getDensityMap().isInitialized());
    EXPECT_FLOAT_EQ(loaded.getDensityMap().sample(0.0f, 0.0f), paintedCentre);
    EXPECT_FLOAT_EQ(loaded.getDensityMap().sample(14.0f, 14.0f), untouchedEdge);
}

// A scene JSON carrying a mask and NO "chunks" key at all must still restore
// the mask. deserialize() early-returns on a missing/!array "chunks", so the
// mask is restored BEFORE that guard; after it, this case drops silently.
//
// The JSON is hand-built on purpose. A serialize() round-trip cannot reach this
// path -- serialize() always writes j["chunks"], empty array included, so the
// guard never fires on our own output. Written as a round-trip first, this test
// passed with the restore on the WRONG side of the guard, which is the whole
// reason it is built by hand now.
TEST(FoliageManagerTest, DensityMapRestoredWhenJsonHasNoChunksKey)
{
    FoliageManager source;
    DensityMap& mask = source.getDensityMap();
    mask.initialize(-8.0f, -8.0f, 16.0f, 16.0f, 1.0f);
    mask.fill(0.25f);

    nlohmann::json legacy;
    legacy["densityMap"] = mask.serialize();
    ASSERT_FALSE(legacy.contains("chunks"));

    FoliageManager loaded;
    loaded.deserialize(legacy);

    EXPECT_TRUE(loaded.getDensityMap().isInitialized());
    EXPECT_FLOAT_EQ(loaded.getDensityMap().sample(0.0f, 0.0f), 0.25f);
}

// clear() must drop the mask too. Without this a scene that never painted
// inherits the previous scene's mask and silently modulates its foliage.
TEST(FoliageManagerTest, ClearDropsTheDensityMap)
{
    FoliageManager manager;
    manager.getDensityMap().initialize(-8.0f, -8.0f, 16.0f, 16.0f, 1.0f);
    ASSERT_TRUE(manager.getDensityMap().isInitialized());

    manager.clear();

    EXPECT_FALSE(manager.getDensityMap().isInitialized());
}

// The erase brush is a circle on the ground (XZ). An instance painted higher
// up a slope than the brush centre is still inside the brush.
TEST(FoliageManagerTest, EraseBrushIgnoresHeightDifference)
{
    const glm::vec3 uphill(4.0f, 6.0f, 0.0f);
    const glm::vec3 brush(3.0f, 3.0f, 0.0f);

    FoliageTypeConfig config;

    {
        FoliageManager manager;
        manager.paintFoliage(0, uphill, 0.5f, 20.0f, 0.0f, config);
        const size_t painted = static_cast<size_t>(manager.getTotalFoliageCount());
        ASSERT_GT(painted, 0u);
        EXPECT_EQ(manager.eraseFoliage(0, brush, 2.0f).size(), painted);
        EXPECT_EQ(manager.getTotalFoliageCount(), 0);
    }
    {
        FoliageManager manager;
        manager.paintFoliage(0, uphill, 0.5f, 20.0f, 0.0f, config);
        const size_t painted = static_cast<size_t>(manager.getTotalFoliageCount());
        EXPECT_EQ(manager.eraseAllFoliage(brush, 2.0f).size(), painted);
        EXPECT_EQ(manager.getTotalFoliageCount(), 0);
    }
    {
        FoliageManager manager;
        ScatterTypeConfig scatterConfig;
        const size_t painted =
            manager.paintScatter(scatterConfig, 0, uphill, 0.5f, 20.0f, 0.0f).size();
        ASSERT_GT(painted, 0u);
        EXPECT_EQ(manager.eraseScatter(brush, 2.0f).size(), painted);
        EXPECT_TRUE(manager.getChunk(0, 0)->getScatter().empty());
    }
    {
        FoliageManager manager;
        TreeInstance tree;
        tree.position = uphill;
        ASSERT_EQ(manager.placeTree(tree, 1.0f).size(), 1u);
        EXPECT_EQ(manager.eraseTrees(brush, 2.0f).size(), 1u);
        EXPECT_TRUE(manager.getChunk(0, 0)->getTrees().empty());
    }
}

// Undo of a scatter or tree stroke removes exactly the instances that stroke
// added. A neighbour a few millimetres away belongs to another stroke.
TEST(FoliageManagerTest, RemoveAtLeavesACloseNeighbour)
{
    FoliageManager manager;
    const uint64_t key = FoliageManager::packChunkKey(0, 0);

    ScatterInstance mine;
    mine.position = glm::vec3(2.0f, 0.0f, 2.0f);
    ScatterInstance neighbour;
    neighbour.position = glm::vec3(2.005f, 0.0f, 2.0f);
    manager.addScatterDirect(0, 0, mine);
    manager.addScatterDirect(0, 0, neighbour);

    manager.removeScatter({{key, mine.position}});

    const auto& scatter = manager.getChunk(0, 0)->getScatter();
    ASSERT_EQ(scatter.size(), 1u);
    EXPECT_EQ(scatter[0].position, neighbour.position);

    TreeInstance myTree;
    myTree.position = glm::vec3(5.0f, 0.0f, 5.0f);
    TreeInstance nearTree;
    nearTree.position = glm::vec3(5.005f, 0.0f, 5.0f);
    manager.addTreeDirect(0, 0, myTree);
    manager.addTreeDirect(0, 0, nearTree);

    manager.removeTrees({{key, myTree.position}});

    const auto& trees = manager.getChunk(0, 0)->getTrees();
    ASSERT_EQ(trees.size(), 1u);
    EXPECT_EQ(trees[0].position, nearTree.position);
}

// Puts one plant of a type at a position, in the chunk that position is in.
static void addGrass(FoliageManager& manager, uint32_t typeId, const glm::vec3& position)
{
    FoliageInstanceRef ref{};
    ref.chunkKey = FoliageManager::packChunkKey(
        static_cast<int>(std::floor(position.x / FoliageChunk::CHUNK_SIZE)),
        static_cast<int>(std::floor(position.z / FoliageChunk::CHUNK_SIZE)));
    ref.typeId = typeId;
    ref.instance.position = position;
    manager.restoreFoliage({ref});
}

// 3D_E-1188: undo of a stroke takes away exactly the plants of that stroke. A
// plant of another stroke within a millimetre stays, a position listed twice
// takes two plants standing there, and a position with no plant takes none.
TEST(FoliageManagerTest, RemoveFoliageTakesEachListedPlantOnce_1188)
{
    FoliageManager manager;
    const uint64_t key = FoliageManager::packChunkKey(0, 0);
    const auto plantAt = [key](float x, float scale)
    {
        FoliageInstanceRef ref{};
        ref.chunkKey = key;
        ref.typeId = 0;
        ref.instance.position = glm::vec3(x, 0.0f, 2.0f);
        ref.instance.scale = scale;
        return ref;
    };
    const FoliageInstanceRef mine = plantAt(2.0f, 1.0f);
    const FoliageInstanceRef neighbour = plantAt(2.0005f, 2.0f);
    const FoliageInstanceRef twin = plantAt(4.0f, 3.0f);
    manager.restoreFoliage({neighbour, mine, twin, twin, twin});

    manager.removeFoliage({mine, mine, twin, twin});

    const auto& left = manager.getChunk(0, 0)->getFoliage(0);
    ASSERT_EQ(left.size(), 2u);
    EXPECT_FLOAT_EQ(left[0].scale, 2.0f);
    EXPECT_FLOAT_EQ(left[1].scale, 3.0f);
}

// 3D_E-1188: a list that spans chunks and types removes from each of them.
TEST(FoliageManagerTest, RemoveFoliageAcrossChunksAndTypes_1188)
{
    FoliageManager manager;
    std::vector<FoliageInstanceRef> stroke;
    for (int gridX = 0; gridX < 3; ++gridX)
    {
        for (uint32_t type = 0; type < 2; ++type)
        {
            FoliageInstanceRef ref{};
            ref.chunkKey = FoliageManager::packChunkKey(gridX, -1);
            ref.typeId = type;
            ref.instance.position = glm::vec3(static_cast<float>(gridX) * 16.0f + 1.0f, 0.0f, -3.0f);
            stroke.push_back(ref);
        }
    }
    manager.restoreFoliage(stroke);
    ASSERT_EQ(manager.getTotalFoliageCount(), 6);

    const FoliageInstanceRef kept = stroke.back();
    stroke.pop_back();
    manager.removeFoliage(stroke);

    EXPECT_EQ(manager.getTotalFoliageCount(), 1);
    EXPECT_EQ(manager.getChunk(2, -1)->getFoliage(kept.typeId).size(), 1u);
}

// 3D_E-1097, 3D_E-1143: a damaged entry is left out and named; the plants
// round it load.
TEST(FoliageManagerTest, DamagedEntriesAreSkippedAndNamed_1097_1143)
{
    FoliageManager manager;
    for (float x : {1.0f, 2.0f, 3.0f})
    {
        addGrass(manager, 4, glm::vec3(x, 0.0f, 1.0f));
        ScatterInstance rock;
        rock.position = glm::vec3(x, 0.0f, 2.0f);
        manager.addScatterDirect(0, 0, rock);
        TreeInstance tree;
        tree.position = glm::vec3(x, 0.0f, 3.0f);
        manager.addTreeDirect(0, 0, tree);
    }
    nlohmann::json j = manager.serialize();
    nlohmann::json& chunk = j["chunks"][0];
    chunk["foliage"]["4"][1]["pos"][1] = "high";
    chunk["foliage"]["abc"] = nlohmann::json::array();
    chunk["scatter"][0].erase("pos");
    chunk["scatter"][2]["rot"] = {1.0, 0.0};
    chunk["trees"][1]["species"] = -3;
    j["chunks"].push_back({{"gridX", "left"}, {"gridZ", 0}});
    j["chunks"].push_back(5);

    Logger::clearEntries();
    FoliageManager loaded;
    EXPECT_EQ(loaded.deserialize(j), 7);

    const FoliageChunk* kept = loaded.getChunk(0, 0);
    ASSERT_NE(kept, nullptr);
    ASSERT_EQ(kept->getFoliage(4).size(), 2u);
    EXPECT_FLOAT_EQ(kept->getFoliage(4)[1].position.x, 3.0f);
    ASSERT_EQ(kept->getScatter().size(), 1u);
    EXPECT_FLOAT_EQ(kept->getScatter()[0].position.x, 2.0f);
    ASSERT_EQ(kept->getTrees().size(), 2u);
    EXPECT_FLOAT_EQ(kept->getTrees()[1].position.x, 3.0f);
    EXPECT_EQ(Testing::countWarningsContaining("foliage chunk (0, 0), foliage type 4, entry 1"), 1u);
    EXPECT_EQ(Testing::countWarningsContaining("foliage type 'abc'"), 1u);
    EXPECT_EQ(Testing::countWarningsContaining("trees, entry 1"), 1u);
}

// A list or block of the wrong type is one skipped thing, not a crash.
TEST(FoliageManagerTest, WrongTypedBlocksAreSkipped_1097_1143)
{
    FoliageManager loaded;
    nlohmann::json j;
    j["chunks"] = "none";
    EXPECT_EQ(loaded.deserialize(j), 1);

    j["chunks"] = nlohmann::json::array();
    j["chunks"].push_back({{"gridX", 0}, {"gridZ", 0}, {"foliage", 3},
                           {"scatter", "x"}, {"trees", true}});
    EXPECT_EQ(loaded.deserialize(j), 3);
    EXPECT_EQ(loaded.getTotalFoliageCount(), 0);
}

// However many entries are damaged, the log stays readable: the first ones are
// named and the count covers the rest.
TEST(FoliageManagerTest, ManyDamagedEntriesDoNotFloodTheLog_1097)
{
    nlohmann::json trees = nlohmann::json::array();
    for (int i = 0; i < 500; ++i)
    {
        trees.push_back("damaged");
    }
    nlohmann::json j;
    j["chunks"] = nlohmann::json::array();
    j["chunks"].push_back({{"gridX", 0}, {"gridZ", 0}, {"trees", trees}});
    Logger::clearEntries();
    FoliageManager loaded;
    EXPECT_EQ(loaded.deserialize(j), 500);
    EXPECT_LE(Testing::countWarningsContaining("Scene load"), 21u);
}

// Two stamps at one spot give the same positions; undo takes back the later one.
TEST(FoliageChunkTest, RemovingAtASharedPositionTakesTheLatest)
{
    FoliageChunk chunk(0, 0);
    for (const uint32_t mesh : {1u, 2u, 3u})
    {
        ScatterInstance rock;
        rock.position = glm::vec3(mesh == 3u ? 5.0f : 2.0f, 0.0f, 2.0f);
        rock.meshIndex = mesh;
        chunk.addScatter(rock);
    }
    EXPECT_EQ(chunk.removeScatterAt({glm::vec3(2.0f, 0.0f, 2.0f)}), 1);
    ASSERT_EQ(chunk.getScatter().size(), 2u);
    EXPECT_EQ(chunk.getScatter()[0].meshIndex, 1u);
    EXPECT_EQ(chunk.getScatter()[1].meshIndex, 3u);
}

// Clearing with no reach does nothing. The step along the path is a fraction
// of the reach, so a reach of 0 divided by zero.
TEST(FoliageManagerTest, ClearAlongPathWithNoReachRemovesNothing)
{
    FoliageManager manager;
    // On the path, and far enough inside a chunk that a negative reach still
    // looks there.
    addGrass(manager, 0, glm::vec3(4.0f, 0.0f, 8.0f));
    SplinePath path;
    path.width = 0.5f;
    path.addWaypoint(glm::vec3(4.0f, 0.0f, 8.0f));
    path.addWaypoint(glm::vec3(9.0f, 0.0f, 8.0f));

    EXPECT_EQ(manager.clearAlongPath(path, -0.5f), 0);
    EXPECT_EQ(manager.clearAlongPath(path, -2.0f), 0);
    EXPECT_EQ(manager.getTotalFoliageCount(), 1);
}

// 3D_E-1444: a merged scene file can list one chunk twice. The second entry
// used to replace the first without a word.
TEST(FoliageManagerTest, AChunkListedTwiceKeepsThePlantsOfBoth_1444)
{
    FoliageManager first;
    FoliageManager second;
    for (FoliageManager* manager : {&first, &second})
    {
        const float x = manager == &first ? 1.0f : 5.0f;
        addGrass(*manager, 4, glm::vec3(x, 0.0f, 1.0f));
        TreeInstance tree;
        tree.position = glm::vec3(x, 0.0f, 3.0f);
        manager->addTreeDirect(0, 0, tree);
    }
    nlohmann::json j = first.serialize();
    j["chunks"].push_back(second.serialize()["chunks"][0]);

    Logger::clearEntries();
    FoliageManager loaded;
    EXPECT_EQ(loaded.deserialize(j), 1) << "the user is told once";

    const FoliageChunk* chunk = loaded.getChunk(0, 0);
    ASSERT_NE(chunk, nullptr);
    ASSERT_EQ(chunk->getFoliage(4).size(), 2u);
    EXPECT_FLOAT_EQ(chunk->getFoliage(4)[0].position.x, 1.0f);
    EXPECT_FLOAT_EQ(chunk->getFoliage(4)[1].position.x, 5.0f);
    EXPECT_EQ(chunk->getTrees().size(), 2u);
    EXPECT_EQ(Testing::countWarningsContaining("foliage chunk (0, 0), which is listed more"), 1u);
}

// 3D_E-1444: a merge that keeps both sides gives two nearly equal entries. A
// plant both hold is there once; one that a single entry holds twice stays twice.
TEST(FoliageManagerTest, AChunkListedTwiceHoldsAPlantOnce_1444)
{
    FoliageManager original;
    addGrass(original, 4, glm::vec3(1.0f, 0.0f, 1.0f));
    addGrass(original, 4, glm::vec3(2.0f, 0.0f, 1.0f));
    addGrass(original, 4, glm::vec3(2.0f, 0.0f, 1.0f));
    TreeInstance tree;
    tree.position = glm::vec3(3.0f, 0.0f, 3.0f);
    original.addTreeDirect(0, 0, tree);
    nlohmann::json j = original.serialize();
    nlohmann::json& chunk = j["chunks"][0];
    chunk["scatter"].push_back({{"pos", {4.0f, 0.0f, 4.0f}}});
    nlohmann::json again = chunk;
    again["foliage"]["4"][0]["scale"] = 1.5f;
    again["scatter"][0]["meshIdx"] = 1;
    again["trees"].push_back(again["trees"][0]);
    again["trees"][1]["species"] = 1;
    j["chunks"].push_back(again);

    FoliageManager loaded;
    EXPECT_EQ(loaded.deserialize(j), 1);

    const FoliageChunk* merged = loaded.getChunk(0, 0);
    ASSERT_NE(merged, nullptr);
    EXPECT_EQ(merged->getFoliage(4).size(), 4u) << "three, and the one with another size";
    EXPECT_EQ(merged->getScatter().size(), 2u);
    EXPECT_EQ(merged->getTrees().size(), 2u);
}
