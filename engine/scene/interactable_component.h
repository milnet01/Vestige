// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file interactable_component.h
/// @brief Component marking entities as interactable (grabbable, pushable, toggleable).
#pragma once

#include "scene/component.h"

#include <memory>
#include <string>

namespace Vestige
{

/// @brief Type of interaction supported.
enum class InteractionType : uint8_t
{
    GRAB,     ///< Can be picked up, carried, and thrown
    PUSH,     ///< Can be pushed but not picked up
    TOGGLE    ///< Activates/deactivates on use (doors, switches)
};

/// @brief Marks an entity as interactable by the GrabSystem.
class InteractableComponent : public Component
{
public:
    InteractableComponent() = default;
    ~InteractableComponent() override = default;

    void update(float deltaTime) override;
    std::unique_ptr<Component> clone() const override;

    /// @brief The farthest the player reaches (metres): the longest useful
    ///        grabDistance, and where a carried object that got stuck is let go.
    static constexpr float MAX_REACH = 5.0f;

    /// @brief The longest holdDistance: short of MAX_REACH, so an object held
    ///        that far is not let go as it swings.
    static constexpr float MAX_HOLD_DISTANCE = 4.0f;

    /// @brief Type of interaction. Only GRAB does anything so far.
    InteractionType type = InteractionType::GRAB;

    /// @brief Maximum mass the player can pick up (kg).
    float maxGrabMass = 50.0f;

    /// @brief Impulse of a throw (N s): it adds throwForce / mass to the
    ///        object's speed (m/s).
    float throwForce = 10.0f;

    /// @brief Maximum reach distance for interaction (meters).
    float grabDistance = 3.0f;

    /// @brief Distance from camera when object is held (meters).
    float holdDistance = 1.5f;

    /// @brief Spring frequency for the hold constraint (Hz). Higher = stiffer.
    float holdSpringFrequency = 8.0f;

    /// @brief Spring damping for the hold constraint. 1 = critical damping.
    float holdSpringDamping = 1.0f;

    /// @brief Whether this entity is currently highlighted (looked at).
    bool highlighted = false;

    /// @brief What the on-screen prompt says the action does ("Press [R] to
    ///        ..."): a string-table key, or plain words shown as written.
    ///        Empty shows no prompt.
    std::string promptText = "ui.prompt.verb.grab";
};

} // namespace Vestige
