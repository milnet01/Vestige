// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberment.cpp
/// @brief Runtime mesh splitting implementation.

#include "physics/dismemberment.h"
#include "animation/humanoid_rig.h"
#include "animation/skeleton.h"
#include "utils/weld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace Vestige
{

namespace
{

/// Per joint: whether a cut at @a cutBone takes it off with the limb.
std::vector<bool> severedJoints(const Skeleton& skeleton, int cutBone)
{
    std::vector<bool> severed;
    for (int joint = 0; joint < skeleton.getJointCount(); ++joint)
    {
        severed.push_back(isJointInBranch(skeleton, joint, cutBone));
    }
    return severed;
}

/// Which vertices share an edge with each vertex, or its place and skinning: a
/// mesh shaded flat shares no vertex between its triangles.
std::vector<std::vector<uint32_t>> findNeighbours(const std::vector<Vertex>& vertices,
                                                  const std::vector<uint32_t>& indices)
{
    const size_t vertexCount = vertices.size();
    std::vector<std::vector<uint32_t>> neighbours(vertexCount);
    const std::vector<uint32_t> first = firstWithSameKey(vertexCount, [&vertices](size_t v)
    {
        std::array<float, 11> key{};
        for (int i = 0; i < 3; ++i)
        {
            key[static_cast<size_t>(i)] = vertices[v].position[i] + 0.0f;
        }
        for (int i = 0; i < 4; ++i)
        {
            key[static_cast<size_t>(3 + i)] = static_cast<float>(vertices[v].boneIds[i]);
            key[static_cast<size_t>(7 + i)] = vertices[v].boneWeights[i] + 0.0f;
        }
        return key;
    });
    for (uint32_t v = 0; v < vertexCount; ++v)
    {
        if (first[v] != v)
        {
            neighbours[v].push_back(first[v]);
            neighbours[first[v]].push_back(v);
        }
    }
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const uint32_t t[3] = {indices[i], indices[i + 1], indices[i + 2]};
        if (t[0] >= vertexCount || t[1] >= vertexCount || t[2] >= vertexCount)
            continue;
        for (int e = 0; e < 3; ++e)
        {
            neighbours[t[e]].push_back(t[(e + 1) % 3]);
            neighbours[t[(e + 1) % 3]].push_back(t[e]);
        }
    }
    return neighbours;
}

/// Marks everything reached from one vertex through edges, as far as
/// @a mayJoin lets it. Gives the marked vertices.
template <typename MayJoin>
std::vector<uint32_t> spreadFrom(uint32_t start,
                                 const std::vector<std::vector<uint32_t>>& neighbours,
                                 std::vector<int>& marked, MayJoin mayJoin)
{
    marked[start] = 1;
    std::vector<uint32_t> reached = {start};
    for (size_t next = 0; next < reached.size(); ++next)
    {
        for (const uint32_t n : neighbours[reached[next]])
        {
            if (marked[n] == 0 && mayJoin(n))
            {
                marked[n] = 1;
                reached.push_back(n);
            }
        }
    }
    return reached;
}

/// Skin past the cut that follows the limb. A few vertices of the chest can
/// follow the arm as well; a patch that small, with body skin past the cut
/// around it, is left out.
std::vector<uint32_t> findLimbSkin(const std::vector<int>& limbSkinned,
                                   const std::vector<float>& distance,
                                   const std::vector<std::vector<uint32_t>>& neighbours)
{
    constexpr float kLeastShare = 0.05f;
    const auto isLimb = [&](uint32_t v) { return limbSkinned[v] == 1 && distance[v] >= 0.0f; };
    size_t limbCount = 0;
    for (uint32_t v = 0; v < limbSkinned.size(); ++v)
    {
        limbCount += isLimb(v) ? 1u : 0u;
    }

    std::vector<uint32_t> skin;
    std::vector<int> seen(limbSkinned.size(), 0);
    for (uint32_t v = 0; v < limbSkinned.size(); ++v)
    {
        if (seen[v] != 0 || !isLimb(v))
        {
            continue;
        }
        const std::vector<uint32_t> patch = spreadFrom(v, neighbours, seen, isLimb);
        const bool onTheBody = std::any_of(patch.begin(), patch.end(), [&](uint32_t p)
        {
            return std::any_of(neighbours[p].begin(), neighbours[p].end(), [&](uint32_t n)
            {
                return distance[n] >= 0.0f && !isLimb(n);
            });
        });
        if (!onTheBody
            || static_cast<float>(patch.size()) >= kLeastShare * static_cast<float>(limbCount))
        {
            skin.insert(skin.end(), patch.begin(), patch.end());
        }
    }
    return skin;
}

/// How thick the limb is where it is cut: how far its skin usually lies from
/// the line through the cut along its normal. Looks at the first quarter of
/// the limb, or at all of it when no vertex lies there.
float limbRadiusAtCut(const std::vector<uint32_t>& limbSkin, const std::vector<float>& distance,
                      const std::vector<float>& fromLine)
{
    float reach = 0.0f;
    for (const uint32_t v : limbSkin)
    {
        reach = std::max(reach, distance[v]);
    }
    std::vector<float> nearCut;
    std::vector<float> anywhere;
    for (const uint32_t v : limbSkin)
    {
        anywhere.push_back(fromLine[v]);
        if (distance[v] <= 0.25f * reach)
        {
            nearCut.push_back(fromLine[v]);
        }
    }
    std::vector<float>& radii = nearCut.empty() ? anywhere : nearCut;
    if (radii.empty())
    {
        return 0.0f;
    }
    const auto middle = radii.begin() + static_cast<std::ptrdiff_t>(radii.size() / 2);
    std::nth_element(radii.begin(), middle, radii.end());
    return *middle;
}

} // namespace

SplitResult Dismemberment::splitAtBone(
    const std::vector<Vertex>& vertices,
    const std::vector<uint32_t>& indices,
    const DismembermentZone& zone,
    const Skeleton& skeleton,
    const std::vector<glm::mat4>& boneMatrices)
{
    SplitResult result;

    if (vertices.empty() || indices.empty() || zone.boneIndex < 0)
    {
        result.success = false;
        return result;
    }

    // The cut plane is given in the joint's space: its normal runs along the
    // bone into the severed limb, and cutPlaneOffset moves it that far along
    // the normal from the joint. boneMatrices are raw global joint transforms (joint to model
    // space), not skinning matrices, which also hold the inverse bind matrix.
    glm::vec3 localNormal = zone.cutPlaneNormal;
    const float localNormalLength = glm::length(localNormal);
    if (localNormalLength > 1e-6f)
    {
        localNormal /= localNormalLength;
    }
    glm::vec3 cutCenter = localNormal * zone.cutPlaneOffset;
    glm::vec3 cutNormal = localNormal;

    if (static_cast<size_t>(zone.boneIndex) < boneMatrices.size())
    {
        const glm::mat4& joint = boneMatrices[static_cast<size_t>(zone.boneIndex)];
        cutCenter = glm::vec3(joint * glm::vec4(cutCenter, 1.0f));
        cutNormal = glm::vec3(joint * glm::vec4(localNormal, 0.0f));
        const float cutNormalLength = glm::length(cutNormal);
        if (cutNormalLength > 1e-6f)
        {
            cutNormal /= cutNormalLength;
        }
    }

    // Which side of the cut each vertex goes to (1 = severed limb). Past the
    // plane, the limb side is the limb's own skin and what mesh edges join to
    // it of the joint the limb hangs from (the parent), which can lie past a
    // cut at or before the weight boundary. Only near the limb's line: the
    // plane under a shoulder also passes through the chest.
    constexpr float kWeightThreshold = 0.1f;
    std::vector<int> limbSkinned;
    classifyVertices(vertices, zone.boneIndex, skeleton, kWeightThreshold, limbSkinned);
    const int parentJoint = zone.boneIndex < skeleton.getJointCount()
        ? skeleton.m_joints[static_cast<size_t>(zone.boneIndex)].parentIndex
        : -1;
    std::vector<float> distance(vertices.size());
    std::vector<float> fromLine(vertices.size());
    for (size_t v = 0; v < vertices.size(); ++v)
    {
        const glm::vec3 toVertex = vertices[v].position - cutCenter;
        distance[v] = glm::dot(toVertex, cutNormal);
        fromLine[v] = glm::length(toVertex - distance[v] * cutNormal);
    }

    const std::vector<std::vector<uint32_t>> neighbours =
        findNeighbours(vertices, indices);
    const std::vector<uint32_t> limbSkin = findLimbSkin(limbSkinned, distance, neighbours);
    std::vector<int> side(vertices.size(), 0);
    for (const uint32_t v : limbSkin)
    {
        side[v] = 1;
    }
    constexpr float kUnevenness = 1.5f;  // a limb is not round
    const float limbRadius = kUnevenness * limbRadiusAtCut(limbSkin, distance, fromLine);
    const auto isNearbyParentSkin = [&](uint32_t v)
    {
        if (parentJoint < 0 || distance[v] < 0.0f || fromLine[v] > limbRadius)
        {
            return false;
        }
        for (int bi = 0; bi < 4; ++bi)
        {
            if (vertices[v].boneIds[bi] == parentJoint
                && vertices[v].boneWeights[bi] >= kWeightThreshold)
            {
                return true;
            }
        }
        return false;
    };
    for (const uint32_t v : limbSkin)
    {
        spreadFrom(v, neighbours, side, isNearbyParentSkin);
    }

    // Track vertex remapping for body and limb meshes
    std::vector<int> bodyVertMap(vertices.size(), -1);
    std::vector<int> limbVertMap(vertices.size(), -1);

    // Index in one half (limb or body) of source vertex idx, added on first use.
    auto corner = [&](bool limb, uint32_t idx) -> uint32_t
    {
        std::vector<int>& map = limb ? limbVertMap : bodyVertMap;
        std::vector<Vertex>& out = limb ? result.limbVertices : result.bodyVertices;
        if (map[idx] < 0)
        {
            map[idx] = static_cast<int>(out.size());
            out.push_back(vertices[idx]);
        }
        return static_cast<uint32_t>(map[idx]);
    };
    auto triangle = [&](bool limb, uint32_t a, uint32_t b, uint32_t c)
    {
        std::vector<uint32_t>& out = limb ? result.limbIndices : result.bodyIndices;
        for (const uint32_t index : {a, b, c})
        {
            out.push_back(index);
        }
    };
    // A piece of a split triangle; skipped when it has no area (a cut that
    // falls on a corner of the triangle).
    auto piece = [&](bool limb, uint32_t a, uint32_t b, uint32_t c)
    {
        const std::vector<Vertex>& verts = limb ? result.limbVertices : result.bodyVertices;
        const glm::vec3 e1 = verts[b].position - verts[a].position;
        const glm::vec3 e2 = verts[c].position - verts[a].position;
        if (glm::length(glm::cross(e1, e2)) > 1e-6f * glm::length(e1) * glm::length(e2))
        {
            triangle(limb, a, b, c);
        }
    };

    // Where the cut crosses an edge, one vertex in each half; made once per
    // edge so the triangles on both sides of the edge share it.
    struct EdgeCut
    {
        uint32_t body;
        uint32_t limb;
    };
    std::unordered_map<uint64_t, EdgeCut> edgeCuts;

    // Boundary edge points for cap generation (one per cut edge)
    std::vector<glm::vec3> edgePoints;

    auto cutEdge = [&](uint32_t a, uint32_t b) -> EdgeCut
    {
        const uint32_t lo = std::min(a, b);
        const uint32_t hi = std::max(a, b);
        const uint64_t key = (static_cast<uint64_t>(lo) << 32) | hi;
        auto found = edgeCuts.find(key);
        if (found != edgeCuts.end())
        {
            return found->second;
        }

        const Vertex& va = vertices[lo];
        const Vertex& vb = vertices[hi];
        const float da = distance[lo];
        const float db = distance[hi];
        float t = 0.5f;
        if (std::abs(da - db) > 0.0001f)
        {
            t = glm::clamp(da / (da - db), 0.0f, 1.0f);
        }
        const Vertex cut = interpolateVertex(va, vb, t);

        // Each half's copy keeps the skinning of its own end of the edge, so
        // the cut edge moves with that half's bones.
        const Vertex& bodyEnd = side[lo] == 0 ? va : vb;
        const Vertex& limbEnd = side[lo] == 0 ? vb : va;
        Vertex bodyCut = cut;
        bodyCut.boneIds = bodyEnd.boneIds;
        bodyCut.boneWeights = bodyEnd.boneWeights;
        Vertex limbCut = cut;
        limbCut.boneIds = limbEnd.boneIds;
        limbCut.boneWeights = limbEnd.boneWeights;

        const EdgeCut made{static_cast<uint32_t>(result.bodyVertices.size()),
                           static_cast<uint32_t>(result.limbVertices.size())};
        result.bodyVertices.push_back(bodyCut);
        result.limbVertices.push_back(limbCut);
        edgePoints.push_back(cut.position);
        edgeCuts.emplace(key, made);
        return made;
    };

    // Process each triangle
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const uint32_t tri[3] = {indices[i], indices[i + 1], indices[i + 2]};

        if (tri[0] >= vertices.size() || tri[1] >= vertices.size() || tri[2] >= vertices.size())
            continue;

        const int s0 = side[tri[0]];
        if (s0 == side[tri[1]] && s0 == side[tri[2]])
        {
            const bool limb = s0 == 1;
            triangle(limb, corner(limb, tri[0]), corner(limb, tri[1]), corner(limb, tri[2]));
            continue;
        }

        // The triangle straddles the cut: one corner (a) is alone on its
        // side. Cut edges a-b and c-a; a's side gets the tip triangle, the
        // other side the remaining quad as two triangles. Winding is kept.
        int k = 0;
        while (side[tri[k]] == side[tri[(k + 1) % 3]] || side[tri[k]] == side[tri[(k + 2) % 3]])
        {
            ++k;
        }
        const uint32_t a = tri[k];
        const uint32_t b = tri[(k + 1) % 3];
        const uint32_t c = tri[(k + 2) % 3];
        const bool tipIsLimb = side[a] == 1;
        const EdgeCut ab = cutEdge(a, b);
        const EdgeCut ca = cutEdge(c, a);
        const uint32_t abTip = tipIsLimb ? ab.limb : ab.body;
        const uint32_t caTip = tipIsLimb ? ca.limb : ca.body;
        const uint32_t abRest = tipIsLimb ? ab.body : ab.limb;
        const uint32_t caRest = tipIsLimb ? ca.body : ca.limb;

        piece(tipIsLimb, corner(tipIsLimb, a), abTip, caTip);
        piece(!tipIsLimb, abRest, corner(!tipIsLimb, b), corner(!tipIsLimb, c));
        piece(!tipIsLimb, abRest, corner(!tipIsLimb, c), caRest);
    }

    // Close each side's cut: the body's cap faces along the cut normal (out
    // of the body) and follows the joint the limb hung from; the limb's cap
    // faces back and follows the severed bone.
    if (!edgePoints.empty())
    {
        generateCapMesh(edgePoints, cutNormal, cutCenter, std::max(parentJoint, 0),
                        result.capVertices, result.capIndices);
        generateCapMesh(edgePoints, -cutNormal, cutCenter, zone.boneIndex,
                        result.limbCapVertices, result.limbCapIndices);
    }

    // Compute limb centroid and volume
    if (!result.limbVertices.empty())
    {
        glm::vec3 sum(0.0f);
        for (const auto& v : result.limbVertices)
        {
            sum += v.position;
        }
        result.limbCentroid = sum / static_cast<float>(result.limbVertices.size());

        // Approximate volume from bounding box
        glm::vec3 bMin(FLT_MAX), bMax(-FLT_MAX);
        for (const auto& v : result.limbVertices)
        {
            bMin = glm::min(bMin, v.position);
            bMax = glm::max(bMax, v.position);
        }
        glm::vec3 size = bMax - bMin;
        result.limbVolume = size.x * size.y * size.z;
    }

    // The stump follows the joint the limb hung from: near the cut its
    // vertices also have weight on the severed bones.
    if (parentJoint >= 0)
    {
        const std::vector<bool> severed = severedJoints(skeleton, zone.boneIndex);
        for (Vertex& vertex : result.bodyVertices)
        {
            for (int i = 0; i < 4; ++i)
            {
                const int bone = vertex.boneIds[i];
                if (bone >= 0 && bone < skeleton.getJointCount()
                    && severed[static_cast<size_t>(bone)])
                {
                    vertex.boneIds[i] = parentJoint;
                }
            }
        }
    }

    result.success = !result.bodyVertices.empty() && !result.limbVertices.empty();
    return result;
}

void Dismemberment::classifyVertices(
    const std::vector<Vertex>& vertices,
    int cutBoneIndex,
    const Skeleton& skeleton,
    float weightThreshold,
    std::vector<int>& outSide)
{
    outSide.resize(vertices.size(), 0);

    const int jointCount = skeleton.getJointCount();
    const std::vector<bool> limbBones = severedJoints(skeleton, cutBoneIndex);

    // Classify each vertex based on bone weight dominance
    for (size_t vi = 0; vi < vertices.size(); ++vi)
    {
        const auto& v = vertices[vi];
        float limbWeight = 0.0f;
        float bodyWeight = 0.0f;

        for (int bi = 0; bi < 4; ++bi)
        {
            int boneIdx = v.boneIds[bi];
            float weight = v.boneWeights[bi];

            if (weight < weightThreshold)
                continue;

            if (boneIdx < 0 || boneIdx >= jointCount)
                continue;

            if (limbBones[static_cast<size_t>(boneIdx)])
            {
                limbWeight += weight;
            }
            else
            {
                bodyWeight += weight;
            }
        }

        outSide[vi] = (limbWeight > bodyWeight) ? 1 : 0;
    }
}

Vertex Dismemberment::interpolateVertex(const Vertex& a, const Vertex& b, float t)
{
    Vertex result;
    result.position = glm::mix(a.position, b.position, t);
    result.color = glm::mix(a.color, b.color, t);
    result.texCoord = glm::mix(a.texCoord, b.texCoord, t);

    // Safe normalize for interpolated direction vectors (opposite directions can mix to zero)
    auto safeNormalize = [](const glm::vec3& v) -> glm::vec3
    {
        float len = glm::length(v);
        return (len > 0.0001f) ? (v / len) : glm::vec3(0.0f, 1.0f, 0.0f);
    };
    result.normal = safeNormalize(glm::mix(a.normal, b.normal, t));
    result.tangent = safeNormalize(glm::mix(a.tangent, b.tangent, t));
    result.bitangent = safeNormalize(glm::mix(a.bitangent, b.bitangent, t));

    // Interpolate bone weights — take the dominant side
    if (t < 0.5f)
    {
        result.boneIds = a.boneIds;
        result.boneWeights = a.boneWeights;
    }
    else
    {
        result.boneIds = b.boneIds;
        result.boneWeights = b.boneWeights;
    }

    return result;
}

void Dismemberment::generateCapMesh(
    const std::vector<glm::vec3>& edgePoints,
    const glm::vec3& cutPlaneNormal,
    const glm::vec3& cutPlaneCenter,
    int boneIndex,
    std::vector<Vertex>& outVertices,
    std::vector<uint32_t>& outIndices)
{
    if (edgePoints.size() < 3)
        return;

    // The cap faces along cutPlaneNormal (counter-clockwise seen from that side).
    float normalLen = glm::length(cutPlaneNormal);
    if (normalLen < 0.0001f)
        return;
    glm::vec3 normal = cutPlaneNormal / normalLen;

    // Build local 2D frame on the cut plane
    glm::vec3 tangent;
    if (std::abs(normal.y) < 0.9f)
        tangent = glm::normalize(glm::cross(normal, glm::vec3(0, 1, 0)));
    else
        tangent = glm::normalize(glm::cross(normal, glm::vec3(1, 0, 0)));
    glm::vec3 bitangent = glm::cross(normal, tangent);

    // Project the edge points onto the cut plane (a cut edge that snapped to a
    // mesh corner can lie off it), then take their centroid.
    std::vector<glm::vec3> projected;
    projected.reserve(edgePoints.size());
    glm::vec3 center(0.0f);
    for (const auto& p : edgePoints)
    {
        projected.push_back(p - glm::dot(p - cutPlaneCenter, normal) * normal);
        center += projected.back();
    }
    center /= static_cast<float>(projected.size());

    // Sort points by angle
    struct AnglePoint
    {
        glm::vec3 pos;
        float angle;
    };

    std::vector<AnglePoint> sortedPoints;
    sortedPoints.reserve(projected.size());
    for (const auto& p : projected)
    {
        glm::vec3 d = p - center;
        float angle = std::atan2(glm::dot(d, bitangent), glm::dot(d, tangent));
        sortedPoints.push_back({p, angle});
    }

    std::sort(sortedPoints.begin(), sortedPoints.end(),
              [](const AnglePoint& a, const AnglePoint& b)
              { return a.angle < b.angle; });

    // Remove near-duplicate points
    std::vector<glm::vec3> uniquePoints;
    uniquePoints.reserve(sortedPoints.size());
    for (const auto& sp : sortedPoints)
    {
        bool duplicate = false;
        for (const auto& existing : uniquePoints)
        {
            if (glm::distance(existing, sp.pos) < 0.001f)
            {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
        {
            uniquePoints.push_back(sp.pos);
        }
    }

    if (uniquePoints.size() < 3)
        return;

    // Fan triangulation from center
    auto baseIdx = static_cast<uint32_t>(outVertices.size());

    // Add center vertex
    Vertex centerVert;
    centerVert.position = center;
    centerVert.normal = normal;
    centerVert.tangent = tangent;
    centerVert.bitangent = bitangent;
    centerVert.color = glm::vec3(1.0f);
    centerVert.texCoord = glm::vec2(0.5f, 0.5f);
    centerVert.boneIds = glm::ivec4(boneIndex, 0, 0, 0);
    centerVert.boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    outVertices.push_back(centerVert);

    // Add edge vertices
    for (const auto& p : uniquePoints)
    {
        Vertex v;
        v.position = p;
        v.normal = normal;
        v.tangent = tangent;
        v.bitangent = bitangent;
        v.color = glm::vec3(1.0f);
        // UV from planar projection
        glm::vec3 d = p - center;
        v.texCoord = glm::vec2(glm::dot(d, tangent), glm::dot(d, bitangent));
        v.boneIds = glm::ivec4(boneIndex, 0, 0, 0);
        v.boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        outVertices.push_back(v);
    }

    // Fan triangles
    for (size_t i = 0; i < uniquePoints.size(); ++i)
    {
        size_t next = (i + 1) % uniquePoints.size();
        outIndices.push_back(baseIdx);
        outIndices.push_back(baseIdx + 1 + static_cast<uint32_t>(i));
        outIndices.push_back(baseIdx + 1 + static_cast<uint32_t>(next));
    }
}

} // namespace Vestige
