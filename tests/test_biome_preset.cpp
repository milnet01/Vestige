// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_biome_preset.cpp
/// @brief Unit tests for BiomePreset and BiomeLibrary.
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "core/logger.h"
#include "editor/command_history.h"
#include "editor/panels/environment_panel.h"
#include "editor/tools/brush_tool.h"
#include "environment/biome_preset.h"
#include "environment/foliage_manager.h"
#include "imgui_panel_helpers.h"
#include "test_helpers.h"

using namespace Vestige;

TEST(BiomePresetTest, SerializeDeserialize)
{
    BiomePreset preset;
    preset.name = "Test Biome";
    preset.groundMaterialPath = "materials/grass.json";
    preset.foliageLayers = {{0, 3.0f}, {1, 1.5f}};
    preset.scatterLayers = {{0, 0.5f}};
    preset.treeLayers = {{0, 0.03f}};

    nlohmann::json j = preset.serialize();
    BiomePreset loaded = BiomePreset::deserialize(j);

    EXPECT_EQ(loaded.name, "Test Biome");
    EXPECT_EQ(loaded.groundMaterialPath, "materials/grass.json");
    EXPECT_EQ(loaded.foliageLayers.size(), 2u);
    EXPECT_EQ(loaded.foliageLayers[0].typeId, 0);
    EXPECT_FLOAT_EQ(loaded.foliageLayers[0].density, 3.0f);
    EXPECT_EQ(loaded.foliageLayers[1].typeId, 1);
    EXPECT_FLOAT_EQ(loaded.foliageLayers[1].density, 1.5f);
    EXPECT_EQ(loaded.scatterLayers.size(), 1u);
    EXPECT_EQ(loaded.scatterLayers[0].typeId, 0);
    EXPECT_FLOAT_EQ(loaded.scatterLayers[0].density, 0.5f);
    EXPECT_EQ(loaded.treeLayers.size(), 1u);
    EXPECT_EQ(loaded.treeLayers[0].speciesId, 0u);
    EXPECT_FLOAT_EQ(loaded.treeLayers[0].density, 0.03f);
}

TEST(BiomeLibraryTest, BuiltInPresets)
{
    BiomeLibrary library;

    EXPECT_GE(library.getPresetCount(), 4);

    // Treat the preset list as a set — order is an implementation detail of
    // BiomeLibrary's seeding routine, but the *membership* of these four names
    // is the contract: a reorder shouldn't break this test.
    auto names = library.getPresetNames();
    std::set<std::string> nameSet(names.begin(), names.end());
    EXPECT_TRUE(nameSet.count("Garden")) << "Garden preset missing";
    EXPECT_TRUE(nameSet.count("Desert")) << "Desert preset missing";
    EXPECT_TRUE(nameSet.count("Temple Courtyard")) << "Temple Courtyard preset missing";
    EXPECT_TRUE(nameSet.count("Cedar Forest")) << "Cedar Forest preset missing";
}

TEST(BiomeLibraryTest, AddUserPreset)
{
    BiomeLibrary library;
    int initialCount = library.getPresetCount();

    BiomePreset custom;
    custom.name = "My Custom Biome";
    custom.foliageLayers = {{0, 5.0f}};
    library.addPreset(custom);

    EXPECT_EQ(library.getPresetCount(), initialCount + 1);
    EXPECT_EQ(library.getPreset(initialCount).name, "My Custom Biome");
}

TEST(BiomeLibraryTest, SerializeUserPresets)
{
    BiomeLibrary library;

    BiomePreset custom;
    custom.name = "User Biome";
    custom.foliageLayers = {{2, 1.0f}};
    library.addPreset(custom);

    nlohmann::json j = library.serializeUserPresets();
    EXPECT_EQ(j.size(), 1u);  // Only user presets, not built-ins
    EXPECT_EQ(j[0]["name"], "User Biome");
}

TEST(BiomeLibraryTest, DeserializeUserPresets)
{
    BiomeLibrary library;
    int initialCount = library.getPresetCount();

    nlohmann::json j = nlohmann::json::array();
    j.push_back({{"name", "Imported Biome"}, {"foliageLayers", {{{"typeId", 0}, {"density", 2.0}}}},
                 {"scatterLayers", nlohmann::json::array()}, {"treeLayers", nlohmann::json::array()}});

    EXPECT_EQ(library.deserializeUserPresets(j), 0);
    EXPECT_EQ(library.getPresetCount(), initialCount + 1);
    EXPECT_EQ(library.getPreset(initialCount).name, "Imported Biome");
}

// Saving under a user biome's name replaces it; a built-in is never replaced.
TEST(BiomeLibraryTest, SaveUserPresetReplacesByNameButNeverABuiltIn)
{
    BiomeLibrary library;
    const int builtIns = library.getPresetCount();
    BiomePreset preset;
    EXPECT_FALSE(library.saveUserPreset(preset)) << "a preset needs a name";

    preset.name = library.getPreset(0).name;
    EXPECT_FALSE(library.saveUserPreset(preset));

    preset.name = "Mine";
    preset.foliageLayers = {{1, 2.0f}};
    EXPECT_TRUE(library.saveUserPreset(preset));
    preset.foliageLayers = {{1, 7.0f}};
    EXPECT_TRUE(library.saveUserPreset(preset));
    ASSERT_EQ(library.getPresetCount(), builtIns + 1);
    EXPECT_FLOAT_EQ(library.getPreset(builtIns).foliageLayers[0].density, 7.0f);
}

// A damaged entry is left out; loading again does not add the others twice.
TEST(BiomeLibraryTest, DamagedUserPresetIsSkipped)
{
    nlohmann::json j = nlohmann::json::array();
    j.push_back({{"name", "Good"}});
    j.push_back({{"name", 5}});
    j.push_back("text");
    BiomeLibrary library;
    const int builtIns = library.getPresetCount();
    EXPECT_EQ(library.deserializeUserPresets(j), 2);
    EXPECT_EQ(library.deserializeUserPresets(j), 2);
    ASSERT_EQ(library.getPresetCount(), builtIns + 1);
    EXPECT_EQ(library.getPreset(builtIns).name, "Good");
}

// A biome saved from the brush is there after the editor restarts.
TEST(BiomeUserPresetFile, SavedBrushIsThereNextTime)
{
    const Testing::ScopedTempDir dir("biome_presets");
    const std::filesystem::path file = dir.path() / "biome_presets.json";
    BrushTool brush;
    brush.selectedTypeId = 2;
    brush.density = 3.5f;
    {
        EnvironmentPanel panel;
        panel.setUserPresetFile(file);
        EXPECT_EQ(panel.saveBrushAsBiome(brush, "My Meadow"), "");
        EXPECT_NE(panel.saveBrushAsBiome(brush, ""), "");
    }
    std::ifstream in(file);
    ASSERT_TRUE(in.is_open());
    BiomeLibrary library;
    const int builtIns = library.getPresetCount();
    EXPECT_EQ(library.deserializeUserPresets(nlohmann::json::parse(in)), 0);
    ASSERT_EQ(library.getPresetCount(), builtIns + 1);
    EXPECT_EQ(library.getPreset(builtIns).name, "My Meadow");
    EXPECT_EQ(library.getPreset(builtIns).foliageLayers[0].typeId, 2u);
    EXPECT_FLOAT_EQ(library.getPreset(builtIns).foliageLayers[0].density, 3.5f);
}

// 3D_E-1445: a brush that paints a biome saves all of its layers.
TEST(BiomeUserPresetFile, SavingABiomeBrushKeepsEveryLayer_1445)
{
    const Testing::ScopedTempDir dir("biome_presets");
    BrushTool brush;
    brush.mode = BrushTool::Mode::BIOME;
    brush.biome = BiomeLibrary().getPreset(3);  // the cedar forest: two layers of each kind
    EnvironmentPanel panel;
    panel.setUserPresetFile(dir.path() / "biome_presets.json");
    ASSERT_EQ(panel.saveBrushAsBiome(brush, "My Forest"), "");
    BiomeLibrary& library = panel.getBiomeLibrary();
    const BiomePreset& saved = library.getPreset(library.getPresetCount() - 1);
    EXPECT_EQ(saved.name, "My Forest");
    EXPECT_EQ(saved.foliageLayers.size(), 2u);
    EXPECT_EQ(saved.scatterLayers.size(), 2u);
    EXPECT_EQ(saved.treeLayers.size(), 2u);
}

TEST(BiomeUserPresetFile, ABrushWithNoPlantsIsNotSaved_1445)
{
    const Testing::ScopedTempDir dir("biome_presets");
    EnvironmentPanel panel;
    panel.setUserPresetFile(dir.path() / "biome_presets.json");
    BrushTool brush;
    brush.mode = BrushTool::Mode::BIOME;
    brush.biome = BiomePreset{};
    EXPECT_NE(panel.saveBrushAsBiome(brush, "Nothing"), "");
    EXPECT_FALSE(panel.getBiomeLibrary().hasUserPreset("Nothing"));
}

// Two editors share the file: a save keeps what the other one added.
TEST(BiomeUserPresetFile, SavingKeepsWhatAnotherEditorSaved)
{
    const Testing::ScopedTempDir dir("biome_presets");
    const std::filesystem::path file = dir.path() / "biome_presets.json";
    EnvironmentPanel first;
    EnvironmentPanel second;
    first.setUserPresetFile(file);
    second.setUserPresetFile(file);
    EXPECT_EQ(first.saveBrushAsBiome(BrushTool{}, "First"), "");
    EXPECT_EQ(second.saveBrushAsBiome(BrushTool{}, "Second"), "");

    std::ifstream in(file);
    BiomeLibrary library;
    ASSERT_EQ(library.deserializeUserPresets(nlohmann::json::parse(in)), 0);
    const auto names = library.getPresetNames();
    EXPECT_EQ(std::count(names.begin(), names.end(), "First"), 1);
    EXPECT_EQ(std::count(names.begin(), names.end(), "Second"), 1);
}

// The user's damaged file may be the only copy, so saving never replaces it.
TEST(BiomeUserPresetFile, DamagedFileIsNotOverwritten)
{
    const Testing::ScopedTempDir dir("biome_presets");
    const std::filesystem::path file = dir.path() / "biome_presets.json";
    const std::string damaged = "[{\"name\": \"Keep me\"}, ";
    {
        std::ofstream out(file);
        out << damaged;
    }
    EnvironmentPanel panel;
    panel.setUserPresetFile(file);
    EXPECT_NE(panel.saveBrushAsBiome(BrushTool{}, "New"), "");

    std::ifstream in(file);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, damaged);
}

// 3D_E-1748: a saved biome is replaced only once the user has said so.
TEST(BiomeUserPresetFile, SavingUnderANameInUseAsksFirst_1748)
{
    using Vestige::Test::PanelDriver;
    const Testing::ScopedTempDir dir("biome_presets");
    const std::filesystem::path file = dir.path() / "biome_presets.json";
    const auto savedDensity = [&file]()
    {
        std::ifstream in(file);
        return nlohmann::json::parse(in).at(0).at("foliageLayers").at(0).at("density").get<float>();
    };
    EnvironmentPanel panel;
    EnvironmentPanel otherEditor;
    panel.setUserPresetFile(file);
    panel.setOpen(true);
    otherEditor.setUserPresetFile(file);
    BrushTool brush;
    brush.mode = BrushTool::Mode::FOLIAGE;
    brush.density = 2.0f;
    ASSERT_EQ(otherEditor.saveBrushAsBiome(brush, "Meadow"), "");
    brush.density = 5.0f;

    FoliageManager foliage;
    CommandHistory history;
    brush.setEnabled(true, foliage, history);
    PanelDriver ui([&]() { panel.draw(brush, foliage, history); });
    ui.frames(2);
    ImGui::SetWindowPos("Environment", ImVec2(0.0f, 0.0f));
    ImGui::SetWindowSize("Environment", ImVec2(500.0f, 900.0f));
    ui.frames(2);
    const auto inPanel = [](const char* label) { return PanelDriver::idIn("Environment", label); };
    const auto inBox = [](const char* label) { return PanelDriver::idIn("Replace Biome", label); };
    ASSERT_TRUE(ui.type(inPanel("New Biome Name"), "Meadow"));
    ASSERT_TRUE(ui.click(inPanel("Save Brush as Biome")));
    EXPECT_FLOAT_EQ(savedDensity(), 2.0f) << "replaced without asking";
    ASSERT_TRUE(ui.click(inBox("Cancel")));
    EXPECT_FLOAT_EQ(savedDensity(), 2.0f) << "Cancel replaced it";
    ASSERT_EQ(ImGui::GetTopMostPopupModal(), nullptr);

    ASSERT_TRUE(ui.click(inPanel("Save Brush as Biome")));
    ASSERT_TRUE(ui.click(inBox("Replace")));
    EXPECT_FLOAT_EQ(savedDensity(), 5.0f);

    ASSERT_TRUE(ui.type(inPanel("New Biome Name"), "Marsh"));
    ASSERT_TRUE(ui.click(inPanel("Save Brush as Biome")));
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr) << "a new name needs no question";
    EXPECT_TRUE(panel.getBiomeLibrary().hasUserPreset("Marsh"));
}

TEST(BiomeUserPresetFile, TwoEntriesOfOneNameAreReported_1748)
{
    BiomePreset preset;
    preset.name = "Twice";
    nlohmann::json list = nlohmann::json::array({preset.serialize(), preset.serialize()});
    BiomeLibrary library;
    Logger::clearEntries();
    EXPECT_EQ(library.deserializeUserPresets(list), 0) << "older files keep loading";
    const auto entries = Logger::getEntries();
    EXPECT_TRUE(std::any_of(entries.begin(), entries.end(), [](const LogEntry& entry)
    { return entry.message.find("two entries are called \"Twice\"") != std::string::npos; }));
}
