// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file menu_gamepad.cpp
/// @brief Implementation of the menus' gamepad buttons.
#include "ui/menu_gamepad.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <iterator>
#include <string>

namespace Vestige
{

namespace
{

struct MenuButton
{
    int button;
    int key;
};

constexpr MenuButton MENU_BUTTONS[] = {
    {GLFW_GAMEPAD_BUTTON_DPAD_UP,    GLFW_KEY_UP},
    {GLFW_GAMEPAD_BUTTON_DPAD_DOWN,  GLFW_KEY_DOWN},
    {GLFW_GAMEPAD_BUTTON_DPAD_LEFT,  GLFW_KEY_LEFT},
    {GLFW_GAMEPAD_BUTTON_DPAD_RIGHT, GLFW_KEY_RIGHT},
    {GLFW_GAMEPAD_BUTTON_A,          GLFW_KEY_ENTER},
    {GLFW_GAMEPAD_BUTTON_B,          GLFW_KEY_ESCAPE},
};

} // namespace

MenuGamepad::MenuGamepad()
{
    for (const MenuButton& menuButton : MENU_BUTTONS)
    {
        InputAction action;
        action.id = std::to_string(menuButton.key);
        action.gamepad = InputBinding::gamepad(menuButton.button);
        m_buttons.addAction(action);
    }
}

std::vector<int> MenuGamepad::poll(const std::function<bool(const InputBinding&)>& isBindingDown)
{
    std::vector<std::string> ids;
    for (const InputAction& action : m_buttons.actions())
    {
        ids.push_back(action.id);
    }
    std::vector<int> keys;
    for (const ButtonPressWatcher::Press& press : m_presses.poll(m_buttons, ids, isBindingDown))
    {
        keys.push_back(std::stoi(press.actionId));
    }
    return keys;
}

bool MenuGamepad::isMenuButton(int gamepadButton)
{
    return std::any_of(std::begin(MENU_BUTTONS), std::end(MENU_BUTTONS),
        [gamepadButton](const MenuButton& menuButton) { return menuButton.button == gamepadButton; });
}

} // namespace Vestige
