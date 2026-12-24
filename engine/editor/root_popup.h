// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file root_popup.h
/// @brief One root popup at a time: ImGui replaces the open one otherwise.
#pragma once

#include <imgui.h>

#include <initializer_list>

namespace Vestige
{

/// @brief Opens the root popup @a title while @a pending, once no popup is open,
///        and clears @a pending. Call outside any window.
/// @param replaces Popups of the same owner that this one may take over from.
inline void openRootPopupWhenFree(const char* title, bool& pending,
                                  std::initializer_list<const char*> replaces = {})
{
    if (!pending)
    {
        return;
    }
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
    {
        bool own = false;
        for (const char* other : replaces)
        {
            own = own || ImGui::IsPopupOpen(other);
        }
        if (!own)
        {
            return;
        }
    }
    ImGui::OpenPopup(title);
    pending = false;
}

} // namespace Vestige
