// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_walker.cpp
/// @brief Walking character station implementation.
#include "core/demo_walker.h"

#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "environment/foliage_manager.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <glm/glm.hpp>

namespace Vestige
{

void addWalkerDemo(Scene& scene, ResourceManager& resources, FoliageManager& foliage)
{
    const auto model = resources.loadModel("models/bonedry_biped.glb");
    if (!model)
    {
        return;  // loadModel has said why
    }
    // It starts at the near left corner and faces +X, so its left is -Z.
    constexpr float GROUND_Y = 0.02f;  // the demo's ground plane
    const glm::vec3 corner(8.5f, GROUND_Y, -1.8f);
    constexpr float LENGTH = 5.6f;
    constexpr float WIDTH = 4.2f;
    constexpr float WALK = 1.2f;
    constexpr float RUN = 2.8f;

    for (float x = 0.0f; x <= LENGTH; x += 1.4f)
    {
        for (float z = 0.0f; z <= WIDTH; z += 1.4f)
        {
            foliage.eraseAllFoliage(corner + glm::vec3(x, 0.0f, -z), 1.4f);
        }
    }

    Entity* figure = model->instantiate(scene, nullptr, "Figure (walks a loop)");
    figure->transform.position = corner;
    figure->transform.rotation = glm::vec3(0.0f, 90.0f, 0.0f);
    if (auto* animator = figure->getComponent<SkeletonAnimator>())
    {
        animator->play("idle");
        animator->applyPose();
    }
    auto* walker = figure->addComponent<MotionMatchingComponent>();
    walker->route = {{{0.0f, LENGTH}, WALK},
                     {{WIDTH, LENGTH}, WALK},
                     {{WIDTH, 0.0f}, RUN},
                     {{0.0f, 0.0f}, WALK}};
}

} // namespace Vestige
