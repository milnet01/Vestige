// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_street.cpp
/// @brief Market street demo implementation.
#include "core/demo_street.h"

#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "core/demo_material.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "testing/demo_flythrough.h"

#include <glm/glm.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>

namespace Vestige
{

namespace
{

constexpr float GROUND_Y = 0.02f;      ///< Above the ground plane physics adds, as in the material demo.
constexpr float STREET_HALF_WIDTH = 4.5f;  ///< From the middle to the house fronts.

/// Between 0 and 1, spread evenly over the people and the same in every run.
/// @param salt Another one for each thing that varies.
float variation(int person, int salt)
{
    constexpr float GOLDEN = 0.61803399f;
    const float x = (static_cast<float>(person) + 0.37f * static_cast<float>(salt))
                  * GOLDEN * static_cast<float>(salt);
    return x - std::floor(x);
}

/// A box standing on @a foot, which is the middle of its underside.
Entity* addBox(Scene& scene, ResourceManager& resources, const std::string& name,
               const std::shared_ptr<Material>& material, const glm::vec3& foot,
               const glm::vec3& size)
{
    Entity* box = scene.createEntity(name);
    box->transform.position = foot + glm::vec3(0.0f, 0.5f * size.y, 0.0f);
    box->transform.scale = size;
    box->addComponent<MeshRenderer>(resources.getCubeMesh(), material)
        ->setBounds(AABB::unitCube());
    return box;
}

void addHouses(Scene& scene, ResourceManager& resources)
{
    constexpr float DEPTH = 5.0f;
    constexpr float WIDTH = 6.5f;
    const std::array<std::shared_ptr<Material>, 3> plaster = {
        makePlainMaterial(resources, "street_plaster_sand", glm::vec3(0.72f, 0.60f, 0.44f), 0.0f, 0.9f),
        makePlainMaterial(resources, "street_plaster_white", glm::vec3(0.80f, 0.76f, 0.68f), 0.0f, 0.9f),
        makePlainMaterial(resources, "street_plaster_clay", glm::vec3(0.62f, 0.42f, 0.30f), 0.0f, 0.9f)};
    for (int i = 0; i < 12; ++i)
    {
        const float side = i % 2 == 0 ? 1.0f : -1.0f;
        const float x = -16.0f + WIDTH * static_cast<float>(i / 2);
        const float height = 4.0f + 3.0f * variation(i, 3);
        addBox(scene, resources, "House " + std::to_string(i + 1),
               plaster[static_cast<std::size_t>(i * 2 + i / 3) % plaster.size()],
               glm::vec3(x, GROUND_Y, side * (STREET_HALF_WIDTH + 0.5f * DEPTH)),
               glm::vec3(WIDTH - 0.05f, height, DEPTH));
    }
}

/// A table under a sloping cloth on two poles, against the houses on one side.
void addStall(Scene& scene, ResourceManager& resources, const std::string& name, float x,
              float side, const std::shared_ptr<Material>& wood,
              const std::shared_ptr<Material>& cloth)
{
    const float z = side * (STREET_HALF_WIDTH - 0.9f);
    addBox(scene, resources, name, wood, glm::vec3(x, GROUND_Y, z), glm::vec3(2.2f, 0.9f, 0.9f));
    for (const float end : {-1.0f, 1.0f})
    {
        addBox(scene, resources, name + " pole", wood,
               glm::vec3(x + end, GROUND_Y, z - side * 0.45f), glm::vec3(0.07f, 2.1f, 0.07f));
    }
    Entity* awning = addBox(scene, resources, name + " awning", cloth,
                            glm::vec3(x, GROUND_Y + 2.2f, z), glm::vec3(2.5f, 0.05f, 1.7f));
    awning->transform.rotation = glm::vec3(side * -14.0f, 0.0f, 0.0f);
}

void addStalls(Scene& scene, ResourceManager& resources)
{
    const auto wood = makePlainMaterial(resources, "street_wood",
                                        glm::vec3(0.36f, 0.23f, 0.13f), 0.0f, 0.8f);
    const std::array<std::shared_ptr<Material>, 3> cloths = {
        makePlainMaterial(resources, "street_cloth_red", glm::vec3(0.60f, 0.12f, 0.10f), 0.0f, 0.95f),
        makePlainMaterial(resources, "street_cloth_blue", glm::vec3(0.12f, 0.22f, 0.50f), 0.0f, 0.95f),
        makePlainMaterial(resources, "street_cloth_ochre", glm::vec3(0.72f, 0.50f, 0.14f), 0.0f, 0.95f)};
    for (int i = 0; i < 6; ++i)
    {
        addStall(scene, resources, "Stall " + std::to_string(i + 1),
                 -8.0f + 6.0f * static_cast<float>(i / 2), i % 2 == 0 ? 1.0f : -1.0f, wood,
                 cloths[static_cast<std::size_t>(i) % cloths.size()]);
    }
}

void dress(Entity& figure, const std::shared_ptr<Material>& clothes)
{
    if (auto* renderer = figure.getComponent<MeshRenderer>())
    {
        renderer->setMaterial(clothes);
    }
    for (const auto& child : figure.getChildren())
    {
        dress(*child, clothes);
    }
}

void addPeople(Scene& scene, ResourceManager& resources, int count)
{
    const auto model = count > 0 ? resources.loadModel("models/bonedry_biped.glb") : nullptr;
    if (!model)
    {
        return;  // loadModel has said why
    }
    const std::array<std::shared_ptr<Material>, 5> clothes = {
        makePlainMaterial(resources, "person_teal", glm::vec3(0.10f, 0.42f, 0.44f), 0.0f, 0.7f),
        makePlainMaterial(resources, "person_red", glm::vec3(0.58f, 0.16f, 0.12f), 0.0f, 0.7f),
        makePlainMaterial(resources, "person_yellow", glm::vec3(0.78f, 0.60f, 0.18f), 0.0f, 0.7f),
        makePlainMaterial(resources, "person_violet", glm::vec3(0.36f, 0.24f, 0.52f), 0.0f, 0.7f),
        makePlainMaterial(resources, "person_green", glm::vec3(0.28f, 0.46f, 0.18f), 0.0f, 0.7f)};
    for (int i = 0; i < count; ++i)
    {
        Entity* figure = model->instantiate(scene, nullptr, "Person " + std::to_string(i + 1));
        dress(*figure, clothes[static_cast<std::size_t>(i) % clothes.size()]);
        const float x = -9.0f + 14.0f * variation(i, 1);
        const float z = -2.4f + 4.0f * variation(i, 2);
        figure->transform.position = glm::vec3(x, GROUND_Y, z);
        figure->transform.rotation = glm::vec3(0.0f, 90.0f, 0.0f);  // it faces +X; its left is -Z
        if (auto* animator = figure->getComponent<SkeletonAnimator>())
        {
            animator->play("idle");
            animator->setCurrentTime(2.0f * variation(i, 3));
            animator->applyPose();
        }
        // Up the street and back again.
        const float length = 6.0f + 6.0f * variation(i, 5);
        const float speed = 0.9f + 0.7f * variation(i, 4);
        figure->addComponent<MotionMatchingComponent>()->route = {{{0.0f, length}, speed},
                                                                  {{-0.8f, length}, speed},
                                                                  {{-0.8f, 0.0f}, speed},
                                                                  {{0.0f, 0.0f}, speed}};
    }
}

} // namespace

void buildStreetDemo(Scene& scene, ResourceManager& resources, int peopleCount)
{
    Entity* sun = scene.createEntity("Sun");
    auto& light = sun->addComponent<DirectionalLightComponent>()->light;
    light.direction = glm::normalize(glm::vec3(-0.45f, -0.75f, -0.35f));
    light.ambient = glm::vec3(0.22f, 0.23f, 0.26f);
    light.diffuse = glm::vec3(3.4f, 3.2f, 2.8f);
    light.specular = glm::vec3(0.6f);

    Entity* ground = scene.createEntity("Ground");
    ground->transform.position.y = GROUND_Y;
    auto* paving = ground->addComponent<MeshRenderer>(
        resources.getPlaneMesh(30.0f),
        makePlainMaterial(resources, "street_paving", glm::vec3(0.50f, 0.45f, 0.38f), 0.0f, 0.95f));
    paving->setCastsShadow(false);  // nothing is below it

    addHouses(scene, resources);
    addStalls(scene, resources);
    addPeople(scene, resources, peopleCount);
}

void addStreetFlythrough(DemoFlythrough& flythrough)
{
    flythrough.addKey(glm::vec3(-21.0f, 2.2f, 1.5f), glm::vec3(-6.0f, 1.0f, 0.0f));
    flythrough.addKey(glm::vec3(-16.5f, 2.6f, -1.5f), glm::vec3(-2.0f, 1.0f, 0.5f));
    flythrough.addKey(glm::vec3(-12.5f, 3.2f, 0.5f), glm::vec3(1.0f, 0.8f, 0.0f));
    flythrough.addKey(glm::vec3(-9.5f, 4.2f, 0.0f), glm::vec3(4.0f, 0.6f, 0.0f));
    flythrough.setStartHold(3.0f);
    flythrough.setEndHold(1.0f);
    flythrough.setSpeed(0.65f);
}

} // namespace Vestige
