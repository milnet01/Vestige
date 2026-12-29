// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file environment_panel.h
/// @brief ImGui panel for environment painting — brush settings, palette, biome presets.
#pragma once

#include "editor/panels/i_panel.h"
#include "editor/tools/brush_tool.h"
#include "environment/biome_preset.h"
#include "environment/density_map.h"
#include "environment/terrain.h"

#include <filesystem>
#include <string>

namespace Vestige
{

class CommandHistory;
class FoliageManager;
class FoliageRenderer;

/// @brief Draws the Environment Painting panel with brush controls and foliage palette.
class EnvironmentPanel : public IPanel
{
public:
    const char* displayName() const override { return "Environment"; }

    /// @brief Draws the panel contents inside the current ImGui window.
    /// @param brushTool The brush tool to configure.
    /// @param manager The foliage manager (for stats display).
    /// @param history Command history (for undo commands).
    /// @param terrain Optional terrain for bank blend controls (nullptr = hide controls).
    void draw(BrushTool& brushTool, FoliageManager& manager, CommandHistory& history,
              Terrain* terrain = nullptr);

    /// @brief Highest brush density (per m^2) the panel accepts; matches the slider.
    static constexpr float MAX_BRUSH_DENSITY = 20.0f;

    /// @brief Clamps a typed brush density to [0.1, MAX_BRUSH_DENSITY]. Painting
    ///        reserves area*density instances, so an unbounded value could
    ///        exhaust memory.
    static float clampBrushDensity(float density);

    /// @brief Gets the biome library for preset access.
    BiomeLibrary& getBiomeLibrary() { return m_biomeLibrary; }

    /// @brief Names the file the user's biome presets are kept in, and loads
    ///        the ones it holds. A missing file is not an error. A damaged one
    ///        is never written over: saving presets then fails until it is
    ///        repaired or removed.
    void setUserPresetFile(const std::filesystem::path& path);

    /// @brief Keeps what the brush paints, one foliage type or a biome, as a
    ///        biome preset called @a name, in the library and in the preset file.
    /// @return What went wrong, for the user; empty when it was saved.
    std::string saveBrushAsBiome(const BrushTool& brushTool, const std::string& name);

    /// @brief Whether saving as @a name would replace a biome the user saved,
    ///        here or, meanwhile, in another editor.
    bool wouldReplaceBiome(const std::string& name) const;

    /// @brief Whether the panel is currently open/visible.
    bool isOpen() const override { return m_open; }

    /// @brief Toggle panel visibility.
    void setOpen(bool open) override { m_open = open; }

    /// @brief Gets the density map (creates on first access if terrain is set).

private:
    bool m_open = false;
    BiomeLibrary m_biomeLibrary;
    int m_selectedBiome = 0;
    /// @brief The box that asks before a biome of the same name is replaced.
    void drawReplaceBiomeModal(const BrushTool& brushTool);

    /// @brief Saves the brush under the typed name and says how it went.
    void saveNamedBiome(const BrushTool& brushTool);

    /// @brief The wind sliders of one foliage type.
    void drawTypeWindSliders(FoliageManager& manager, uint32_t typeId, CommandHistory& history);

    FoliageWind m_windBeforeDrag;  ///< The type's wind when a wind slider was grabbed.

    std::filesystem::path m_userPresetFile;  ///< Empty when presets cannot be saved.
    char m_newBiomeName[64] = {};
    std::string m_biomeMessage;  ///< The last save's outcome, shown under the button.

    // Density map

    // Bank blend
    Terrain::BankBlendConfig m_bankBlendConfig;
    glm::vec2 m_bankWaterCenter{0.0f};
    glm::vec2 m_bankWaterHalfExtent{25.0f};
};

} // namespace Vestige
