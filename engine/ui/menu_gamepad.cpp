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
    bool repeats;
};

constexpr MenuButton MENU_BUTTONS[] = {
    {GLFW_GAMEPAD_BUTTON_DPAD_UP,    GLFW_KEY_UP,     true},
    {GLFW_GAMEPAD_BUTTON_DPAD_DOWN,  GLFW_KEY_DOWN,   true},
    {GLFW_GAMEPAD_BUTTON_DPAD_LEFT,  GLFW_KEY_LEFT,   true},
    {GLFW_GAMEPAD_BUTTON_DPAD_RIGHT, GLFW_KEY_RIGHT,  true},
    {GLFW_GAMEPAD_BUTTON_A,          GLFW_KEY_ENTER,  false},
    {GLFW_GAMEPAD_BUTTON_B,          GLFW_KEY_ESCAPE, false},
    {GLFW_GAMEPAD_BUTTON_START,      GLFW_KEY_ESCAPE, false},
};

const MenuButton* findMenuButton(int gamepadButton)
{
    const auto found = std::find_if(std::begin(MENU_BUTTONS), std::end(MENU_BUTTONS),
        [gamepadButton](const MenuButton& menuButton) { return menuButton.button == gamepadButton; });
    return found != std::end(MENU_BUTTONS) ? &*found : nullptr;
}

} // namespace

MenuGamepad::MenuGamepad()
{
    for (const MenuButton& menuButton : MENU_BUTTONS)
    {
        InputAction action;
        action.id = std::to_string(menuButton.button);
        action.gamepad = InputBinding::gamepad(menuButton.button);
        m_buttons.addAction(action);
    }
}

std::vector<MenuGamepad::Press> MenuGamepad::poll(
    const std::function<bool(const InputBinding&)>& isBindingDown, float deltaTime, bool isMenuOpen)
{
    std::vector<std::string> ids;
    for (const InputAction& action : m_buttons.actions())
    {
        ids.push_back(action.id);
    }
    if (!isMenuOpen || (m_held && !isBindingDown(InputBinding::gamepad(m_held->button))))
    {
        m_held.reset();
    }
    if (m_held)
    {
        m_secondsToRepeat -= deltaTime;
    }

    std::vector<Press> presses;
    for (const ButtonPressWatcher::Press& press : m_presses.poll(m_buttons, ids, isBindingDown))
    {
        const MenuButton* menuButton = findMenuButton(press.code);
        presses.push_back({menuButton->button, menuButton->key, false});
        if (menuButton->repeats && isMenuOpen)
        {
            m_held = Press{menuButton->button, menuButton->key, true};
            m_secondsToRepeat = REPEAT_DELAY;
        }
    }
    if (m_held && m_secondsToRepeat <= 0.0f)
    {
        presses.push_back(*m_held);
        m_secondsToRepeat = REPEAT_INTERVAL;
    }
    return presses;
}

bool MenuGamepad::isMenuButton(int gamepadButton)
{
    return findMenuButton(gamepadButton) != nullptr;
}

} // namespace Vestige
