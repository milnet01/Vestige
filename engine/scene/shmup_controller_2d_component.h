// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file shmup_controller_2d_component.h
/// @brief ShmupController2DComponent — flies a ship in all directions inside an
/// area, as a shoot-'em-up player does (3D_E-1580).
#pragma once

#include "scene/component.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>

namespace Vestige
{

class Entity;
class Physics2DSystem;
struct CharacterControl2DInput;

/// @brief The settings of a ship; stepShmupController2D moves it.
class ShmupController2DComponent : public Component
{
public:
    ShmupController2DComponent() = default;
    ~ShmupController2DComponent() override = default;

    void update(float deltaTime) override;
    std::unique_ptr<Component> clone() const override;

    float moveSpeed = 10.0f;                         ///< m/s, in any direction.
    glm::vec2 areaMin = glm::vec2(-8.0f, -7.0f);     ///< Lower left of where its middle may go, world space.
    glm::vec2 areaMax = glm::vec2(8.0f, 7.0f);       ///< Upper right of it.

    /// @brief When true, the ship may go to the left and right sides of the
    /// picture, whatever its shape, and not to the area's. The area's still
    /// hold while there is no picture. The area's top and bottom always hold.
    bool useViewWidth = false;

    /// @brief How far from the sides of the picture its middle stays, with
    /// `useViewWidth`: half the width of what is drawn.
    float viewSideMargin = 0.5f;
};

/// @brief Sets the velocity of a ship's body from the input, so that the body
/// stops at the edge of the area. A ship outside the area flies back to it.
///
/// Does nothing without a RigidBody2DComponent that has a body. The body should
/// be kinematic, so that nothing pushes it out of the area.
///
/// @param viewSidesX The world x of the picture's left and right sides, for
///                   `useViewWidth`; nothing when there is no picture.
void stepShmupController2D(const ShmupController2DComponent& controller, Entity& entity,
                           Physics2DSystem& physics, const CharacterControl2DInput& input,
                           float deltaTime,
                           const std::optional<glm::vec2>& viewSidesX = std::nullopt);

} // namespace Vestige
