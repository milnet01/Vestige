// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file strike.h
/// @brief What each body in a collision does to the other.
#pragma once

#include "physics/collision_event.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief One body striking another. Only the striker's own motion counts: a
///        crate that a character walks into does not strike it.
struct Strike
{
    std::uint32_t struckId = 0;
    std::uint32_t strikerId = 0;  ///< 0 when no entity did it.
    glm::vec3 point{0.0f};
    glm::vec3 impulse{0.0f};      ///< On the struck body (N*s).
    float strikerSpeed = 0.0f;    ///< Towards the struck body (m/s).
};

/// @brief The strike on body A, then the one on body B. Nothing moving counts
///        as an impulse of zero.
inline std::array<Strike, 2> strikesOf(const CollisionEvent& event)
{
    const float perSpeed = event.approachSpeed > 0.0f ? event.impulse / event.approachSpeed : 0.0f;
    // The normal points from A to B.
    return {Strike{event.entityA, event.entityB, event.point,
                   -perSpeed * event.ownSpeedB * event.normal, event.ownSpeedB},
            Strike{event.entityB, event.entityA, event.point,
                   perSpeed * event.ownSpeedA * event.normal, event.ownSpeedA}};
}

/// @brief Adds a strike to those of one frame. A striker that touches several
///        bodies of one character has one momentum to give, so only its hardest
///        touch is kept.
inline void addStrike(std::vector<Strike>& strikes, const Strike& strike)
{
    const auto same = std::find_if(strikes.begin(), strikes.end(), [&strike](const Strike& other)
    {
        return strike.strikerId != 0 && other.strikerId == strike.strikerId
            && other.struckId == strike.struckId;
    });
    if (same == strikes.end())
    {
        strikes.push_back(strike);
    }
    else if (glm::length(strike.impulse) > glm::length(same->impulse))
    {
        *same = strike;
    }
}

} // namespace Vestige
