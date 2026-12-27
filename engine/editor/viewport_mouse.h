// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file viewport_mouse.h
/// @brief Decides who the left mouse button belongs to in the editor viewport.
#pragma once

namespace Vestige
{

/// @brief Gives each press of the left button one owner, until it is let go.
///
/// A press counts only when it starts on the viewport's picture. It then
/// belongs to the active tool or brush, or to selecting when none is active,
/// never to both.
class ViewportMouse
{
public:
    enum class Owner
    {
        NONE,       ///< Button up, or the press belongs to a panel, the gizmo or the camera.
        SELECTION,
        TOOL
    };

    /// @brief The button and its surroundings this frame.
    struct Input
    {
        bool isPressed = false;      ///< The button went down this frame.
        bool isDown = false;
        bool isInViewport = false;
        bool isAltHeld = false;      ///< Alt + drag orbits the camera.
        bool isOverGizmo = false;    ///< The gizmo is under the cursor, or in use.
        bool isGizmoDragged = false;
        bool isToolWaiting = false;  ///< A tool or brush acts on viewport clicks.
    };

    void update(const Input& input)
    {
        m_isNewPress = false;
        // The gizmo reports a frame late, so it can still claim a press here.
        if (!input.isDown || input.isAltHeld || input.isGizmoDragged)
        {
            m_owner = Owner::NONE;
        }
        else if (input.isPressed)
        {
            const bool isOurs = input.isInViewport && !input.isOverGizmo;
            m_owner = !isOurs ? Owner::NONE
                    : input.isToolWaiting ? Owner::TOOL : Owner::SELECTION;
            m_isNewPress = isOurs;
        }
    }

    /// @brief True in the frame a press of this owner starts.
    bool isPressedFor(Owner owner) const { return m_isNewPress && m_owner == owner; }

    /// @brief True from the press until the button is let go.
    bool isHeldFor(Owner owner) const { return m_owner == owner; }

private:
    Owner m_owner = Owner::NONE;
    bool m_isNewPress = false;
};

} // namespace Vestige
