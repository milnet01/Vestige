// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_breakables.cpp
/// @brief Builds the material demo's breakable-objects station.
#include "core/demo_breakables.h"

#include "environment/foliage_manager.h"
#include "physics/breakable_component.h"
#include "physics/rigid_body.h"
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

constexpr float STATION_Z = -10.5f;
constexpr float GROUND_Y = 0.02f;  ///< The demo's ground plane.
constexpr float PLINTH_HEIGHT = 0.3f;

std::shared_ptr<Material> plainMaterial(ResourceManager& resources, const std::string& name,
                                        const glm::vec3& colour, float metallic, float roughness)
{
    auto material = resources.createMaterial(name);
    material->setType(MaterialType::PBR);
    material->setAlbedo(colour);
    material->setMetallic(metallic);
    material->setRoughness(roughness);
    return material;
}

/// A mesh with a box body of the same size, standing on @p base.
Entity* addSolid(Scene& scene, const std::string& name, const std::shared_ptr<Mesh>& mesh,
                 const std::shared_ptr<Material>& material, const glm::vec3& base,
                 const glm::vec3& size, SurfaceMaterial surface)
{
    Entity* entity = scene.createEntity(name);
    entity->transform.position = base + glm::vec3(0.0f, 0.5f * size.y, 0.0f);
    entity->transform.scale = size;
    entity->addComponent<MeshRenderer>(mesh, material);
    auto* body = entity->addComponent<RigidBody>();
    body->shapeSize = 0.5f * size;
    body->surfaceMaterial = surface;
    return entity;
}

BreakableComponent* makeBreakable(Entity& entity, float mass, float breakImpulse, int pieces)
{
    auto* body = entity.getComponent<RigidBody>();
    body->motionType = BodyMotionType::DYNAMIC;
    body->mass = mass;
    auto* breakable = entity.addComponent<BreakableComponent>();
    breakable->breakImpulse = breakImpulse;
    breakable->fragmentCount = pieces;
    breakable->fragmentLifetime = 10.0f;
    return breakable;
}

} // namespace

void addBreakablesDemo(Scene& scene, ResourceManager& resources, FoliageManager& foliage)
{
    foliage.eraseAllFoliage(glm::vec3(0.0f, 0.0f, STATION_Z), 4.0f);

    const auto stone = plainMaterial(resources, "breakable_stone",
                                     glm::vec3(0.72f, 0.69f, 0.62f), 0.0f, 0.8f);
    const auto glaze = plainMaterial(resources, "breakable_glaze",
                                     glm::vec3(0.10f, 0.28f, 0.45f), 0.0f, 0.2f);
    const auto clay = plainMaterial(resources, "breakable_clay",
                                    glm::vec3(0.65f, 0.32f, 0.18f), 0.0f, 0.9f);
    const auto iron = plainMaterial(resources, "breakable_iron",
                                    glm::vec3(0.35f, 0.35f, 0.37f), 1.0f, 0.4f);
    const auto cube = resources.getCubeMesh();
    const auto cylinder = resources.getCylinderMesh();

    addSolid(scene, "Breakables Plinth", cube, stone, glm::vec3(0.0f, GROUND_Y, STATION_Z),
             glm::vec3(6.0f, PLINTH_HEIGHT, 1.4f), SurfaceMaterial::Stone);

    const float top = GROUND_Y + PLINTH_HEIGHT;
    Entity* column = addSolid(scene, "Breakable Column", cylinder, stone,
                              glm::vec3(-2.0f, top, STATION_Z), glm::vec3(0.5f, 1.6f, 0.5f),
                              SurfaceMaterial::Stone);
    makeBreakable(*column, 150.0f, 200.0f, 12);

    Entity* boxVase = addSolid(scene, "Breakable Box Vase", cube, glaze,
                               glm::vec3(0.0f, top, STATION_Z), glm::vec3(0.5f, 0.8f, 0.5f),
                               SurfaceMaterial::Glass);
    makeBreakable(*boxVase, 20.0f, 30.0f, 16)->insideMaterial = clay;

    Entity* roundVase = addSolid(scene, "Breakable Round Vase", cylinder, glaze,
                                 glm::vec3(2.0f, top, STATION_Z), glm::vec3(0.5f, 0.7f, 0.5f),
                                 SurfaceMaterial::Glass);
    makeBreakable(*roundVase, 15.0f, 30.0f, 10)->insideMaterial = clay;

    // Nothing holds the ball up: it falls on the box vase when Play starts.
    const float diameter = 0.5f;
    Entity* ball = addSolid(scene, "Falling Iron Ball", resources.getSphereMesh(), iron,
                            glm::vec3(0.05f, 4.0f, STATION_Z), glm::vec3(diameter),
                            SurfaceMaterial::Metal);
    auto* ballBody = ball->getComponent<RigidBody>();
    ballBody->motionType = BodyMotionType::DYNAMIC;
    ballBody->shapeType = CollisionShapeType::SPHERE;
    ballBody->shapeSize = glm::vec3(0.5f * diameter);
    ballBody->mass = 40.0f;
}

} // namespace Vestige
