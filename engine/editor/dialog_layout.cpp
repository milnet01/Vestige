// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dialog_layout.cpp
/// @brief beginPanel(), the part of dialog_layout.h that needs ImGui's internals.
#include "editor/dialog_layout.h"

#include <imgui_internal.h>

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

} // namespace Vestige
