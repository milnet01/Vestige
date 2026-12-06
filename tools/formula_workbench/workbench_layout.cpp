// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "workbench_layout.h"

#include <imgui_internal.h>

namespace Vestige
{

const std::vector<const char*>& workbenchPanelTitles()
{
    static const std::vector<const char*> kTitles = {
        "Template Browser",
        "Preset Browser",
        "Fitting Controls",
        "Curve Visualizer",
        "###FormulaNodeEditorPanel",
        "Data Editor",
        "Validation",
        "Suggestions (LLM)",
        "Discover via PySR",
    };
    return kTitles;
}

bool ensureWorkbenchDefaultLayout(ImGuiID dockspaceId, ImVec2 size)
{
    if (ImGui::DockBuilderGetNode(dockspaceId) != nullptr)
    {
        return false;  // a saved (or already built) layout
    }

    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, size);

    // Left: pick a formula. Right: fit it. Bottom: data and checks.
    // Centre: the curve, with the node editor as a tab beside it.
    ImGuiID centre = dockspaceId;
    ImGuiID left = 0;
    ImGuiID right = 0;
    ImGuiID bottom = 0;
    ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.20f, &left, &centre);
    ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.28f, &right, &centre);
    ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.32f, &bottom, &centre);

    ImGui::DockBuilderDockWindow("Template Browser", left);
    ImGui::DockBuilderDockWindow("Preset Browser", left);
    ImGui::DockBuilderDockWindow("Fitting Controls", right);
    ImGui::DockBuilderDockWindow("Curve Visualizer", centre);
    ImGui::DockBuilderDockWindow("###FormulaNodeEditorPanel", centre);
    ImGui::DockBuilderDockWindow("Data Editor", bottom);
    ImGui::DockBuilderDockWindow("Validation", bottom);
    ImGui::DockBuilderDockWindow("Suggestions (LLM)", bottom);
    ImGui::DockBuilderDockWindow("Discover via PySR", bottom);

    ImGui::DockBuilderFinish(dockspaceId);
    return true;
}

}  // namespace Vestige
