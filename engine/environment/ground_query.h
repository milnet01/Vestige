// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ground_query.h
/// @brief Where the ground is: the terrain where there is one, otherwise the
///        flat plane at y = 0.
///
/// Every editor tool that places something on the ground asks here, so they
/// all agree on what the cursor points at. CPU only: nothing is read back
/// from the GPU, so a brush may ask on every step of a stroke.
#pragma once

#include <glm/glm.hpp>

namespace Vestige
{

class Terrain;
struct Ray;

/// @brief A point on the ground and which way the ground faces there.
struct GroundHit
{
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
};

/// @brief Finds the ground a ray points at.
/// @param terrain The terrain in the scene, or nullptr when there is none.
/// @return False when the ray meets neither the terrain nor the plane.
bool groundUnderRay(const Ray& ray, const Terrain* terrain, GroundHit& outHit);

/// @brief The ground's height at a world position: 0 off the terrain's edge
///        or when there is none.
float groundHeightAt(const Terrain* terrain, float worldX, float worldZ);

/// @brief The way the ground faces at a world position: straight up off the
///        terrain, or without one.
glm::vec3 groundNormalAt(const Terrain* terrain, float worldX, float worldZ);

} // namespace Vestige
