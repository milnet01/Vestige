// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file severed_limb.cpp
/// @brief Limb cutting implementation.
#include "physics/severed_limb.h"

#include "physics/dismemberment.h"
#include "physics/fracture_pieces.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace Vestige
{

namespace
{

glm::vec3 unitOr(const glm::vec3& v, const glm::vec3& fallback)
{
    const float length = glm::length(v);
    return length > 1e-6f ? v / length : fallback;
}

/// Bakes the pose into a mesh, which then needs no skeleton.
void poseMesh(MeshGeometry& mesh, const std::vector<glm::mat4>& skin, const glm::mat4& toLimb)
{
    if (glm::determinant(glm::mat3(toLimb)) < 0.0f)
    {
        // Mirrored: without this its triangles would face inwards.
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            std::swap(mesh.indices[i], mesh.indices[i + 1]);
        }
    }
    for (Vertex& vertex : mesh.vertices)
    {
        glm::mat4 blend(0.0f);
        float total = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const int bone = vertex.boneIds[i];
            const float weight = vertex.boneWeights[i];
            if (weight > 0.0f && bone >= 0 && static_cast<std::size_t>(bone) < skin.size())
            {
                blend += skin[static_cast<std::size_t>(bone)] * weight;
                total += weight;
            }
        }
        if (total > 0.0f)
        {
            blend = toLimb * (blend / total);
            const glm::mat3 turn(blend);
            vertex.position = glm::vec3(blend * glm::vec4(vertex.position, 1.0f));
            vertex.normal = unitOr(turn * vertex.normal, vertex.normal);
            vertex.tangent = unitOr(turn * vertex.tangent, vertex.tangent);
            vertex.bitangent = unitOr(turn * vertex.bitangent, vertex.bitangent);
        }
        vertex.boneIds = glm::ivec4(0);
        vertex.boneWeights = glm::vec4(0.0f);
    }
}

/// Six times the volume between a closed surface's triangles and the origin.
float signedVolume6(const MeshGeometry& mesh)
{
    float sum = 0.0f;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        const glm::vec3& a = mesh.vertices[mesh.indices[i]].position;
        const glm::vec3& b = mesh.vertices[mesh.indices[i + 1]].position;
        const glm::vec3& c = mesh.vertices[mesh.indices[i + 2]].position;
        sum += glm::dot(a, glm::cross(b, c));
    }
    return sum;
}

} // namespace

SeveredLimb cutLimb(const LimbCut& cut)
{
    SeveredLimb limb;
    float volume6 = 0.0f;
    for (const LimbCutMesh& mesh : cut.meshes)
    {
        SplitResult split =
            Dismemberment::splitAtBone(mesh.geometry->vertices, mesh.geometry->indices, cut.zone,
                                       *cut.skeleton, cut.bindPose);
        CutMesh halves;
        halves.cut = !split.limbIndices.empty();
        if (halves.cut)
        {
            halves.body = {std::move(split.bodyVertices), std::move(split.bodyIndices)};
            halves.bodyCap = {std::move(split.capVertices), std::move(split.capIndices)};
            halves.limb = {std::move(split.limbVertices), std::move(split.limbIndices)};
            halves.limbCap = {std::move(split.limbCapVertices), std::move(split.limbCapIndices)};
            poseMesh(halves.limb, cut.skinMatrices, mesh.toLimb);
            poseMesh(halves.limbCap, cut.skinMatrices, mesh.toLimb);
            for (const Vertex& vertex : halves.limb.vertices)
            {
                limb.hull.push_back(vertex.position);
            }
            volume6 += signedVolume6(halves.limb) + signedVolume6(halves.limbCap);
        }
        limb.meshes.push_back(std::move(halves));
    }
    if (limb.hull.empty())
    {
        return limb;
    }

    // A mesh with holes gives no true volume: keep it to what a limb can fill
    // of its box.
    glm::vec3 low = limb.hull.front();
    glm::vec3 high = low;
    for (const glm::vec3& corner : limb.hull)
    {
        low = glm::min(low, corner);
        high = glm::max(high, corner);
    }
    const glm::vec3 size = high - low;
    const float box = size.x * size.y * size.z;
    limb.volume = std::clamp(std::abs(volume6) / 6.0f, 0.05f * box, box);
    thinHull(limb.hull);
    return limb;
}

} // namespace Vestige
