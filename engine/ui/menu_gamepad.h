// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file menu_gamepad.h
/// @brief 3D_E-1628: the game's menus with a gamepad. Each menu button of the
///        pad stands for the key that does the same, so both work alike.
#pragma once

#include "input/input_bindings.h"

#include <functional>
#include <vector>

namespace Vestige
{

/// @brief Reports the menu buttons pressed on the gamepad as keyboard keys:
///        the D-pad as the arrows, A as Enter, B as Escape.
class MenuGamepad
{
public:
    MenuGamepad();

    /// @brief Call once per frame, also with no menu open: a button held when
    ///        a menu opens is then not a press in it.
    /// @param isBindingDown Typically `InputManager::isBindingDown`.
    /// @returns The GLFW keys to handle, one per button pressed since the
    ///          last call.
    std::vector<int> poll(const std::function<bool(const InputBinding&)>& isBindingDown);

    /// @brief True for a gamepad button that drives the menus.
    static bool isMenuButton(int gamepadButton);

private:
    InputActionMap m_buttons;
    ButtonPressWatcher m_presses;
};

} // namespace Vestige
