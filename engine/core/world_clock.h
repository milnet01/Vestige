// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file world_clock.h
/// @brief Stops the world while a game screen suspends it (3D_E-1476).
#pragma once

#include "physics/physics_world.h"
#include "ui/game_screen.h"

namespace Vestige
{

/// @brief Turns the frame's real time into the world's. Menus and the UI keep
///        using the real time; physics, animation and systems take this one.
class WorldClock
{
public:
    /// @brief Call once per frame, before anything in the world is updated.
    /// @param shown The screen on top. None means game screens are not in use
    ///        (the editor), so the world runs.
    /// @return The world's time step: zero while @a shown suspends it.
    float tick(float realDelta, GameScreen shown, PhysicsWorld& physics)
    {
        m_suspended = shown != GameScreen::None && isWorldSimulationSuspended(shown);
        physics.setSuspended(m_suspended);
        if (m_suspended)
        {
            m_suspendedSeconds += static_cast<double>(realDelta);
        }
        return m_suspended ? 0.0f : realDelta;
    }

    bool isSuspended() const { return m_suspended; }

    /// @brief Time spent suspended so far, to take off a shader's clock.
    double getSuspendedSeconds() const { return m_suspendedSeconds; }

private:
    bool m_suspended = false;
    double m_suspendedSeconds = 0.0;
};

} // namespace Vestige
