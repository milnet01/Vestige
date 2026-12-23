// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberment.h
/// @brief Runtime mesh splitting and dismemberment system.
#pragma once

#include "physics/dismemberment_zones.h"
#include "renderer/mesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Result of splitting a skinned mesh at a bone boundary.
struct SplitResult
{
    // Body side (stays attached). Nothing here follows the severed bone or the
    // bones below it: weights on those are moved to the joint the limb hung
    // from, so the stump stays put when they move.
    std::vector<Vertex> bodyVertices;
    std::vector<uint32_t> bodyIndices;

    // Severed limb
    std::vector<Vertex> limbVertices;
    std::vector<uint32_t> limbIndices;

    // Cap closing the body's cut: faces along the cut normal, skinned to the
    // joint the limb hung from
    std::vector<Vertex> capVertices;
    std::vector<uint32_t> capIndices;

    // Cap closing the limb's cut: faces against the cut normal, skinned to
    // the severed bone
    std::vector<Vertex> limbCapVertices;
    std::vector<uint32_t> limbCapIndices;

    // Physics properties for the severed part
    glm::vec3 limbCentroid = glm::vec3(0.0f);
    float limbVolume = 0.0f;

    bool success = false;
};

/// @brief Performs runtime mesh splitting for dismemberment.
///
/// The cut plane splits the limb: the vertices the weights give the limb, and
/// those skinned to the joint it hangs from that join it past the plane, no
/// further from the limb's line than the limb is thick (so an arm takes no
/// chest along). A triangle that straddles the cut is split at the plane (pieces of no area are
/// dropped), and a cap closes each side's cross-section. Limit: where a body
/// vertex that cannot join the limb lies past the plane next to a limb vertex,
/// the cut on that edge snaps to the body vertex.
class Dismemberment
{
public:
    /// @brief Splits a skinned mesh at a bone boundary defined by a zone.
    /// @param vertices Source mesh vertices (with bone weights).
    /// @param indices Source mesh triangle indices.
    /// @param zone The dismemberment zone defining the cut.
    /// @param skeleton The skeleton for bone hierarchy traversal.
    /// @param boneMatrices Raw global joint transforms (joint to model space), not
    ///        skinning matrices: they place the cut plane, which the zone gives in
    ///        the joint's space (normal along the bone, offset along the normal).
    /// @return Split result with body mesh, limb mesh, and cap mesh.
    static SplitResult splitAtBone(
        const std::vector<Vertex>& vertices,
        const std::vector<uint32_t>& indices,
        const DismembermentZone& zone,
        const Skeleton& skeleton,
        const std::vector<glm::mat4>& boneMatrices);

    /// @brief Classifies vertices by bone weight dominance relative to a cut bone.
    ///
    /// Each vertex is classified as body-side (0) or limb-side (1) based on
    /// whether its dominant bone weight belongs to the severed bone or its children.
    ///
    /// @param vertices Source vertices with bone weights.
    /// @param cutBoneIndex Index of the bone being severed.
    /// @param skeleton Skeleton for hierarchy traversal.
    /// @param weightThreshold Minimum weight to consider a bone "dominant".
    /// @param outSide Output: 0 = body side, 1 = limb side (one per vertex).
    static void classifyVertices(
        const std::vector<Vertex>& vertices,
        int cutBoneIndex,
        const Skeleton& skeleton,
        float weightThreshold,
        std::vector<int>& outSide);

private:
    /// @brief Interpolates a vertex between two vertices at parameter t.
    static Vertex interpolateVertex(const Vertex& a, const Vertex& b, float t);

    /// @brief Generates a cap from the cut points, projected onto the plane,
    /// facing along @a cutPlaneNormal and skinned wholly to @a boneIndex.
    static void generateCapMesh(
        const std::vector<glm::vec3>& edgePoints,
        const glm::vec3& cutPlaneNormal,
        const glm::vec3& cutPlaneCenter,
        int boneIndex,
        std::vector<Vertex>& outVertices,
        std::vector<uint32_t>& outIndices);
};

} // namespace Vestige
