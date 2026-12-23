// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file severed_limb.h
/// @brief Cuts a limb off a skinned character, posed as it was.
#pragma once

#include "physics/dismemberment_zones.h"
#include "renderer/mesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace Vestige
{

class Skeleton;

/// @brief A mesh's vertices and triangles in main memory.
struct MeshGeometry
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;

    bool empty() const { return indices.empty(); }
};

/// @brief One mesh of a character.
struct LimbCutMesh
{
    std::shared_ptr<const MeshGeometry> geometry;  ///< In bind pose, skinned.
    /// From where the skin puts a vertex to its place next to the severed
    /// joint, unscaled, in metres.
    glm::mat4 toLimb = glm::mat4(1.0f);
};

/// @brief What to cut off, and how the character stood.
struct LimbCut
{
    std::shared_ptr<const Skeleton> skeleton;
    DismembermentZone zone;
    std::vector<LimbCutMesh> meshes;
    std::vector<glm::mat4> bindPose;      ///< Global transform per joint, in mesh space.
    std::vector<glm::mat4> skinMatrices;  ///< Per joint, as SkeletonAnimator::getBoneMatrices.
};

/// @brief One mesh's two halves and the faces that close them.
struct CutMesh
{
    bool cut = false;      ///< False when the limb has no part of this mesh.
    MeshGeometry body;     ///< In bind pose, skinned.
    MeshGeometry bodyCap;  ///< In bind pose, skinned.
    MeshGeometry limb;     ///< Next to the severed joint, not skinned.
    MeshGeometry limbCap;
};

/// @brief The cut limb, next to the severed joint, in metres.
struct SeveredLimb
{
    std::vector<CutMesh> meshes;  ///< One per LimbCut mesh.
    std::vector<glm::vec3> hull;  ///< Corners for its physics shape; empty when nothing was cut.
    float volume = 0.0f;          ///< Cubic metres.
};

/// @brief Cuts every mesh of a character at one joint. Touches no GPU or engine
///        state, so it may run on a worker thread.
SeveredLimb cutLimb(const LimbCut& cut);

} // namespace Vestige
