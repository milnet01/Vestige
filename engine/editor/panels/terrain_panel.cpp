// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_panel.cpp
/// @brief ImGui panel for terrain sculpting, painting, and settings.

#include "editor/panels/terrain_panel.h"
#include "editor/command_history.h"
#include "editor/commands/terrain_sculpt_command.h"
#include "editor/dialog_layout.h"
#include "environment/terrain.h"
#include "core/logger.h"

#include <imgui.h>

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

void TerrainPanel::draw(TerrainBrush& brush, Terrain& terrain, CommandHistory& history)
{
    if (!m_open) return;

    if (!beginPanel("Terrain", &m_open, ImVec2(420.0f, 520.0f)))
    {
        ImGui::End();
        return;
    }

    if (!terrain.isInitialized())
    {
        ImGui::TextDisabled("No terrain loaded.");
        ImGui::End();
        return;
    }

    // Terrain info header
    const auto& cfg = terrain.getConfig();
    ImGui::Text("Heightmap: %dx%d (%.0fm x %.0fm)",
                cfg.width, cfg.depth,
                static_cast<double>(terrain.getWorldWidth()),
                static_cast<double>(terrain.getWorldDepth()));
    ImGui::Separator();

    // Tab bar for sculpt / paint / settings
    if (ImGui::BeginTabBar("TerrainTabs"))
    {
        if (ImGui::BeginTabItem("Sculpt"))
        {
            drawSculptSection(brush);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Paint"))
        {
            drawPaintSection(brush, terrain, history);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Settings"))
        {
            drawSettingsSection(terrain);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Import/Export"))
        {
            drawImportExportSection(terrain, history);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
}

void TerrainPanel::drawSculptSection(TerrainBrush& brush)
{
    // Enable/disable brush
    bool active = brush.isActive();
    if (ImGui::Checkbox("Enable Terrain Brush", &active))
    {
        brush.setEnabled(active);
    }

    ImGui::Spacing();

    // The Paint tab switches the brush to PAINT; coming back here gives it
    // the sculpt mode it had before, so the brush does not keep painting.
    if (brush.mode == TerrainBrushMode::PAINT)
    {
        brush.mode = m_lastSculptMode;
    }
    m_lastSculptMode = brush.mode;

    // Mode selection
    ImGui::Text("Mode:");
    int modeInt = static_cast<int>(brush.mode);

    // Only show sculpt modes (not PAINT)
    if (ImGui::RadioButton("Raise", modeInt == 0)) brush.mode = TerrainBrushMode::RAISE;
    ImGui::SameLine();
    if (ImGui::RadioButton("Lower", modeInt == 1)) brush.mode = TerrainBrushMode::LOWER;
    if (ImGui::RadioButton("Smooth", modeInt == 2)) brush.mode = TerrainBrushMode::SMOOTH;
    ImGui::SameLine();
    if (ImGui::RadioButton("Flatten", modeInt == 3)) brush.mode = TerrainBrushMode::FLATTEN;

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Brush parameters
    ImGui::SliderFloat("Radius", &brush.radius, 1.0f, 50.0f, "%.1f m",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Strength", &brush.strength, 0.01f, 2.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Falloff", &brush.falloff, 0.0f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);

    ImGui::Spacing();

    // Hints
    ImGui::TextWrapped("Hold LMB on terrain to sculpt. "
                       "Alt+LMB to orbit camera instead.");
}

void TerrainPanel::drawPaintSection(TerrainBrush& brush, Terrain& terrain, CommandHistory& history)
{
    // Enable/disable brush
    bool active = brush.isActive();
    if (ImGui::Checkbox("Enable Terrain Brush", &active))
    {
        brush.setEnabled(active);
    }

    // Switch to paint mode when this tab is visible
    if (brush.isActive() && brush.mode != TerrainBrushMode::PAINT)
    {
        brush.mode = TerrainBrushMode::PAINT;
    }

    ImGui::Spacing();

    // Layer selection
    ImGui::Text("Paint Layer:");
    for (int i = 0; i < 4; ++i)
    {
        if (i > 0) sameLineIfFits(fittedButtonWidth(LAYER_NAMES[i], 60.0f));

        // Color preview square
        ImVec4 colors[4] = {
            {0.3f, 0.6f, 0.2f, 1.0f},  // Grass (green)
            {0.5f, 0.5f, 0.5f, 1.0f},  // Rock (grey)
            {0.6f, 0.4f, 0.2f, 1.0f},  // Dirt (brown)
            {0.9f, 0.8f, 0.5f, 1.0f},  // Sand (tan)
        };

        ImGui::PushID(i);
        bool selected = (brush.paintChannel == i);
        if (selected)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, colors[i]);
        }

        if (fittedButton(LAYER_NAMES[i], 60.0f))
        {
            brush.paintChannel = i;
        }

        if (selected)
        {
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Brush parameters
    ImGui::SliderFloat("Radius", &brush.radius, 1.0f, 50.0f, "%.1f m",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Strength", &brush.strength, 0.01f, 2.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Falloff", &brush.falloff, 0.0f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);

    ImGui::Spacing();
    ImGui::TextWrapped("Hold LMB on terrain to paint. "
                       "Weights are auto-normalized so all layers sum to 1.");

    // --- Auto-texture section ---
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::Text("Auto-Texture (Slope/Altitude)");
    ImGui::Spacing();

    ImGui::SliderFloat("Slope Grass End", &m_slopeGrassEnd, 0.05f, 0.8f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Slope Rock Start", &m_slopeRockStart, 0.1f, 0.95f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Noise Scale", &m_noiseScale, 0.005f, 0.2f, "%.3f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Noise Amount", &m_noiseAmplitude, 0.0f, 0.3f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);

    ImGui::Spacing();
    if (ImGui::Button("Generate Auto-Texture"))
    {
        Terrain::AutoTextureConfig cfg;
        cfg.slopeGrassEnd = m_slopeGrassEnd;
        cfg.slopeRockStart = m_slopeRockStart;
        cfg.noiseScale = m_noiseScale;
        cfg.noiseAmplitude = m_noiseAmplitude;
        recordSplatEdit(terrain, history, "Generate auto-texture", [&terrain, &cfg]()
        {
            terrain.generateAutoTexture(cfg);
            return true;
        });
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Generates splatmap from terrain slope and altitude.\n"
                          "Manual paint overrides this. Layers: Grass/Rock/Dirt/Sand.");
    }
}

void TerrainPanel::drawSettingsSection(Terrain& terrain)
{
    const auto& cfg = terrain.getConfig();

    ImGui::Text("Width: %d", cfg.width);
    ImGui::Text("Depth: %d", cfg.depth);
    ImGui::Text("Height Scale: %.1f m", static_cast<double>(cfg.heightScale));
    ImGui::Text("Grid Resolution: %d", cfg.gridResolution);
    ImGui::Text("LOD Levels: %d", cfg.maxLodLevels);
    ImGui::Text("Base LOD Distance: %.1f m", static_cast<double>(cfg.baseLodDistance));
    ImGui::Text("Origin: (%.1f, %.1f, %.1f)",
                static_cast<double>(cfg.origin.x),
                static_cast<double>(cfg.origin.y),
                static_cast<double>(cfg.origin.z));
}

void TerrainPanel::flattenTerrain(Terrain& terrain, CommandHistory& history)
{
    const int w = terrain.getWidth();
    const int d = terrain.getDepth();
    std::vector<float> before;
    before.reserve(static_cast<size_t>(w) * static_cast<size_t>(d));
    for (int z = 0; z < d; ++z)
    {
        for (int x = 0; x < w; ++x)
        {
            before.push_back(terrain.getRawHeight(x, z));
        }
    }
    std::vector<float> after(before.size(), 0.0f);
    history.execute(std::make_unique<TerrainSculptCommand>(
        terrain, 0, 0, w, d, std::move(before), std::move(after)));
}

void TerrainPanel::resetSplatmap(Terrain& terrain, CommandHistory& history)
{
    const int w = terrain.getWidth();
    const int d = terrain.getDepth();
    std::vector<glm::vec4> before;
    before.reserve(static_cast<size_t>(w) * static_cast<size_t>(d));
    for (int z = 0; z < d; ++z)
    {
        for (int x = 0; x < w; ++x)
        {
            before.push_back(terrain.getSplatWeight(x, z));
        }
    }
    std::vector<glm::vec4> after(before.size(), glm::vec4(1.0f, 0.0f, 0.0f, 0.0f));
    history.execute(std::make_unique<TerrainPaintCommand>(
        terrain, 0, 0, w, d, std::move(before), std::move(after)));
}

std::filesystem::path TerrainPanel::quickSavePath(const char* fileName) const
{
    return m_quickSaveDir / fileName;
}

void TerrainPanel::reportQuickResult(bool ok, const char* doneVerb,
                                     const std::filesystem::path& path)
{
    m_quickStatusOk = ok;
    m_quickStatus = ok ? std::string(doneVerb) + " " + path.string()
                       : "Failed: " + path.string() + " (see the log)";
}

void TerrainPanel::drawImportExportSection(Terrain& terrain, CommandHistory& history)
{
    ImGui::TextWrapped("Import/export heightmap and splatmap data.");
    ImGui::Spacing();

    // Both wipe the whole terrain, so each is one undo step (3D_E-1112).
    if (ImGui::Button("Flatten Terrain"))
    {
        flattenTerrain(terrain, history);
        Logger::info("Terrain flattened");
    }

    if (ImGui::Button("Reset Splatmap"))
    {
        resetSplatmap(terrain, history);
        Logger::info("Splatmap reset to layer 0");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("Quick Save/Load:");

    // Quick files live in the project's asset folder, not wherever the
    // editor was started from; each result shows below the buttons.
    const std::filesystem::path heightPath = quickSavePath(kQuickHeightmapFile);
    const std::filesystem::path splatPath = quickSavePath(kQuickSplatmapFile);

    if (ImGui::Button("Save Heightmap (.r32)"))
    {
        reportQuickResult(terrain.saveHeightmap(heightPath), "Saved", heightPath);
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Heightmap (.r32)"))
    {
        const bool isLoaded = recordHeightEdit(terrain, history, "Load heightmap", [&]()
            { return terrain.loadHeightmap(heightPath); });
        reportQuickResult(isLoaded, "Loaded", heightPath);
    }

    if (ImGui::Button("Save Splatmap (.splat)"))
    {
        reportQuickResult(terrain.saveSplatmap(splatPath), "Saved", splatPath);
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Splatmap (.splat)"))
    {
        const bool isLoaded = recordSplatEdit(terrain, history, "Load splatmap", [&]()
            { return terrain.loadSplatmap(splatPath); });
        reportQuickResult(isLoaded, "Loaded", splatPath);
    }

    if (!m_quickStatus.empty())
    {
        const ImVec4 colour = m_quickStatusOk ? ImVec4(0.6f, 0.9f, 0.6f, 1.0f)
                                              : ImVec4(1.0f, 0.45f, 0.35f, 1.0f);
        ImGui::TextColored(colour, "%s", m_quickStatus.c_str());
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Terrain is also saved/loaded with scene files (Ctrl+S).");
}

} // namespace Vestige
