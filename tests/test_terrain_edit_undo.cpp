// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_edit_undo.cpp
/// @brief 3D_E-1596: the panels' whole-terrain and whole-map edits are undo
///        steps, and the undo history has a memory limit.
#include "gl_test_fixture.h"
#include "imgui_panel_helpers.h"
#include "test_helpers.h"

#include "editor/command_history.h"
#include "editor/commands/terrain_sculpt_command.h"
#include "editor/panels/environment_panel.h"
#include "editor/panels/terrain_panel.h"
#include "editor/tools/brush_tool.h"
#include "editor/tools/terrain_brush.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace Vestige::Test
{
namespace
{

class TerrainEditUndoTest : public GLTestFixture
{
protected:
    Terrain m_terrain;
    CommandHistory m_history;
    std::filesystem::path m_dir;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        TerrainConfig config;
        config.width = 33;
        config.depth = 33;
        ASSERT_TRUE(m_terrain.initialize(config));
        // Painted by hand, so an overwrite is seen: heights and dirt.
        for (int i = 0; i < 33; ++i)
        {
            m_terrain.setRawHeight(i, 7, 0.25f);
            m_terrain.setSplatWeight(i, 7, 0, 0.0f);
            m_terrain.setSplatWeight(i, 7, 2, 1.0f);
        }
        m_terrain.updateHeightmapRegion(0, 0, 33, 33);
        m_dir = std::filesystem::temp_directory_path()
              / ("vestige_terrain_edit_undo_" + Testing::vestigeTestStamp());
        std::filesystem::create_directories(m_dir);
    }

    void TearDown() override
    {
        std::error_code ec;
        if (!m_dir.empty())
        {
            std::filesystem::remove_all(m_dir, ec);
        }
    }

    /// One edit was recorded: undo gives @p before again, redo the edit.
    template <typename Map, typename Read>
    void expectOneStep(const Map& before, const Read& read)
    {
        const Map after = read();
        ASSERT_NE(after, before) << "the edit did nothing";
        EXPECT_TRUE(m_history.isDirty());
        ASSERT_TRUE(m_history.canUndo()) << "the edit was not recorded";
        m_history.undo();
        EXPECT_EQ(read(), before);
        EXPECT_FALSE(m_history.isDirty());
        EXPECT_FALSE(m_history.canUndo()) << "more than one step";
        m_history.redo();
        EXPECT_EQ(read(), after);
        m_history.undo();
        EXPECT_EQ(read(), before);
    }
};

TEST_F(TerrainEditUndoTest, ATypedBrushSizeStaysInsideItsLimits_1585)
{
    TerrainBrush brush;
    TerrainPanel panel;
    panel.setOpen(true);
    PanelDriver ui([&]() { panel.draw(brush, m_terrain, m_history); });
    ui.frames(2);
    for (const char* tab : {"Sculpt", "Paint"})
    {
        const ImGuiID tabId = PanelDriver::tabId("Terrain", "TerrainTabs", tab);
        ASSERT_TRUE(ui.click(tabId));
        ASSERT_TRUE(ui.type(ImHashStr("Radius", 0, tabId), "9000"));
        EXPECT_FLOAT_EQ(brush.radius, 50.0f) << tab;
        ASSERT_TRUE(ui.type(ImHashStr("Radius", 0, tabId), "-4"));
        EXPECT_FLOAT_EQ(brush.radius, 1.0f) << tab;
    }
}

// The box below the slider accepts up to 50 too.
TEST_F(TerrainEditUndoTest, ATypedFoliageBrushRadiusReachesTheSameLimit_1773)
{
    FoliageManager foliage;
    BrushTool brush;
    brush.setEnabled(true, foliage, m_history);
    EnvironmentPanel panel;
    panel.setOpen(true);
    PanelDriver ui([&]() { panel.draw(brush, foliage, m_history, &m_terrain); });
    ui.frames(2);
    ASSERT_TRUE(ui.type(PanelDriver::idIn("Environment", "Radius"), "45"));
    EXPECT_FLOAT_EQ(brush.radius, 45.0f);
    ASSERT_TRUE(ui.type(PanelDriver::idIn("Environment", "Radius"), "90"));
    EXPECT_FLOAT_EQ(brush.radius, 50.0f);
}

TEST_F(TerrainEditUndoTest, GenerateAndLoadAreUndoSteps_1596)
{
    TerrainBrush brush;
    TerrainPanel panel;
    panel.setOpen(true);
    panel.setQuickSaveDirectory(m_dir);
    PanelDriver ui([&]() { panel.draw(brush, m_terrain, m_history); });
    ui.frames(2);
    const auto splats = [this]() { return m_terrain.getSplats(); };
    const auto heights = [this]() { return m_terrain.getHeights(); };
    const auto idIn = [](const char* tab, const char* label)
    {
        return ImHashStr(label, 0, PanelDriver::tabId("Terrain", "TerrainTabs", tab));
    };

    const std::vector<glm::vec4> paintedSplats = splats();
    ASSERT_TRUE(ui.click(PanelDriver::tabId("Terrain", "TerrainTabs", "Paint")));
    ASSERT_TRUE(ui.click(idIn("Paint", "Generate Auto-Texture")));
    expectOneStep(paintedSplats, splats);

    // Files that hold other terrain than the one being worked on.
    Terrain saved;
    ASSERT_TRUE(saved.initialize(m_terrain.getConfig()));
    saved.setRawHeight(20, 20, 0.5f);
    saved.setSplatWeight(20, 20, 1, 0.5f);
    ASSERT_TRUE(saved.saveHeightmap(panel.quickSavePath(TerrainPanel::kQuickHeightmapFile)));
    ASSERT_TRUE(saved.saveSplatmap(panel.quickSavePath(TerrainPanel::kQuickSplatmapFile)));

    const std::vector<float> paintedHeights = heights();
    ASSERT_TRUE(ui.click(PanelDriver::tabId("Terrain", "TerrainTabs", "Import/Export")));
    ASSERT_TRUE(ui.click(idIn("Import/Export", "Load Heightmap (.r32)")));
    expectOneStep(paintedHeights, heights);
    ASSERT_TRUE(ui.click(idIn("Import/Export", "Load Splatmap (.splat)")));
    expectOneStep(paintedSplats, splats);

    // A load that fails changes nothing and records nothing.
    std::filesystem::remove(panel.quickSavePath(TerrainPanel::kQuickHeightmapFile));
    const std::size_t steps = m_history.getCommands().size();
    ASSERT_TRUE(ui.click(idIn("Import/Export", "Load Heightmap (.r32)")));
    EXPECT_EQ(heights(), paintedHeights);
    EXPECT_EQ(m_history.getCommands().size(), steps);
    EXPECT_FALSE(m_history.canUndo());
}

TEST_F(TerrainEditUndoTest, BankBlendAndANewDensityMapAreUndoSteps_1596)
{
    FoliageManager foliage;
    BrushTool brush;
    brush.setEnabled(true, foliage, m_history);
    brush.mode = BrushTool::Mode::DENSITY;
    EnvironmentPanel panel;
    panel.setOpen(true);
    PanelDriver ui([&]() { panel.draw(brush, foliage, m_history, &m_terrain); });
    ui.frames(2);

    const std::vector<glm::vec4> painted = m_terrain.getSplats();
    ASSERT_TRUE(ui.click(PanelDriver::idIn("Environment", "Bank Blending")));
    ASSERT_TRUE(ui.click(PanelDriver::idIn("Environment", "Apply Bank Blend")));
    expectOneStep(painted, [this]() { return m_terrain.getSplats(); });

    DensityMap& map = foliage.getDensityMap();
    ASSERT_TRUE(ui.click(PanelDriver::idIn("Environment", "Create Density Map")));
    ASSERT_TRUE(map.isInitialized());
    EXPECT_EQ(brush.densityMap, &map);
    EXPECT_TRUE(m_history.isDirty());
    ASSERT_TRUE(m_history.canUndo()) << "the new map was not recorded";
    m_history.undo();
    EXPECT_FALSE(map.isInitialized());
    EXPECT_FALSE(m_history.isDirty());
    ui.frames(2);  // the panel offers to create one again
    m_history.redo();
    EXPECT_TRUE(map.isInitialized());
    EXPECT_EQ(map.getWidth(), 256);
}

// A whole-terrain step keeps one copy of what changed, not two of everything.
TEST_F(TerrainEditUndoTest, AStepKeepsOneCopyOfWhatChanged_1596)
{
    recordSplatEdit(m_terrain, m_history, "Test", [this]()
    {
        m_terrain.setSplatWeight(3, 4, 1, 0.5f);
        m_terrain.setSplatWeight(6, 8, 1, 0.5f);
        return true;
    });
    ASSERT_EQ(m_history.getCommands().size(), 1u);
    EXPECT_EQ(m_history.getCommands()[0]->getMemoryBytes(), 4u * 5u * sizeof(glm::vec4));
    EXPECT_EQ(m_history.getCommands()[0]->getDescription(), "Test");

    TerrainPanel::flattenTerrain(m_terrain, m_history);
    EXPECT_EQ(m_history.getCommands()[1]->getMemoryBytes(), 33u * 33u * sizeof(float));
}

/// A step that says it holds this much.
class HeavyCommand : public EditorCommand
{
public:
    explicit HeavyCommand(std::size_t bytes) : m_bytes(bytes) {}
    void execute() override {}
    void undo() override {}
    std::string getDescription() const override { return "Heavy"; }
    std::size_t getMemoryBytes() const override { return m_bytes; }

private:
    std::size_t m_bytes;
};

TEST(CommandHistoryMemory, OldStepsGoWhenTheyHoldTooMuch_1596)
{
    constexpr std::size_t THIRD = CommandHistory::MAX_BYTES / 3;
    CommandHistory history;
    for (int i = 0; i < 5; ++i)
    {
        history.execute(std::make_unique<HeavyCommand>(THIRD));
    }
    EXPECT_EQ(history.getCommands().size(), 3u);
    EXPECT_EQ(history.getCurrentIndex(), 2);
    EXPECT_TRUE(history.isDirty());
    history.undo();
    history.undo();
    history.undo();
    EXPECT_FALSE(history.canUndo());
    EXPECT_TRUE(history.isDirty()) << "the saved state cannot be reached any more";

    // The newest stays whatever its size: an edit can always be undone.
    history.execute(std::make_unique<HeavyCommand>(CommandHistory::MAX_BYTES * 2));
    EXPECT_EQ(history.getCommands().size(), 1u);
    EXPECT_TRUE(history.canUndo());
    history.execute(std::make_unique<HeavyCommand>(0));
    EXPECT_EQ(history.getCommands().size(), 1u);
}

} // namespace
} // namespace Vestige::Test
