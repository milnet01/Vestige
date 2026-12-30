// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_2d_runtime.cpp
/// @brief Per-frame 2D runtime — camera view-projection and the step.
#include "systems/scene_2d_runtime.h"

#include "scene/camera_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/shmup_controller_2d_component.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "systems/physics2d_system.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

namespace Vestige
{

bool computeCamera2DViewProj(const Scene& scene, float aspectRatio,
                             glm::mat4& outViewProj)
{
    const std::optional<Camera2DView> found = findCamera2DView(scene, aspectRatio);
    if (found)
    {
        outViewProj = found->projection * found->view;
    }
    return found.has_value();
}

bool isIn2DPart(const Entity& entity)
{
    if (entity.hasComponent<SpriteComponent>() || entity.hasComponent<TilemapComponent>()
        || entity.hasComponent<Camera2DComponent>() || entity.hasComponent<RigidBody2DComponent>()
        || entity.hasComponent<Collider2DComponent>())
    {
        return true;
    }
    const auto& children = entity.getChildren();
    return std::any_of(children.begin(), children.end(),
                       [](const auto& child) { return isIn2DPart(*child); });
}

glm::vec2 camera2DCentre(const Camera2DComponent& camera)
{
    if (camera.hasInitialized)
    {
        return camera.position;
    }
    if (const auto held = camera.heldAt.lock())
    {
        return *held;
    }
    return clampToWorldBounds(camera, glm::vec2(camera.getOwner()->getWorldPosition()));
}

std::optional<Camera2DView> findCamera2DView(const Scene& scene, float aspectRatio)
{
    const Camera2DComponent* camera = nullptr;
    scene.forEachEntity([&camera](const Entity& e)
    {
        const auto* c = e.getComponent<Camera2DComponent>();
        if (!camera && c && c->isEnabled() && e.isActiveInScene())
        {
            camera = c;
        }
    });
    if (!camera)
    {
        return std::nullopt;
    }

    const float halfH = camera->orthoHalfHeight;
    const float halfW = halfH * aspectRatio;
    const glm::mat4 proj = glm::ortho(-halfW, halfW, -halfH, halfH, -1.0f, 1.0f);
    // Again after the step: in Edit mode there was none, and a resize may have come since.
    const glm::vec2 centre = keepViewInBounds(*camera, camera2DCentre(*camera), aspectRatio);
    const glm::mat4 view = glm::translate(glm::mat4(1.0f), glm::vec3(-centre, 0.0f));
    return Camera2DView{view, proj};
}

void stepScene2D(Scene& scene, Physics2DSystem* physics,
                 const CharacterControl2DInput& input, float deltaTime,
                 float aspectRatio)
{
    bool hasTarget = false;
    glm::vec2 target(0.0f);

    scene.forEachEntity([&](Entity& e)
    {
        auto* map = e.getComponent<TilemapComponent>();
        const auto* ship = e.getComponent<ShmupController2DComponent>();
        auto* cc = e.getComponent<CharacterController2DComponent>();
        // Asked in this order: isActiveInScene() climbs to the top of the scene,
        // and most objects of a 3D scene have none of the three.
        if ((!map && !ship && !cc) || !e.isActiveInScene())
        {
            return;
        }
        if (map && map->isEnabled())
        {
            map->scrollOffset += map->scrollSpeed * deltaTime;
        }
        if (physics && ship && ship->isEnabled())
        {
            stepShmupController2D(*ship, e, *physics, input, deltaTime);
        }
        if (!cc || !cc->isEnabled())
        {
            return;
        }
        if (physics)
        {
            const Physics2DSystem::SurfaceContacts contacts = physics->findSurfaceContacts(e);
            cc->onGround = contacts.ground;
            cc->wallDirection = contacts.wallDirection;
            cc->onWall = contacts.wallDirection != 0;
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
        if (!cam || !cam->isEnabled() || !e.isActiveInScene())
        {
            return;
        }
        // With no player to follow the camera stays on its own entity.
        const glm::vec2 goal = hasTarget
            ? target
            : glm::vec2(e.getWorldPosition()) - cam->followOffset;
        updateCamera2DFollow(*cam, goal, deltaTime);
        cam->position = keepViewInBounds(*cam, cam->position, aspectRatio);
    });
}

} // namespace Vestige
