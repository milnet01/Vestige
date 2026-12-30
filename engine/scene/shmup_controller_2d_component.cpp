// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file shmup_controller_2d_component.cpp
/// @brief ShmupController2DComponent + step helper.
#include "scene/shmup_controller_2d_component.h"

#include "physics/physics_world.h"
#include "scene/character_controller_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "systems/physics2d_system.h"

#include <algorithm>

namespace Vestige
{

void ShmupController2DComponent::update(float /*deltaTime*/)
{
    // Stepped by stepShmupController2D, which has the input.
}

std::unique_ptr<Component> ShmupController2DComponent::clone() const
{
    auto c = std::make_unique<ShmupController2DComponent>();
    c->moveSpeed = moveSpeed;
    c->areaMin = areaMin;
    c->areaMax = areaMax;
    c->useViewWidth = useViewWidth;
    c->viewSideMargin = viewSideMargin;
    c->setEnabled(m_isEnabled);
    return c;
}

void stepShmupController2D(const ShmupController2DComponent& controller, Entity& entity,
                           Physics2DSystem& physics, const CharacterControl2DInput& input,
                           float deltaTime, const std::optional<glm::vec2>& viewSidesX)
{
    const auto* rb = entity.getComponent<RigidBody2DComponent>();
    const PhysicsWorld* world = physics.getPhysicsWorld();
    if (!world || !rb || rb->bodyId.IsInvalid() || deltaTime <= 0.0f)
    {
        return;
    }

    glm::vec2 direction(input.inputX, input.inputY);
    const float length = glm::length(direction);
    if (length > 1.0f)
    {
        direction /= length;  // no faster on a diagonal
    }

    glm::vec2 areaMin = controller.areaMin;
    glm::vec2 areaMax = controller.areaMax;
    if (controller.useViewWidth && viewSidesX)
    {
        // In a picture narrower than the ship it stays in the middle.
        const float middle = 0.5f * (viewSidesX->x + viewSidesX->y);
        areaMin.x = std::min(viewSidesX->x + controller.viewSideMargin, middle);
        areaMax.x = std::max(viewSidesX->y - controller.viewSideMargin, middle);
    }

    // The body keeps this velocity for whole physics steps, so a frame shorter
    // than a step must not aim for the edge as if it had only that long.
    const float stepTime = std::max(deltaTime, world->getFixedTimestep());
    const glm::vec2 position(world->getBodyPosition(rb->bodyId));
    glm::vec2 velocity = direction * controller.moveSpeed;
    velocity = glm::min(velocity, (areaMax - position) / stepTime);
    velocity = glm::max(velocity, (areaMin - position) / stepTime);
    physics.setLinearVelocity(entity, glm::clamp(velocity, glm::vec2(-controller.moveSpeed),
                                                 glm::vec2(controller.moveSpeed)));
}

} // namespace Vestige
