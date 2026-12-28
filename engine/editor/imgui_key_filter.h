// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file imgui_key_filter.h
/// @brief Which of the engine's keys an ImGui text field or popup takes.
#pragma once

#include <imgui.h>
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE  // key codes only: no GL header ahead of glad
#endif
#include <GLFW/glfw3.h>

namespace Vestige
{

/// @brief True while a text field is typed in or any popup is open.
inline bool imguiHasTextFieldOrPopup()
{
    return ImGui::GetCurrentContext()
        && (ImGui::GetIO().WantTextInput
            || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel));
}

/// @brief True when @a key moves the view or switches Edit and Play, and a
///        text field or popup has it instead (3D_E-1477).
inline bool imguiTakesViewKey(int key)
{
    const bool viewKey = key == GLFW_KEY_ESCAPE || key == GLFW_KEY_F || key == GLFW_KEY_KP_1
        || key == GLFW_KEY_KP_3 || key == GLFW_KEY_KP_7;
    return viewKey && imguiHasTextFieldOrPopup();
}

} // namespace Vestige
