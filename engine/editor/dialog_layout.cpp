// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dialog_layout.cpp
/// @brief The parts of dialog_layout.h that need ImGui's internals.
#include "editor/dialog_layout.h"

#include <imgui_internal.h>

#include <algorithm>

namespace Vestige
{

bool beginPanel(const char* title, bool* isOpen, ImVec2 firstSize)
{
    if (!isTextEnlarged())
    {
        return ImGui::Begin(title, isOpen);
    }
    const bool isSizeGiven =
        (ImGui::GetCurrentContext()->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize) != 0;
    if (!isSizeGiven)
    {
        ImGui::SetNextWindowSize(dialogSize(firstSize.x, firstSize.y), ImGuiCond_FirstUseEver);
    }

    const bool isVisible = ImGui::Begin(title, isOpen, ImGuiWindowFlags_HorizontalScrollbar);
    // ImGui sets both anew at each Begin(), so there is nothing to put back.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // The edge that is seen, which a panel that scrolls sideways goes past.
    window->DC.TextWrapPos = window->InnerRect.Max.x - window->Pos.x - window->WindowPadding.x;
    const float roomBesideLabel = window->Size.x - scaledPx(170.0f);
    window->DC.ItemWidth =
        std::max(scaledPx(90.0f), std::min(window->DC.ItemWidth, roomBesideLabel));
    return isVisible;
}

bool wasPopupShown()
{
    const auto& windows = ImGui::GetCurrentContext()->Windows;
    return std::any_of(windows.begin(), windows.end(), [](const ImGuiWindow* window)
    {
        return window->WasActive && (window->Flags & ImGuiWindowFlags_Popup) != 0
            && (window->Flags & ImGuiWindowFlags_Modal) == 0;
    });
}

} // namespace Vestige
