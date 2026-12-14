// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_height_field.h
/// @brief Builds a Jolt height-field collider from a terrain's heightmap.
#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

#include "physics/collider_sync.h"
#include "physics/surface_material.h"

#include <Jolt/Physics/Body/BodyID.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace Vestige
{

/// @brief A square heightmap in the terrain's own units. Plain data, so the
/// physics module needs no Terrain (and no GL context) to build the collider.
struct TerrainHeightFieldDesc
{
    std::vector<float> heights01;  ///< sampleCount² normalised heights, row-major (z * sampleCount + x)
    int sampleCount = 0;           ///< Samples along each side
    glm::vec3 origin{0.0f};        ///< World position of sample (0, 0); y is ignored
    float spacingX = 1.0f;         ///< World metres between samples along X
    float spacingZ = 1.0f;         ///< World metres between samples along Z
    float heightScale = 1.0f;      ///< World height of a normalised 1.0
};

/// @brief Creates a static height-field shape whose surface at sample (x, z)
/// is world (origin.x + x * spacingX, heights01 * heightScale,
/// origin.z + z * spacingZ) — the same heights Terrain::getHeight returns.
/// @return The shape, or null when the desc is malformed or Jolt refuses it.
JPH::ShapeRefC createTerrainHeightFieldShape(const TerrainHeightFieldDesc& desc);

class PhysicsWorld;

/// @brief The surface material most of a terrain is painted with, from its
/// splatmap weights summed over every texel. The channels are the terrain
/// shader's: R grass, G rock, B dirt, A sand. A tie goes to the earlier
/// channel; all zero is Default.
SurfaceMaterial dominantTerrainMaterial(const glm::dvec4& splatTotals);

/// @brief Keeps the terrain body's surface-material tag in step with the
/// terrain's paint. Painting changes no heights, so it needs no new collider;
/// once a stroke settles (ColliderSync) the body is re-tagged.
class TerrainSurfaceTag
{
public:
    /// @brief Tags @p body now and records @p splatRevision as tagged.
    void tag(PhysicsWorld& world, JPH::BodyID body, std::uint64_t splatRevision,
             const glm::dvec4& splatTotals);

    /// @brief Re-tags @p body when the paint has changed and settled. The
    ///        totals are only summed then. Returns true when it re-tagged.
    bool update(PhysicsWorld& world, JPH::BodyID body, std::uint64_t splatRevision,
                const std::function<glm::dvec4()>& splatTotals);

private:
    ColliderSync m_sync;
};

} // namespace Vestige
