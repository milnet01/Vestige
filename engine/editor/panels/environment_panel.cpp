// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file environment_panel.cpp
/// @brief EnvironmentPanel implementation — brush tool ImGui controls.
#include "editor/panels/environment_panel.h"
#include "editor/dialog_layout.h"
#include "editor/command_history.h"
#include "editor/commands/clear_foliage_command.h"
#include "editor/commands/component_property_command.h"
#include "editor/commands/density_paint_command.h"
#include "editor/commands/terrain_sculpt_command.h"
#include "core/logger.h"
#include "environment/foliage_manager.h"
#include "utils/atomic_write.h"
#include "utils/json_dump.h"

#include <imgui.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Vestige
{

float EnvironmentPanel::clampBrushDensity(float density)
{
    return std::clamp(density, 0.1f, MAX_BRUSH_DENSITY);
}

/// Reads the user presets in `path` into `library`. True when every entry was
/// read, or there is no file.
static bool readUserPresetFile(const std::filesystem::path& path, BiomeLibrary& library)
{
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
    {
        return true;
    }
    try
    {
        std::ifstream in(path);
        return library.deserializeUserPresets(nlohmann::json::parse(in)) == 0;
    }
    catch (const nlohmann::json::exception& e)
    {
        Logger::warning("Biome presets: " + path.string() + ": " + e.what());
        return false;
    }
}

void EnvironmentPanel::setUserPresetFile(const std::filesystem::path& path)
{
    m_userPresetFile = path;
    if (!readUserPresetFile(path, m_biomeLibrary))
    {
        Logger::warning("Biome presets: " + path.string()
                        + " is damaged; it is left as it is and new presets are not saved");
        m_userPresetFile.clear();
    }
}

std::string EnvironmentPanel::saveBrushAsBiome(const BrushTool& brushTool, const std::string& name)
{
    if (m_userPresetFile.empty())
    {
        return "Not saved: the biome preset file is missing or damaged (see the Console).";
    }

    // Another editor may have saved a biome since this one read the file.
    BiomeLibrary onDisk;
    if (!readUserPresetFile(m_userPresetFile, onDisk))
    {
        return "Not saved: the biome preset file is damaged (see the Console).";
    }
    m_biomeLibrary.mergeUserPresets(onDisk);

    BiomePreset preset;
    if (brushTool.mode == BrushTool::Mode::BIOME)
    {
        preset = brushTool.biome;
    }
    else
    {
        preset.foliageLayers = {{brushTool.selectedTypeId, brushTool.density}};
    }
    if (preset.foliageLayers.empty() && preset.scatterLayers.empty() && preset.treeLayers.empty())
    {
        return "Not saved: the brush holds no plants. Choose a biome or a plant first.";
    }
    preset.name = name;
    if (!m_biomeLibrary.saveUserPreset(preset))
    {
        return "Not saved: type a name that no built-in biome uses.";
    }

    const std::string text = JsonDump::toText(m_biomeLibrary.serializeUserPresets(), 4);
    const AtomicWrite::Status status = AtomicWrite::writeFile(m_userPresetFile, text);
    if (!AtomicWrite::wasWritten(status))
    {
        return std::string("Kept for this session only: writing the file failed (")
             + AtomicWrite::describe(status) + ").";
    }
    return {};
}

bool EnvironmentPanel::wouldReplaceBiome(const std::string& name) const
{
    if (m_userPresetFile.empty())
    {
        return false;  // nothing can be saved
    }
    BiomeLibrary onDisk;
    return m_biomeLibrary.hasUserPreset(name)
        || (readUserPresetFile(m_userPresetFile, onDisk) && onDisk.hasUserPreset(name));
}

void EnvironmentPanel::saveNamedBiome(const BrushTool& brushTool)
{
    const std::string problem = saveBrushAsBiome(brushTool, m_newBiomeName);
    m_biomeMessage = problem.empty() ? "Biome saved." : problem;
}

void EnvironmentPanel::drawReplaceBiomeModal(const BrushTool& brushTool)
{
    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Replace Biome", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        return;
    }
    ImGui::Text("A biome called \"%s\" already exists.", m_newBiomeName);
    ImGui::TextUnformatted("Replacing it removes the plants that are in it now.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (fittedButton("Replace", 120.0f))
    {
        ImGui::CloseCurrentPopup();
        saveNamedBiome(brushTool);
    }
    sameLineInBox(fittedButtonWidth("Cancel", 120.0f));
    if (cancelButton("Cancel", 120.0f))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EnvironmentPanel::drawTypeWindSliders(FoliageManager& manager, uint32_t typeId,
                                           CommandHistory& history)
{
    const FoliageWind before = manager.getTypeWind(typeId);
    FoliageWind wind = before;

    // The plants follow the slider while it is dragged; letting go makes the
    // whole drag one undo step.
    const auto slider = [&](const char* label, float& value, float maximum, const char* format)
    {
        const bool changed = ImGui::SliderFloat(label, &value, 0.0f, maximum, format,
                                                ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemActivated())
        {
            m_windBeforeDrag = before;
        }
        if (changed)
        {
            manager.setTypeWind(typeId, wind);
        }
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            history.execute(std::make_unique<ComponentPropertyCommand<FoliageWind>>(
                m_windBeforeDrag, wind, "Change plant wind",
                [&manager, typeId](const FoliageWind& w) { manager.setTypeWind(typeId, w); }));
        }
    };
    slider("Wind Amplitude", wind.amplitude, 0.5f, "%.3f m");
    slider("Wind Frequency", wind.frequency, 10.0f, "%.1f");
    ImGui::TextDisabled("Sways every plant of this type");
}

void EnvironmentPanel::draw(BrushTool& brushTool, FoliageManager& manager,
                             CommandHistory& history, Terrain* terrain)
{

    if (!m_open) return;

    if (!beginPanel("Environment", &m_open))
    {
        ImGui::End();
        return;
    }

    // Enable/disable brush
    bool brushEnabled = brushTool.isActive();
    if (ImGui::Checkbox("Enable Brush", &brushEnabled))
    {
        brushTool.setEnabled(brushEnabled, manager, history);
    }

    if (!brushEnabled)
    {
        ImGui::TextDisabled("Enable the brush to start painting.");
        ImGui::Separator();

        // Stats even when disabled
        ImGui::Text("Total instances: %d", manager.getTotalFoliageCount());
        ImGui::Text("Active chunks: %d", manager.getChunkCount());

        // Clear all button
        if (manager.getTotalFoliageCount() > 0)
        {
            ImGui::Separator();
            if (ImGui::Button("Clear All Foliage"))
            {
                history.execute(std::make_unique<ClearFoliageCommand>(manager));
            }
        }

        ImGui::End();
        return;
    }

    ImGui::Separator();

    // Mode selector
    ImGui::Text("Mode:");
    ImGui::SameLine();

    int modeInt = static_cast<int>(brushTool.mode);
    // One name per BrushTool::Mode, in order.
    const char* modeNames[] = {"Foliage", "Scatter", "Tree", "Eraser", "Density", "Biome"};
    static_assert(static_cast<int>(BrushTool::Mode::BIOME) + 1 == IM_ARRAYSIZE(modeNames),
                  "modeNames must list every BrushTool::Mode");
    if (ImGui::Combo("##Mode", &modeInt, modeNames, IM_ARRAYSIZE(modeNames)))
    {
        brushTool.mode = static_cast<BrushTool::Mode>(modeInt);
    }

    ImGui::Separator();

    // Brush settings
    ImGui::Text("Brush Settings");

    ImGui::SliderFloat("Radius", &brushTool.radius, 0.5f, 50.0f, "%.1f m",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::InputFloat("##RadiusInput", &brushTool.radius, 0.5f, 1.0f, "%.1f");
    if (brushTool.radius < 0.5f) brushTool.radius = 0.5f;
    if (brushTool.radius > 50.0f) brushTool.radius = 50.0f;

    ImGui::SliderFloat("Density", &brushTool.density, 0.1f, 20.0f, "%.1f /m\xC2\xB2",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::InputFloat("##DensityInput", &brushTool.density, 0.5f, 1.0f, "%.1f");
    brushTool.density = clampBrushDensity(brushTool.density);

    ImGui::SliderFloat("Falloff", &brushTool.falloff, 0.0f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Stamp Spacing", &brushTool.stampSpacing, 0.1f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);

    ImGui::Separator();

    // Foliage type config (only in foliage mode)
    if (brushTool.mode == BrushTool::Mode::FOLIAGE)
    {
        ImGui::Text("Foliage Type");

        // Type selector
        int typeId = static_cast<int>(brushTool.selectedTypeId);
        const char* typeNames[] = {"Short Grass", "Tall Grass", "Flowers", "Ferns"};
        if (ImGui::Combo("Type", &typeId, typeNames, IM_ARRAYSIZE(typeNames)))
        {
            brushTool.selectedTypeId = static_cast<uint32_t>(typeId);
        }

        ImGui::SliderFloat("Min Scale", &brushTool.foliageConfig.minScale, 0.1f, 3.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Max Scale", &brushTool.foliageConfig.maxScale, 0.1f, 3.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        if (brushTool.foliageConfig.minScale > brushTool.foliageConfig.maxScale)
        {
            brushTool.foliageConfig.maxScale = brushTool.foliageConfig.minScale;
        }

        drawTypeWindSliders(manager, brushTool.selectedTypeId, history);

        ImGui::ColorEdit3("Tint Variation", &brushTool.foliageConfig.tintVariation.x);
    }

    // Scatter type config (only in scatter mode)
    if (brushTool.mode == BrushTool::Mode::SCATTER)
    {
        ImGui::Text("Scatter Type");

        int typeId = static_cast<int>(brushTool.selectedTypeId);
        const char* scatterNames[] = {"Small Rock", "Large Rock", "Debris", "Pebbles"};
        if (ImGui::Combo("Scatter Type", &typeId, scatterNames, IM_ARRAYSIZE(scatterNames)))
        {
            brushTool.selectedTypeId = static_cast<uint32_t>(typeId);
        }

        ImGui::SliderFloat("Min Scale##scatter", &brushTool.scatterConfig.minScale,
                           0.1f, 5.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Max Scale##scatter", &brushTool.scatterConfig.maxScale,
                           0.1f, 5.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (brushTool.scatterConfig.minScale > brushTool.scatterConfig.maxScale)
        {
            brushTool.scatterConfig.maxScale = brushTool.scatterConfig.minScale;
        }

        ImGui::SliderFloat("Surface Alignment", &brushTool.scatterConfig.surfaceAlignment,
                           0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextDisabled("0 = upright, 1 = fully aligned to surface");
    }

    // Tree species config (only in tree mode)
    if (brushTool.mode == BrushTool::Mode::TREE)
    {
        ImGui::Text("Tree Species");

        int speciesId = static_cast<int>(brushTool.selectedSpeciesId);
        const char* speciesNames[] = {"Olive", "Cedar", "Palm", "Oak"};
        if (ImGui::Combo("Species", &speciesId, speciesNames, IM_ARRAYSIZE(speciesNames)))
        {
            brushTool.selectedSpeciesId = static_cast<uint32_t>(speciesId);
        }

        ImGui::SliderFloat("Min Scale##tree", &brushTool.treeConfig.minScale,
                           0.3f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Max Scale##tree", &brushTool.treeConfig.maxScale,
                           0.3f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (brushTool.treeConfig.minScale > brushTool.treeConfig.maxScale)
        {
            brushTool.treeConfig.maxScale = brushTool.treeConfig.minScale;
        }

        ImGui::SliderFloat("Min Spacing", &brushTool.treeConfig.minSpacing,
                           1.0f, 15.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextDisabled("Trees closer than this will be rejected");
    }

    if (brushTool.mode == BrushTool::Mode::BIOME)
    {
        ImGui::Text("Biome: %s", brushTool.biome.name.empty()
                                     ? "none - pick one below and apply it"
                                     : brushTool.biome.name.c_str());
        ImGui::TextDisabled("Each layer has its own density");
    }

    // Density map controls (only in DENSITY mode)
    if (brushTool.mode == BrushTool::Mode::DENSITY)
    {
        // 3D_E-0632: paint into the SCENE's mask, held by FoliageManager, not
        // into a panel-local one. The panel is not reachable from the scene
        // serialiser, so a mask owned here was discarded on every save.
        DensityMap& densityMap = manager.getDensityMap();

        ImGui::Text("Density Map");

        if (!densityMap.isInitialized())
        {
            if (ImGui::Button("Create Density Map"))
            {
                // Default: covers 256x256m centered at origin, 1 texel/m
                DensityMap created;
                created.initialize(-128.0f, -128.0f, 256.0f, 256.0f, 1.0f);
                history.execute(std::make_unique<ComponentPropertyCommand<DensityMap>>(
                    densityMap, std::move(created), "Create density map",
                    [&densityMap](const DensityMap& map) { densityMap = map; }));
            }
            ImGui::TextDisabled("No density map. Create one to start painting.");
        }
        else
        {
            brushTool.densityMap = &densityMap;

            ImGui::Text("Size: %dx%d (%.0fm x %.0fm)",
                        densityMap.getWidth(), densityMap.getHeight(),
                        static_cast<double>(densityMap.getWorldExtent().x),
                        static_cast<double>(densityMap.getWorldExtent().y));

            ImGui::SliderFloat("Paint Value", &brushTool.densityPaintValue, 0.0f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::TextDisabled("0 = block foliage, 1 = allow foliage");

            ImGui::SliderFloat("Strength", &brushTool.densityPaintStrength, 0.01f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);

            // Undoable, like a painted stroke (3D_E-1112).
            const auto fillUndoable = [&densityMap, &history](float value)
            {
                const std::vector<float> before = densityMap.snapshot();
                densityMap.fill(value);
                history.execute(std::make_unique<DensityPaintCommand>(
                    densityMap, before, densityMap.snapshot()));
            };
            if (ImGui::Button("Fill All"))
            {
                fillUndoable(1.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear All"))
            {
                fillUndoable(0.0f);
            }
        }
    }
    else
    {
        // When not in density mode, still link density map if it exists.
        // Fetched here rather than reusing the reference above — that one is
        // scoped to the density-mode branch (3D_E-0632).
        DensityMap& sceneDensityMap = manager.getDensityMap();
        if (sceneDensityMap.isInitialized())
        {
            brushTool.densityMap = &sceneDensityMap;
        }
        else
        {
            brushTool.densityMap = nullptr;
        }
    }

    // Bank blend controls
    if (terrain && terrain->isInitialized())
    {
        ImGui::Separator();
        if (ImGui::CollapsingHeader("Bank Blending"))
        {
            ImGui::SliderFloat("Blend Width", &m_bankBlendConfig.blendWidth,
                               0.5f, 15.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::TextDisabled("Distance from water edge to blend bank material");

            const char* channelNames[] = {"R (Grass)", "G (Rock)", "B (Dirt)", "A (Sand)"};
            ImGui::Combo("Bank Material", &m_bankBlendConfig.bankChannel, channelNames,
                         IM_ARRAYSIZE(channelNames));

            ImGui::SliderFloat("Bank Strength", &m_bankBlendConfig.bankStrength,
                               0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);

            ImGui::DragFloat2("Water Center", &m_bankWaterCenter.x, 0.5f);
            ImGui::DragFloat2("Water Half-Extent", &m_bankWaterHalfExtent.x, 0.5f, 1.0f, 500.0f,
                              "%.3f", ImGuiSliderFlags_AlwaysClamp);

            if (ImGui::Button("Apply Bank Blend"))
            {
                recordSplatEdit(*terrain, history, "Blend water bank", [this, terrain]()
                {
                    terrain->applyBankBlend(m_bankWaterCenter, m_bankWaterHalfExtent,
                                            m_bankBlendConfig);
                    return true;
                });
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Blends bank material into terrain splatmap\n"
                                  "near the water body edges.");
            }
        }
    }

    ImGui::Separator();

    // Stats
    ImGui::Text("Statistics");
    ImGui::Text("Total instances: %d", manager.getTotalFoliageCount());
    ImGui::Text("Active chunks: %d", manager.getChunkCount());

    // Clear all button
    if (manager.getTotalFoliageCount() > 0)
    {
        ImGui::Separator();
        if (ImGui::Button("Clear All Foliage"))
        {
            history.execute(std::make_unique<ClearFoliageCommand>(manager));
        }
    }

    // Biome presets
    ImGui::Separator();
    ImGui::Text("Biome Presets");
    {
        auto names = m_biomeLibrary.getPresetNames();
        if (!names.empty())
        {
            // Build combo items
            std::string preview = (m_selectedBiome >= 0 && m_selectedBiome < static_cast<int>(names.size()))
                ? names[static_cast<size_t>(m_selectedBiome)] : "None";
            if (ImGui::BeginCombo("Biome", preview.c_str()))
            {
                for (int i = 0; i < static_cast<int>(names.size()); ++i)
                {
                    bool selected = (i == m_selectedBiome);
                    // User presets share this list, so the text need not be unique.
                    ImGui::PushID(i);
                    if (ImGui::Selectable(names[static_cast<size_t>(i)].c_str(), selected))
                    {
                        m_selectedBiome = i;
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }

            if (ImGui::Button("Apply Biome to Brush"))
            {
                if (m_selectedBiome >= 0 && m_selectedBiome < m_biomeLibrary.getPresetCount())
                {
                    const auto& preset = m_biomeLibrary.getPreset(m_selectedBiome);
                    brushTool.mode = BrushTool::Mode::BIOME;
                    brushTool.biome = preset;
                    // The user can edit the preset file by hand.
                    const auto keepSane = [](float& density)
                    { density = std::clamp(density, 0.0f, MAX_BRUSH_DENSITY); };
                    for (auto& layer : brushTool.biome.foliageLayers) keepSane(layer.density);
                    for (auto& layer : brushTool.biome.scatterLayers) keepSane(layer.density);
                    for (auto& layer : brushTool.biome.treeLayers) keepSane(layer.density);
                }
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("The brush then paints all of the biome's plants, rocks and trees");
            }
        }

        ImGui::InputText("New Biome Name", m_newBiomeName, sizeof(m_newBiomeName));
        // Only these two modes paint with something a biome holds.
        ImGui::BeginDisabled(brushTool.mode != BrushTool::Mode::FOLIAGE
                             && brushTool.mode != BrushTool::Mode::BIOME);
        if (ImGui::Button("Save Brush as Biome"))
        {
            if (wouldReplaceBiome(m_newBiomeName))
            {
                m_biomeMessage.clear();
                ImGui::OpenPopup("Replace Biome");
            }
            else
            {
                saveNamedBiome(brushTool);
            }
        }
        ImGui::EndDisabled();
        drawReplaceBiomeModal(brushTool);
        if (!m_biomeMessage.empty())
        {
            ImGui::TextWrapped("%s", m_biomeMessage.c_str());
        }
    }

    // Shortcut hints
    ImGui::Separator();
    ImGui::TextDisabled("LMB: paint  |  [ / ]: radius");
    ImGui::TextDisabled("Shift+[ / ]: density");

    ImGui::End();
}

} // namespace Vestige
