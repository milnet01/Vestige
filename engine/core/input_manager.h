// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file input_manager.h
/// @brief Keyboard, mouse, and gamepad input handling.
#pragma once

#include "core/event_bus.h"
#include "input/input_bindings.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

struct GLFWwindow;

namespace Vestige
{

/// @brief What is pressed and pushed on one gamepad, in GLFW's order: 1 for a
///        pressed button, sticks from -1 to 1 and triggers from -1 (released).
struct GamepadState
{
    std::array<unsigned char, 15> buttons{};
    std::array<float, 6> axes{0.0f, 0.0f, 0.0f, 0.0f, -1.0f, -1.0f};
};

/// @brief Manages all input state — keyboard, mouse, and gamepads.
class InputManager
{
public:
    /// @brief Creates the input manager and registers GLFW callbacks.
    /// @param window The GLFW window to capture input from.
    /// @param eventBus Event bus for publishing input events.
    InputManager(GLFWwindow* window, EventBus& eventBus);

    /// @brief Updates input state. Call once per frame. Releases every
    ///        tracked key when the window has lost focus since the last call.
    void update();

    /// @brief Shows the mouse cursor, or captures it to turn the view. Call
    ///        this, never GLFW: the next position reported is then a starting
    ///        point and not a movement.
    /// @param isEnabled True to show the cursor, false to capture it.
    void setCursorEnabled(bool isEnabled);

    /// @brief Reads every connected gamepad. Call once per frame, after the
    ///        window's events; the binding queries below answer from this.
    void pollGamepads();

    /// @brief Replaces the source pollGamepads() reads, as a test does that has
    ///        no gamepad.
    void setGamepadSource(std::function<std::vector<GamepadState>()> source);

    /// @brief Marks every key released (the window lost focus).
    void releaseAllKeys();

    /// @brief Checks if a key is currently held down, read straight from the
    ///        keyboard. Not for gameplay code: the input spec (§ 12) routes
    ///        gameplay through InputActionMap, and InputPollAudit fails a
    ///        new caller outside its exempt list.
    /// @param keyCode GLFW key code (e.g., GLFW_KEY_W).
    /// @return True if the key is pressed.
    bool isKeyDown(int keyCode) const;

    /// @brief Gets the current mouse position.
    /// @return Mouse position in screen coordinates.
    glm::vec2 getMousePosition() const;

    /// @brief Gets the mouse movement since the last frame.
    /// @return Mouse delta (x, y).
    glm::vec2 getMouseDelta() const;

    /// @brief Checks if a mouse button is currently held down.
    /// @param button GLFW mouse button (e.g., GLFW_MOUSE_BUTTON_LEFT).
    /// @return True if the button is pressed.
    bool isMouseButtonDown(int button) const;

    /// @brief Gets the scroll wheel offset since the last frame.
    /// @return Scroll delta (x, y).
    glm::vec2 getScrollDelta() const;

    // -- Action-map integration (Phase 10 remappable controls) --

    /// @brief Polls a single `InputBinding` against the current GLFW
    ///        state. Keyboard + mouse bindings are answered directly;
    ///        gamepad bindings check every gamepad the last pollGamepads()
    ///        found, so the user doesn't have to pick which controller they
    ///        plugged in. Axis bindings (Slice 9 I3)
    ///        report digital "down" when `signed_value >= AXIS_DIGITAL_THRESHOLD`.
    /// @returns true if the physical input is currently held.
    bool isBindingDown(const InputBinding& binding) const;

    /// @brief Polls a single `InputBinding` for its analog activation
    ///        value in [0, 1]. Slice 9 I3. Digital slots return 1.0 if
    ///        held else 0.0; axis slots return the signed deflection
    ///        clamped to [0, 1] (sign already folded in).
    float bindingAxisValue(const InputBinding& binding) const;

    /// @brief Convenience wrapper — true iff any slot of @a actionId
    ///        in @a map is currently down.
    bool isActionDown(const InputActionMap& map,
                      const std::string& actionId) const;

    /// @brief Slice 9 I3 — analog activation of @a actionId in [0, 1].
    ///        Useful for "MoveForward" and similar actions that take an
    ///        analog magnitude when bound to an axis half. Falls back to
    ///        digital 0/1 when the active slot is keyboard / mouse / button.
    float actionAxisValue(const InputActionMap& map,
                          const std::string& actionId) const;

private:
    static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void mouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void cursorPositionCallback(GLFWwindow* window, double xPos, double yPos);
    static void scrollCallback(GLFWwindow* window, double xOffset, double yOffset);

    GLFWwindow* m_window;
    EventBus& m_eventBus;

    glm::vec2 m_mousePosition;
    glm::vec2 m_lastMousePosition;
    glm::vec2 m_mouseDelta;
    glm::vec2 m_scrollDelta;
    bool m_isFirstMouse;    ///< The next position is only a starting point for the movement.

    // Phase 10.9 Slice 9 I1 — scancode-indexed key state, fed by
    // keyCallback. Replaces the prior `glfwGetKey(window, keycode)`
    // poll so keyboard bindings store the layout-independent physical
    // position.  Sparse map: only scancodes the user has actually
    // pressed appear; absent → released.
    std::unordered_map<int, bool> m_keyDownByScancode;

    /// Asks GLFW for every connected gamepad; logs one that comes or goes.
    std::vector<GamepadState> readConnectedGamepads();

    std::function<std::vector<GamepadState>()> m_gamepadSource;
    std::vector<GamepadState> m_gamepads;    ///< As of the last pollGamepads().
    uint32_t m_connectedGamepadSlots = 0;    ///< One bit per joystick slot, for the log.
    bool m_wasFocused = true;
};

} // namespace Vestige
