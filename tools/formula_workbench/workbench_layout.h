// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT
#pragma once

#include <imgui.h>

#include <vector>

namespace Vestige
{

/// @file workbench_layout.h
/// @brief First-launch dock layout for the Formula Workbench (3D_E-1064).
///
/// With no saved `imgui.ini`, every Workbench window opens at ImGui's default
/// spot and they pile on top of each other. This builds one tiled layout.

/// @brief Titles of the windows the default layout places, as the Workbench
///        passes them to `ImGui::Begin` (the node editor's is its `###` id).
const std::vector<const char*>& workbenchPanelTitles();

/// @brief Builds the default layout in @p dockspaceId when ImGui has no dock node
///        for it yet (first launch). A saved layout is left alone. Call once per
///        frame, before `ImGui::DockSpace`.
/// @return True when the layout was built this call.
bool ensureWorkbenchDefaultLayout(ImGuiID dockspaceId, ImVec2 size);

}  // namespace Vestige
