// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file navigation_panel.cpp
/// @brief NavigationPanel implementation.

#include "editor/panels/navigation_panel.h"
#include "editor/dialog_layout.h"
#include "systems/navigation_system.h"

#include <imgui.h>

#include <cstdio>

namespace Vestige
{

void NavigationPanel::draw(NavigationSystem* navSystem, Scene* scene)
{
    if (!m_open) return;

    if (!beginPanel("Navigation", &m_open, ImVec2(520.0f, 520.0f)))
    {
        ImGui::End();
        return;
    }

    if (!navSystem)
    {
        ImGui::TextDisabled("NavigationSystem not registered.");
        ImGui::End();
        return;
    }

    // -- Status header --
    if (navSystem->hasNavMesh())
    {
        ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.5f, 1.0f), "Navmesh: built");
        const NavMeshBuilder& builder = navSystem->getBuilder();
        ImGui::Text("Polygons: %d", builder.getPolyCount());
        ImGui::Text("Last bake: %.1f ms", static_cast<double>(builder.getLastBuildTimeMs()));
    }
    else
    {
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "Navmesh: not baked");
    }
    ImGui::Separator();

    // -- Visualisation --
    ImGui::Checkbox("Show polygon overlay", &m_visualize);
    if (m_visualize)
    {
        ImGui::ColorEdit3("Overlay color", &m_overlayColor.x,
                          ImGuiColorEditFlags_NoInputs);
        ImGui::DragFloat("Overlay lift (m)", &m_overlayLift,
                         0.005f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
    }
    ImGui::Separator();

    // -- Bake config --
    if (ImGui::CollapsingHeader("Bake config", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::DragFloat("Cell size (m)",       &m_config.cellSize,
                         0.01f, 0.05f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Cell height (m)",     &m_config.cellHeight,
                         0.01f, 0.05f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Agent height (m)",    &m_config.agentHeight,
                         0.05f, 0.5f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Agent radius (m)",    &m_config.agentRadius,
                         0.01f, 0.05f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Agent max climb (m)", &m_config.agentMaxClimb,
                         0.01f, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Agent max slope (deg)", &m_config.agentMaxSlope,
                         1.0f, 0.0f, 90.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Region min size",     &m_config.regionMinSize,
                         1.0f, 0.0f, 1024.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Region merge size",   &m_config.regionMergeSize,
                         1.0f, 0.0f, 1024.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Edge max length (m)", &m_config.edgeMaxLen,
                         0.5f, 0.0f, 64.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Edge max error",      &m_config.edgeMaxError,
                         0.05f, 0.1f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragInt("Verts per polygon",     &m_config.vertsPerPoly,
                       1, 3, 6, "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Detail sample dist",  &m_config.detailSampleDist,
                         0.5f, 0.0f, 32.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragFloat("Detail sample max err", &m_config.detailSampleMaxError,
                         0.05f, 0.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    }
    ImGui::Separator();

    // -- Bake / clear actions --
    const bool sceneAvailable = scene != nullptr;
    const bool baking = navSystem->isBakingNavMesh();
    if (baking)
    {
        const int done = navSystem->bakeStepsDone();
        constexpr int TOTAL = NavMeshBuildProgress::STEP_COUNT;
        char label[32];
        std::snprintf(label, sizeof(label), "Step %d / %d", done, TOTAL);
        ImGui::TextUnformatted("Baking navmesh...");
        ImGui::ProgressBar(static_cast<float>(done) / static_cast<float>(TOTAL),
                           ImVec2(-1.0f, 0.0f), label);
        if (ImGui::Button("Cancel bake"))
        {
            navSystem->cancelBakeNavMesh();
        }
    }
    else
    {
        if (!sceneAvailable) ImGui::BeginDisabled();
        if (ImGui::Button("Bake navmesh"))
        {
            navSystem->startBakeNavMesh(*scene, m_config);
        }
        if (!sceneAvailable) ImGui::EndDisabled();
    }

    ImGui::SameLine();

    const bool canClear = navSystem->hasNavMesh();
    if (!canClear) ImGui::BeginDisabled();
    if (ImGui::Button("Clear"))
    {
        navSystem->clearNavMesh();
    }
    if (!canClear) ImGui::EndDisabled();

    if (!baking && navSystem->hasBakeFailed())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                           "The bake made no navmesh: is there a floor to walk on? (see log)");
    }
    if (!sceneAvailable)
    {
        ImGui::TextDisabled("(load a scene to enable baking)");
    }

    ImGui::End();
}

} // namespace Vestige
