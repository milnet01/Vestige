// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_2d_runtime.cpp
/// @brief Per-frame 2D runtime — camera view-projection and the step.
#include "systems/scene_2d_runtime.h"

#include "scene/camera_2d_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "systems/physics2d_system.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

namespace Vestige
{

namespace
{
/// Vertical speed (m/s) under which a body counts as standing on something.
constexpr float kGroundedMaxVerticalSpeed = 0.05f;
} // namespace

bool computeCamera2DViewProj(const Scene& scene, float aspectRatio,
                             glm::mat4& outViewProj)
{
    const Camera2DComponent* camera = nullptr;
    scene.forEachEntity([&camera](const Entity& e)
    {
        if (camera || !e.isActive())
        {
            return;
        }
        const auto* c = e.getComponent<Camera2DComponent>();
        if (c && c->isEnabled())
        {
            camera = c;
        }
    });
    if (!camera)
    {
        return false;
    }

    const float halfH = camera->orthoHalfHeight;
    const float halfW = halfH * aspectRatio;
    const glm::mat4 proj = glm::ortho(-halfW, halfW, -halfH, halfH, -1.0f, 1.0f);
    const glm::mat4 view = glm::translate(
        glm::mat4(1.0f), glm::vec3(-camera->position.x, -camera->position.y, 0.0f));
    outViewProj = proj * view;
    return true;
}

void stepScene2D(Scene& scene, Physics2DSystem* physics,
                 const CharacterControl2DInput& input, float deltaTime)
{
    bool hasTarget = false;
    glm::vec2 target(0.0f);

    scene.forEachEntity([&](Entity& e)
    {
        auto* cc = e.getComponent<CharacterController2DComponent>();
        if (!cc || !cc->isEnabled() || !e.isActive())
        {
            return;
        }
        if (physics)
        {
            cc->onGround = std::abs(physics->getLinearVelocity(e).y)
                           < kGroundedMaxVerticalSpeed;
            stepCharacterController2D(*cc, e, *physics, input, deltaTime);
        }
        if (!hasTarget)
        {
            hasTarget = true;
            target = glm::vec2(e.getWorldPosition());
        }
    });

    scene.forEachEntity([&](Entity& e)
    {
        auto* cam = e.getComponent<Camera2DComponent>();
        if (!cam || !cam->isEnabled() || !e.isActive())
        {
            return;
        }
        // With no player to follow the camera stays on its own entity.
        const glm::vec2 goal = hasTarget
            ? target
            : glm::vec2(e.getWorldPosition()) - cam->followOffset;
        updateCamera2DFollow(*cam, goal, deltaTime);
    });
}

} // namespace Vestige
