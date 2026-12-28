// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_characters.cpp
/// @brief Falling and dismemberable characters station implementation.
#include "core/demo_characters.h"

#include "animation/skeleton_animator.h"
#include "core/demo_material.h"
#include "environment/foliage_manager.h"
#include "physics/dismemberable_component.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "renderer/material.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"

#include <memory>
#include <string>

namespace Vestige
{

namespace
{

constexpr float STATION_X = -10.5f;
constexpr float GROUND_Y = 0.02f;  ///< The demo's ground plane.
constexpr float FALLING_Z = -2.5f;
constexpr float SEVERED_Z = 1.5f;

/// Nothing holds a ball up: it falls when Play starts.
void addBall(Scene& scene, const std::string& name, const std::shared_ptr<Mesh>& sphere,
             const std::shared_ptr<Material>& material, const glm::vec3& position,
             float diameter, float mass)
{
    Entity* ball = scene.createEntity(name);
    ball->transform.position = position;
    ball->transform.scale = glm::vec3(diameter);
    ball->addComponent<MeshRenderer>(sphere, material);
    auto* body = ball->addComponent<RigidBody>();
    body->motionType = BodyMotionType::DYNAMIC;
    body->shapeType = CollisionShapeType::SPHERE;
    body->shapeSize = glm::vec3(diameter * 0.5f);
    body->mass = mass;
    body->restitution = 0.3f;
    body->surfaceMaterial = SurfaceMaterial::Metal;
}

/// A figure at the station that faces the middle of the scene.
Entity* addFigure(Scene& scene, const Model& model, const std::string& name, float z)
{
    Entity* figure = model.instantiate(scene, nullptr, name);
    figure->transform.position = glm::vec3(STATION_X, GROUND_Y, z);
    figure->transform.rotation = glm::vec3(0.0f, 90.0f, 0.0f);
    if (auto* animator = figure->getComponent<SkeletonAnimator>())
    {
        animator->play("idle");
        animator->applyPose();
    }
    figure->addComponent<RagdollComponent>();
    return figure;
}

} // namespace

void addCharactersDemo(Scene& scene, ResourceManager& resources, FoliageManager& foliage)
{
    const auto model = resources.loadModel("models/bonedry_biped.glb");
    if (!model)
    {
        return;  // loadModel has said why
    }
    foliage.eraseAllFoliage(glm::vec3(STATION_X, 0.0f, FALLING_Z), 2.2f);
    foliage.eraseAllFoliage(glm::vec3(STATION_X, 0.0f, SEVERED_Z), 2.2f);
    const auto iron = makePlainMaterial(resources, "characters_iron",
                                        glm::vec3(0.35f, 0.35f, 0.37f), 1.0f, 0.4f);
    const auto flesh = makePlainMaterial(resources, "characters_flesh",
                                         glm::vec3(0.45f, 0.06f, 0.05f), 0.0f, 0.5f);
    const auto sphere = resources.getSphereMesh();

    // On the front of its head, so that it goes over backwards.
    addFigure(scene, *model, "Figure (gets knocked over)", FALLING_Z);
    addBall(scene, "Falling Ball", sphere, iron,
            glm::vec3(STATION_X + 0.08f, 4.0f, FALLING_Z), 0.4f, 25.0f);

    Entity* second = addFigure(scene, *model, "Figure (loses an arm)", SEVERED_Z);
    second->getComponent<RagdollComponent>()->knockdownImpulse =
        RagdollComponent::MAX_KNOCKDOWN_IMPULSE;
    auto* dismemberable = second->addComponent<DismemberableComponent>();
    dismemberable->toughness = 0.25f;
    dismemberable->insideMaterial = flesh;
    // On its left upper arm, which is towards -Z.
    addBall(scene, "Falling Weight", sphere, iron,
            glm::vec3(STATION_X, 4.0f, SEVERED_Z - 0.28f), 0.3f, 15.0f);
}

} // namespace Vestige
