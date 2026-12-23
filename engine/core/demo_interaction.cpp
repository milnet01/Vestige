// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_interaction.cpp
/// @brief addInteractionDemo implementation.
#include "core/demo_interaction.h"

#include "physics/joint_component.h"
#include "physics/rigid_body.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/freezable_component.h"
#include "scene/interactable_component.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"

#include <glm/glm.hpp>

#include <cmath>
#include <memory>
#include <string>

namespace Vestige
{

namespace
{

std::shared_ptr<Material> makePlainMaterial(ResourceManager& resources, const std::string& name,
                                            const glm::vec3& albedo, float metallic,
                                            float roughness)
{
    auto material = resources.createMaterial(name);
    material->setType(MaterialType::PBR);
    material->setAlbedo(albedo);
    material->setMetallic(metallic);
    material->setRoughness(roughness);
    return material;
}

Entity& addMeshEntity(Scene& scene, const std::string& name, const std::shared_ptr<Mesh>& mesh,
                      const std::shared_ptr<Material>& material, const glm::vec3& position,
                      const glm::vec3& scale)
{
    Entity* entity = scene.createEntity(name);
    entity->transform.position = position;
    entity->transform.scale = scale;
    entity->addComponent<MeshRenderer>(mesh, material)->setBounds(mesh->getLocalBounds());
    return *entity;
}

/// Gives the entity a dynamic body that fits its scaled unit mesh.
void addBody(Entity& entity, CollisionShapeType shape, float mass, SurfaceMaterial surface)
{
    auto* body = entity.addComponent<RigidBody>();
    body->motionType = BodyMotionType::DYNAMIC;
    body->shapeType = shape;
    body->shapeSize = entity.transform.scale * 0.5f;
    body->mass = mass;
    body->surfaceMaterial = surface;
}

/// A weight on a rod under a beam. It starts raised to one side, so it swings
/// as soon as the scene plays.
void addPendulum(Scene& scene, ResourceManager& resources,
                 const std::shared_ptr<Material>& metal)
{
    const auto cube = resources.getCubeMesh();
    const glm::vec3 pivot(-9.0f, 2.6f, -11.0f);
    addMeshEntity(scene, "Pendulum Beam", cube, metal, pivot + glm::vec3(0.0f, 0.05f, 0.0f),
                  glm::vec3(2.4f, 0.1f, 0.1f));
    for (const float side : {-1.15f, 1.15f})
    {
        addMeshEntity(scene, "Pendulum Post", cube, metal,
                      glm::vec3(pivot.x + side, pivot.y * 0.5f, pivot.z),
                      glm::vec3(0.1f, pivot.y, 0.1f));
    }

    constexpr float kRodLength = 1.8f;
    constexpr float kBobSize = 0.5f;
    constexpr float kStartAngleDeg = 50.0f;
    const float angle = glm::radians(kStartAngleDeg);
    // Tilted by the start angle, the weight's own up axis points at the pivot.
    const glm::vec3 toPivot = kRodLength * glm::vec3(0.0f, std::cos(angle), std::sin(angle));

    const auto bobMaterial = makePlainMaterial(resources, "demo_pendulum_bob",
                                               glm::vec3(0.15f, 0.45f, 0.85f), 0.0f, 0.35f);
    Entity& bob = addMeshEntity(scene, "Pendulum (freeze me)", resources.getSphereMesh(),
                                bobMaterial, pivot - toPivot, glm::vec3(kBobSize));
    bob.transform.rotation = glm::vec3(kStartAngleDeg, 0.0f, 0.0f);
    addBody(bob, CollisionShapeType::SPHERE, 10.0f, SurfaceMaterial::Metal);
    auto* joint = bob.addComponent<JointComponent>();
    joint->type = ConstraintType::POINT;
    joint->pivotOffset = toPivot;
    bob.addComponent<FreezableComponent>();

    // The rod is a child, so it swings with the weight; its size is divided
    // by the weight's scale, which it inherits.
    auto rod = std::make_unique<Entity>("Pendulum Rod");
    rod->transform.position = glm::vec3(0.0f, kRodLength * 0.5f / kBobSize, 0.0f);
    rod->transform.scale = glm::vec3(0.04f, kRodLength, 0.04f) / kBobSize;
    const auto rodMesh = resources.getCylinderMesh();
    rod->addComponent<MeshRenderer>(rodMesh, metal)->setBounds(rodMesh->getLocalBounds());
    bob.addChild(std::move(rod));
}

} // namespace

void addInteractionDemo(Scene& scene, ResourceManager& resources)
{
    const auto cube = resources.getCubeMesh();

    auto wood = resources.createMaterial("demo_crate");
    wood->setType(MaterialType::PBR);
    wood->setRoughness(0.9f);
    wood->setDiffuseTexture(resources.loadTexture("textures/plank_flooring_04_diff_2k.jpg"));
    wood->setNormalMap(resources.loadTexture("textures/plank_flooring_04_nor_gl_2k.jpg", true));
    const auto metal = makePlainMaterial(resources, "demo_steel", glm::vec3(0.35f, 0.36f, 0.38f),
                                         1.0f, 0.5f);

    // Crates to stack and throw: one on its own, two stacked.
    constexpr float kCrateSize = 0.5f;
    const glm::vec3 crates[] = {
        {-11.8f, kCrateSize * 0.5f, -8.2f},
        {-10.9f, kCrateSize * 0.5f, -8.2f},
        {-10.9f, kCrateSize * 1.5f, -8.2f},
    };
    for (const glm::vec3& position : crates)
    {
        Entity& crate = addMeshEntity(scene, "Crate", cube, wood, position,
                                      glm::vec3(kCrateSize));
        addBody(crate, CollisionShapeType::BOX, 8.0f, SurfaceMaterial::Wood);
        crate.addComponent<InteractableComponent>()->throwForce = 80.0f;
    }

    // Heavier than the default 50 kg limit, so the player cannot lift it.
    Entity& block = addMeshEntity(scene, "Steel Block (too heavy)", cube, metal,
                                  glm::vec3(-12.4f, 0.3f, -9.6f), glm::vec3(0.6f));
    addBody(block, CollisionShapeType::BOX, 200.0f, SurfaceMaterial::Metal);
    block.addComponent<InteractableComponent>();

    // Throw it, then freeze it in mid-air.
    const auto ballMaterial = makePlainMaterial(resources, "demo_ball",
                                                glm::vec3(0.85f, 0.25f, 0.1f), 0.0f, 0.5f);
    Entity& ball = addMeshEntity(scene, "Ball (throw, then freeze)", resources.getSphereMesh(),
                                 ballMaterial, glm::vec3(-9.8f, 0.2f, -8.2f), glm::vec3(0.4f));
    addBody(ball, CollisionShapeType::SPHERE, 1.5f, SurfaceMaterial::Default);
    ball.addComponent<InteractableComponent>()->throwForce = 12.0f;
    ball.addComponent<FreezableComponent>();

    addPendulum(scene, resources, metal);
}

} // namespace Vestige
