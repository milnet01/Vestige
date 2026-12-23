// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file fracture.h
/// @brief Cuts a convex mesh into Voronoi cells.
#pragma once

#include "utils/aabb.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief A single fragment produced by Voronoi fracture.
struct FractureFragment
{
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<glm::vec2> uvs;
    std::vector<uint32_t> indices;
    std::vector<bool> isInteriorFace;  ///< One per index: true for faces created by a cut between cells
    glm::vec3 centroid = glm::vec3(0.0f);  ///< Centre of mass (uniform density)
    float volume = 0.0f;
};

/// @brief Result of a Voronoi fracture operation.
struct FractureResult
{
    std::vector<FractureFragment> fragments;
    bool success = false;
};

/// @brief Voronoi-based mesh fracture algorithm.
///
/// Splits a convex mesh into multiple fragments using Voronoi cells. The seed
/// points gather around one place, so the fragments are smaller there. Objects
/// are cut before anything hits them (cutIntoPieces), so that place is the
/// mesh's middle, not where a hit landed.
class Fracture
{
public:
    /// @brief Fractures a convex mesh into fragments using Voronoi decomposition.
    ///
    /// The mesh must be convex (see isConvex). Seeds that land on one point
    /// make one fragment, so fewer than fragmentCount can come back. Keep the
    /// mesh near the origin: volumes and centres of mass are summed from it, in
    /// single precision.
    /// @param vertices Mesh vertex positions.
    /// @param indices Triangle indices.
    /// @param fragmentCount Number of fragments to produce.
    /// @param impactPoint Where the seeds gather, in the same space as @p vertices.
    /// @param seed Random seed for reproducible results.
    /// @return Fracture result containing fragments.
    static FractureResult fractureConvex(
        const std::vector<glm::vec3>& vertices,
        const std::vector<uint32_t>& indices,
        int fragmentCount,
        const glm::vec3& impactPoint,
        uint32_t seed = 0);

    /// @brief Generates Voronoi seed points, more of them near one place.
    /// @param bounds Bounding box of the mesh.
    /// @param count Number of seed points to generate.
    /// @param impactBias The place more seeds are put near.
    /// @param seed Random seed.
    /// @return Generated seed points within the bounding box.
    static std::vector<glm::vec3> generateSeeds(
        const AABB& bounds,
        int count,
        const glm::vec3& impactBias,
        uint32_t seed);

    /// @brief Computes the volume of a triangle mesh using the divergence theorem.
    /// @param positions Vertex positions.
    /// @param indices Triangle indices.
    /// @return Signed volume (positive for outward-facing normals).
    static float computeVolume(
        const std::vector<glm::vec3>& positions,
        const std::vector<uint32_t>& indices);

    /// @brief True when every vertex lies inside (or on) every face plane, within
    /// a tolerance scaled by the mesh size. fractureConvex needs a convex mesh:
    /// it cuts any other to the intersection of its faces' half-spaces.
    static bool isConvex(
        const std::vector<glm::vec3>& vertices,
        const std::vector<uint32_t>& indices);

    /// @brief Computes the centroid of a set of points.
    static glm::vec3 computeCentroid(const std::vector<glm::vec3>& points);

private:
    /// @brief Triangulates a convex polygon (fan triangulation).
    /// @param polygon Ordered polygon vertices.
    /// @param outPositions Output positions.
    /// @param outNormals Output normals.
    /// @param outUvs Output UVs.
    /// @param outIndices Output indices.
    /// @param isInterior Whether this face is an interior (cut) face.
    /// @param outInterior Output interior flags.
    static void triangulateFace(
        const std::vector<glm::vec3>& polygon,
        const glm::vec3& faceNormal,
        std::vector<glm::vec3>& outPositions,
        std::vector<glm::vec3>& outNormals,
        std::vector<glm::vec2>& outUvs,
        std::vector<uint32_t>& outIndices,
        bool isInterior,
        std::vector<bool>& outInterior);
};

} // namespace Vestige
