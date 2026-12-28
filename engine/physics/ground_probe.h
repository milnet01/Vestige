// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ground_probe.h
/// @brief Finds the ground under a character.
#pragma once

#include "physics/physics_world.h"
#include "physics/surface_material.h"

#include <glm/glm.hpp>

#include <optional>

namespace Vestige
{

class Entity;

/// @brief Ground found under a point.
struct GroundHit
{
    float height = 0.0f;  ///< World space.
    glm::vec3 normal{0.0f, 1.0f, 0.0f};  ///< Of the surface, up or down.
    JPH::BodyID body;     ///< For PhysicsWorld::getSurfaceMaterial().
};

/// @brief Looks straight down for the nearest ground. Triggers and the limbs of
///        ragdolls are none, and neither is a solid that @a from lies inside:
///        that one is beside whoever asks, not under them. What is below such a
///        solid is still found. A floor of triangles is ground whichever way
///        they are wound. The stand-in ground (PhysicsWorld::setStandInGround)
///        gives way to other ground at its height.
/// @param from Where to look from (world space).
/// @param reach How far down (m).
/// @param self Who asks: no body of this entity or of one below it is ground.
///        May be null.
/// @param other An entity whose own bodies are not ground either; 0 for none.
/// @return Nothing when there is no ground within reach.
std::optional<GroundHit> findGround(const PhysicsWorld& physics, const glm::vec3& from, float reach,
                                    const Entity* self, EntityId other = 0);

/// @brief The static body other than the stand-in ground whose surface lies at
///        @a point: up to a few centimetres above, or so little below that
///        what rests at @a point touches it. Nothing when there is none.
std::optional<GroundHit> realGroundAt(const PhysicsWorld& physics, const glm::vec3& point);

} // namespace Vestige
