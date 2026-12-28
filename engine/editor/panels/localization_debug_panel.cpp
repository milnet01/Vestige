// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file localization_debug_panel.cpp
/// @brief Phase 10 Localization L6 — dev-only "missing keys" overlay.
#include "editor/panels/localization_debug_panel.h"

#include "editor/dialog_layout.h"
#include "localization/localization_service.h"

#include <imgui.h>

#include <string>
#include <vector>

namespace Vestige
{

void LocalizationDebugPanel::draw(const LocalizationService* service)
{
    if (!m_open)
    {
        m_cacheValid = false;  // rebuilt on the next open
        return;
    }

    if (!beginPanel("Localization Keys", &m_open))
    {
        ImGui::End();
        return;
    }

    if (!service)
    {
        ImGui::TextDisabled("No LocalizationService registered.");
        ImGui::End();
        return;
    }

    ImGui::Text("Active language: %s", service->languageCode().c_str());
    ImGui::Separator();

    if (!m_cacheValid || m_cachedService != service
        || m_cachedLanguage != service->languageCode())
    {
        m_missingKeys = service->missingKeys();
        m_cachedService = service;
        m_cachedLanguage = service->languageCode();
        m_cacheValid = true;
    }
    const std::vector<std::string>& missing = m_missingKeys;
    if (missing.empty())
    {
        ImGui::TextDisabled("All reference keys are translated.");
    }
    else
    {
        ImGui::Text("%zu key(s) missing — rendering English fallback:",
                    missing.size());
        ImGui::BeginChild("##missing_keys");
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(missing.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                ImGui::TextUnformatted(missing[static_cast<size_t>(i)].c_str());
            }
        }
        ImGui::EndChild();
    }

    ImGui::End();
}

} // namespace Vestige
