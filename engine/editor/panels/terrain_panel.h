// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_panel.h
/// @brief ImGui panel for terrain sculpting, painting, and settings.
#pragma once

#include "editor/panels/i_panel.h"
#include "editor/tools/terrain_brush.h"

#include <filesystem>
#include <string>

namespace Vestige
{

class CommandHistory;
class Terrain;

/// @brief Draws the Terrain panel with sculpting/painting controls and settings.
class TerrainPanel : public IPanel
{
public:
    const char* displayName() const override { return "Terrain"; }

    /// @brief Draws the panel contents inside the current ImGui window.
    /// @param brush The terrain brush tool to configure.
    /// @param terrain The terrain to display info for.
    /// @param history Command history (for undo commands).
    void draw(TerrainBrush& brush, Terrain& terrain, CommandHistory& history);

    /// @brief Whether the panel is currently open/visible.
    bool isOpen() const override { return m_open; }

    /// @brief Sets every height to 0 as one undo step (3D_E-1112).
    static void flattenTerrain(Terrain& terrain, CommandHistory& history);

    /// @brief Sets every texel to layer 0 as one undo step (3D_E-1112).
    static void resetSplatmap(Terrain& terrain, CommandHistory& history);

    /// @brief Toggle panel visibility.
    void setOpen(bool open) override { m_open = open; }

    /// @brief Folder the Quick Save/Load buttons read and write (the
    ///        project's asset folder). Empty means the working directory.
    void setQuickSaveDirectory(std::filesystem::path dir) { m_quickSaveDir = std::move(dir); }

    /// @brief Where Quick Save/Load puts @a fileName.
    std::filesystem::path quickSavePath(const char* fileName) const;

    /// File names the Quick Save/Load buttons use inside the quick-save folder.
    static constexpr const char* kQuickHeightmapFile = "terrain_heightmap.r32";
    static constexpr const char* kQuickSplatmapFile = "terrain_splatmap.splat";

private:
    void drawSculptSection(TerrainBrush& brush);
    void drawPaintSection(TerrainBrush& brush, Terrain& terrain, CommandHistory& history);
    void drawSettingsSection(Terrain& terrain);
    void drawImportExportSection(Terrain& terrain, CommandHistory& history);
    void reportQuickResult(bool ok, const char* doneVerb, const std::filesystem::path& path);
    bool m_open = false;

    std::filesystem::path m_quickSaveDir;  ///< See setQuickSaveDirectory.
    std::string m_quickStatus;             ///< Last Quick Save/Load result, shown in the panel.
    bool m_quickStatusOk = true;

    /// @brief Sculpt mode to restore when the Sculpt tab shows after painting.
    TerrainBrushMode m_lastSculptMode = TerrainBrushMode::RAISE;

    // Auto-texture parameters (persisted across draws)
    float m_slopeGrassEnd = 0.3f;
    float m_slopeRockStart = 0.6f;
    float m_noiseScale = 0.05f;
    float m_noiseAmplitude = 0.12f;

    /// @brief Layer names for display.
    static constexpr const char* LAYER_NAMES[4] = {"Grass", "Rock", "Dirt", "Sand"};
};

} // namespace Vestige
