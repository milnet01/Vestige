// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file menu_gamepad.h
/// @brief 3D_E-1628: the game's menus with a gamepad. Each menu button of the
///        pad stands for the key that does the same, so both work alike.
#pragma once

#include "input/input_bindings.h"

#include <functional>
#include <optional>
#include <vector>

namespace Vestige
{

/// @brief Reports the menu buttons pressed on the gamepad as keyboard keys:
///        the D-pad as the arrows, A as Enter, B as Escape. A held D-pad
///        repeats like a held key. Start is reported too; it opens and closes
///        the pause menu.
class MenuGamepad
{
public:
    /// @brief A button press, or its repeat while the button is held.
    struct Press
    {
        int button;     ///< GLFW_GAMEPAD_BUTTON_*.
        int key;        ///< The GLFW key it stands for; Escape for Start.
        bool isRepeat;
    };

    /// Seconds a D-pad direction is held before it repeats, and between two
    /// repeats after that.
    static constexpr float REPEAT_DELAY = 0.4f;
    static constexpr float REPEAT_INTERVAL = 0.12f;

    MenuGamepad();

    /// @brief Call once per frame, also with no menu open: a button held when
    ///        a menu opens is then not a press in it, and does not repeat.
    /// @param isBindingDown Typically `InputManager::isBindingDown`.
    /// @returns The presses since the last call, then at most one repeat.
    std::vector<Press> poll(const std::function<bool(const InputBinding&)>& isBindingDown,
                            float deltaTime, bool isMenuOpen);

    /// @brief True for a gamepad button that drives the menus.
    static bool isMenuButton(int gamepadButton);

private:
    InputActionMap m_buttons;
    ButtonPressWatcher m_presses;
    std::optional<Press> m_held;    ///< The D-pad direction that repeats: the last one pressed.
    float m_secondsToRepeat = 0.0f;
};

} // namespace Vestige
