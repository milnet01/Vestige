// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_brush_tool.cpp
/// @brief 3D_E-0874 lane-16 brush_tool rows: a foliage brush stroke always
///        gets its undo entry, whatever changes while it is open.

#include "editor/command_history.h"
#include "editor/tools/brush_tool.h"
#include "environment/foliage_manager.h"

#include <gtest/gtest.h>

using namespace Vestige;

namespace
{

// A ray straight down onto the ground at the origin.
Ray downAtOrigin()
{
    Ray ray;
    ray.origin = glm::vec3(0.0f, 10.0f, 0.0f);
    ray.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    return ray;
}

}  // namespace

// brush_tool.cpp endStroke: the stroke's undo entry used to be built from the
// LIVE mode, so switching mode mid-drag left the foliage already painted with
// no undo entry at all.
TEST(BrushToolStroke, StrokeKeepsTheModeItStartedWith)
{
    FoliageManager manager;
    CommandHistory history;
    BrushTool brush;
    brush.setEnabled(true, manager, history);
    brush.mode = BrushTool::Mode::FOLIAGE;

    brush.processInput(downAtOrigin(), true, 0.016f, manager, history);
    ASSERT_GT(manager.getTotalFoliageCount(), 0) << "the stroke painted nothing";

    brush.mode = BrushTool::Mode::SCATTER;  // switched while the mouse is held
    brush.processInput(downAtOrigin(), false, 0.016f, manager, history);

    ASSERT_TRUE(history.canUndo());
    history.undo();
    EXPECT_EQ(manager.getTotalFoliageCount(), 0);
}

// 3D_E-1445: applying a biome set the brush to its first foliage type and left
// out the rest.
TEST(BrushToolStroke, ABiomeStrokePaintsEveryLayerAndUndoesAsOne_1445)
{
    FoliageManager manager;
    CommandHistory history;
    BrushTool brush;
    brush.setEnabled(true, manager, history);
    brush.mode = BrushTool::Mode::BIOME;
    brush.radius = 20.0f;
    brush.falloff = 0.0f;
    brush.biome.foliageLayers = {{3, 2.0f}, {1, 1.0f}};
    brush.biome.scatterLayers = {{0, 0.4f}, {2, 0.2f}};
    brush.biome.treeLayers = {{1, 0.02f}, {3, 0.02f}};  // 25 of each expected under the brush
    brush.treeConfig.minSpacing = 1.0f;

    const auto countPlants = [&manager](int (&foliage)[4], int (&scatter)[4], int (&trees)[4])
    {
        for (int type = 0; type < 4; ++type)
        {
            foliage[type] = scatter[type] = trees[type] = 0;
        }
        for (const FoliageChunk* chunk : manager.getAllChunks())
        {
            for (uint32_t type = 0; type < 4; ++type)
            {
                foliage[type] += static_cast<int>(chunk->getFoliage(type).size());
            }
            for (const ScatterInstance& object : chunk->getScatter()) ++scatter[object.meshIndex];
            for (const TreeInstance& tree : chunk->getTrees())
            {
                ++trees[tree.speciesIndex];
                EXPECT_LE(glm::length(tree.position), 20.0f);
            }
        }
    };
    int foliage[4];
    int scatter[4];
    int trees[4];

    brush.processInput(downAtOrigin(), true, 0.016f, manager, history);
    brush.processInput(downAtOrigin(), false, 0.016f, manager, history);
    countPlants(foliage, scatter, trees);
    EXPECT_GT(foliage[1], 0);
    EXPECT_GT(foliage[3], foliage[1]);
    EXPECT_EQ(foliage[0] + foliage[2], 0);
    EXPECT_GT(scatter[0], 0);
    EXPECT_GT(scatter[2], 0);
    EXPECT_GT(trees[1], 5);
    EXPECT_GT(trees[3], 5);
    EXPECT_LT(trees[1] + trees[3], 53);

    history.undo();
    countPlants(foliage, scatter, trees);
    for (int type = 0; type < 4; ++type)
    {
        EXPECT_EQ(foliage[type] + scatter[type] + trees[type], 0) << "type " << type;
    }
    EXPECT_FALSE(history.canUndo()) << "one stroke is one step";
}

// A stamp of 0.5 m covers less than one plant of a sparse layer. Rounding that
// down left such layers out for good.
TEST(BrushToolStroke, ASmallBiomeBrushPaintsItsSparseLayers_1445)
{
    FoliageManager manager;
    CommandHistory history;
    BrushTool brush;
    brush.setEnabled(true, manager, history);
    brush.mode = BrushTool::Mode::BIOME;
    brush.radius = 0.5f;
    brush.falloff = 0.0f;
    brush.biome.foliageLayers = {{1, 0.5f}};
    brush.biome.scatterLayers = {{3, 0.8f}};
    for (int stamp = 0; stamp < 1000; ++stamp)
    {
        brush.processInput(downAtOrigin(), true, 0.016f, manager, history);
        brush.processInput(downAtOrigin(), false, 0.016f, manager, history);
    }
    int scatter = 0;
    for (const FoliageChunk* chunk : manager.getAllChunks())
    {
        scatter += static_cast<int>(chunk->getScatter().size());
    }
    // 1000 stamps of 0.785 square meters each.
    EXPECT_NEAR(scatter, 628, 60);
    EXPECT_NEAR(manager.getTotalFoliageCount() - scatter, 393, 60);  // the total has both
}

// brush_tool.h setEnabled: the editor stops calling processInput once the
// brush is off, so disabling it mid-drag used to leave the stroke open with
// no undo entry.
TEST(BrushToolStroke, DisablingMidStrokeEndsTheStroke)
{
    FoliageManager manager;
    CommandHistory history;
    BrushTool brush;
    brush.setEnabled(true, manager, history);
    brush.mode = BrushTool::Mode::FOLIAGE;

    brush.processInput(downAtOrigin(), true, 0.016f, manager, history);
    ASSERT_GT(manager.getTotalFoliageCount(), 0) << "the stroke painted nothing";

    brush.setEnabled(false, manager, history);

    ASSERT_TRUE(history.canUndo());
    history.undo();
    EXPECT_EQ(manager.getTotalFoliageCount(), 0);
}
