// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file freezable_component.h
/// @brief Component marking an entity the player can freeze or slow in time.
#pragma once

#include "scene/component.h"

#include <memory>

namespace Vestige
{

/// @brief Lets the player's freeze action put this entity's dynamic RigidBody
///        into stasis. Read by InteractionSystem; StasisSystem does the work.
class FreezableComponent : public Component
{
public:
    FreezableComponent() = default;
    ~FreezableComponent() override = default;

    std::unique_ptr<Component> clone() const override;

    /// @brief How long one freeze lasts (seconds). 0 = until the player
    ///        releases it.
    float duration = 5.0f;

    /// @brief How fast time runs for the object meanwhile: 0 stops it,
    ///        0.1 is ten times slower, 1 is normal speed.
    float timeScale = 0.0f;
};

} // namespace Vestige
