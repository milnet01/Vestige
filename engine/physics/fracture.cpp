// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file fracture.cpp
/// @brief Voronoi fracture algorithm implementation.

#include "physics/fracture.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <utility>

namespace Vestige
{

namespace
{

/// Tolerances, as fractions of the mesh's bounding-box diagonal so they fit a
/// 1 cm mesh and a 100 m one alike. Points closer than kPlaneTolerance to a
/// plane count as on it.
constexpr float kPlaneTolerance = 1e-5f;

/// Corners closer than kWeldTolerance are one corner (the same corner reached
/// from two faces differs by float rounding).
constexpr float kWeldTolerance = 1e-5f;

/// A triangle whose sine of the angle at its first corner is below this is a
/// sliver: rounding tilts its plane, so it gives no face plane.
constexpr float kSliverSine = 1e-3f;

/// The tolerances in mesh units.
struct Tolerances
{
    float plane;
    float weld;
};

Tolerances tolerancesFor(const std::vector<glm::vec3>& vertices)
{
    glm::vec3 bMin = vertices.empty() ? glm::vec3(0.0f) : vertices[0];
    glm::vec3 bMax = bMin;
    for (const glm::vec3& v : vertices)
    {
        bMin = glm::min(bMin, v);
        bMax = glm::max(bMax, v);
    }
    const float diagonal = glm::length(bMax - bMin);
    return {kPlaneTolerance * diagonal, kWeldTolerance * diagonal};
}

/// One face of a convex cell: a convex polygon wound counter-clockwise
/// seen from outside (along @c normal).
struct CellFace
{
    std::vector<glm::vec3> polygon;
    glm::vec3 normal{0.0f};
    bool interior = false;  ///< Made by a cut between two cells.
};

using Cell = std::vector<CellFace>;

/// A tangent frame (tangent, bitangent) on a plane with this normal.
void planeFrame(const glm::vec3& normal, glm::vec3& tangent, glm::vec3& bitangent)
{
    if (std::abs(normal.y) < 0.9f)
        tangent = glm::normalize(glm::cross(normal, glm::vec3(0, 1, 0)));
    else
        tangent = glm::normalize(glm::cross(normal, glm::vec3(1, 0, 0)));
    bitangent = glm::cross(normal, tangent);
}

/// Drops repeated corners, then orders the rest counter-clockwise about
/// @a normal. The points must be the corners of one convex polygon.
std::vector<glm::vec3> orderPolygon(const std::vector<glm::vec3>& points, const glm::vec3& normal,
                                    float weld)
{
    std::vector<glm::vec3> unique;
    for (const glm::vec3& p : points)
    {
        bool seen = false;
        for (const glm::vec3& u : unique)
        {
            if (glm::distance(u, p) < weld)
            {
                seen = true;
                break;
            }
        }
        if (!seen)
            unique.push_back(p);
    }
    if (unique.size() < 3)
        return {};

    glm::vec3 center(0.0f);
    for (const glm::vec3& p : unique)
        center += p;
    center /= static_cast<float>(unique.size());

    glm::vec3 tangent;
    glm::vec3 bitangent;
    planeFrame(normal, tangent, bitangent);
    std::sort(unique.begin(), unique.end(),
        [&](const glm::vec3& a, const glm::vec3& b)
        {
            glm::vec3 da = a - center;
            glm::vec3 db = b - center;
            return std::atan2(glm::dot(da, bitangent), glm::dot(da, tangent))
                 < std::atan2(glm::dot(db, bitangent), glm::dot(db, tangent));
        });
    return unique;
}

/// The axis-aligned box as a six-faced cell.
Cell makeBoxCell(const glm::vec3& bMin, const glm::vec3& bMax, float weld)
{
    Cell cell;
    for (int axis = 0; axis < 3; ++axis)
    {
        for (int side = 0; side < 2; ++side)
        {
            CellFace face;
            face.normal = glm::vec3(0.0f);
            face.normal[axis] = side == 0 ? -1.0f : 1.0f;
            const float level = side == 0 ? bMin[axis] : bMax[axis];
            const int u = (axis + 1) % 3;
            const int v = (axis + 2) % 3;
            std::vector<glm::vec3> corners;
            for (float cu : {bMin[u], bMax[u]})
            {
                for (float cv : {bMin[v], bMax[v]})
                {
                    glm::vec3 p;
                    p[axis] = level;
                    p[u] = cu;
                    p[v] = cv;
                    corners.push_back(p);
                }
            }
            face.polygon = orderPolygon(corners, face.normal, weld);
            cell.push_back(std::move(face));
        }
    }
    return cell;
}

/// Cuts @a cell by a plane, keeping the half where
/// dot(p - planePoint, keepNormal) >= 0, and closes the cut with a new face
/// flagged @a interiorCut. Each face polygon is clipped in turn (Sutherland-
/// Hodgman), so the cell stays a polyhedron with only its real corners.
void clipCell(Cell& cell, const glm::vec3& planePoint, const glm::vec3& keepNormal,
              bool interiorCut, const Tolerances& tol)
{
    // Most planes of a finely divided mesh miss a small cell altogether.
    const auto clearOfThePlane = [&](const CellFace& face)
    {
        return std::all_of(face.polygon.begin(), face.polygon.end(), [&](const glm::vec3& p)
            { return glm::dot(p - planePoint, keepNormal) > tol.plane; });
    };
    if (std::all_of(cell.begin(), cell.end(), clearOfThePlane))
    {
        return;
    }

    Cell kept;
    kept.reserve(cell.size() + 1);
    std::vector<glm::vec3> capPoints;
    bool capExists = false;

    for (const CellFace& face : cell)
    {
        const std::vector<glm::vec3>& poly = face.polygon;

        // A face lying on the plane: facing out of the kept half it already
        // is the cut face, so it stays and no cap is made; facing into it,
        // the rest of the cell is on the far side and the face goes.
        bool onPlane = true;
        for (const glm::vec3& p : poly)
        {
            onPlane = onPlane && std::abs(glm::dot(p - planePoint, keepNormal)) <= tol.plane;
        }
        if (onPlane)
        {
            if (glm::dot(face.normal, keepNormal) < 0.0f)
            {
                kept.push_back(face);
                // Two cells that meet exactly on the mesh's surface: that
                // face is surface.
                kept.back().interior = face.interior && interiorCut;
                capExists = true;
            }
            continue;
        }

        std::vector<glm::vec3> clipped;
        clipped.reserve(poly.size() + 1);
        for (size_t i = 0; i < poly.size(); ++i)
        {
            const glm::vec3& a = poly[i];
            const glm::vec3& b = poly[(i + 1) % poly.size()];
            const float da = glm::dot(a - planePoint, keepNormal);
            const float db = glm::dot(b - planePoint, keepNormal);
            const bool aIn = da >= -tol.plane;
            const bool bIn = db >= -tol.plane;
            if (aIn)
            {
                clipped.push_back(a);
                if (da <= tol.plane)
                    capPoints.push_back(a);
            }
            if (aIn != bIn && std::abs(da) > tol.plane && std::abs(db) > tol.plane)
            {
                const glm::vec3 hit = a + (da / (da - db)) * (b - a);
                clipped.push_back(hit);
                capPoints.push_back(hit);
            }
        }

        // Drop repeated corners (a corner on the plane can come back as a hit).
        std::vector<glm::vec3> polygon;
        for (const glm::vec3& p : clipped)
        {
            if (polygon.empty() || glm::distance(polygon.back(), p) > tol.weld)
                polygon.push_back(p);
        }
        while (polygon.size() > 1 && glm::distance(polygon.front(), polygon.back()) <= tol.weld)
            polygon.pop_back();

        if (polygon.size() >= 3)
            kept.push_back({std::move(polygon), face.normal, face.interior});
    }

    // The cut face lies on the plane, facing out of the kept half.
    CellFace cap;
    cap.normal = -keepNormal;
    cap.interior = interiorCut;
    cap.polygon = orderPolygon(capPoints, cap.normal, tol.weld);
    if (!capExists && cap.polygon.size() >= 3)
        kept.push_back(std::move(cap));

    cell = std::move(kept);
}

/// Mesh triangle planes with outward normals, one per distinct plane. The
/// mesh is convex, so "outward" is away from its vertex centroid. Slivers give
/// no plane (see kSliverSine).
std::vector<std::pair<glm::vec3, glm::vec3>> meshFacePlanes(
    const std::vector<glm::vec3>& vertices,
    const std::vector<uint32_t>& indices,
    float planeTolerance)
{
    glm::vec3 center = Fracture::computeCentroid(vertices);
    std::vector<std::pair<glm::vec3, glm::vec3>> planes;  // (point, outward normal)
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        if (indices[i] >= vertices.size() || indices[i + 1] >= vertices.size()
            || indices[i + 2] >= vertices.size())
            continue;
        const glm::vec3& a = vertices[indices[i]];
        const glm::vec3& b = vertices[indices[i + 1]];
        const glm::vec3& c = vertices[indices[i + 2]];
        glm::vec3 normal = glm::cross(b - a, c - a);
        const float len = glm::length(normal);
        if (len <= kSliverSine * glm::length(b - a) * glm::length(c - a))
            continue;  // degenerate or sliver triangle
        normal /= len;
        if (glm::dot(normal, a - center) < 0.0f)
            normal = -normal;

        bool duplicate = false;
        for (const auto& [point, n] : planes)
        {
            if (glm::dot(n, normal) > 0.9999f && std::abs(glm::dot(a - point, n)) < planeTolerance)
            {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            planes.emplace_back(a, normal);
    }
    return planes;
}

} // namespace

FractureResult Fracture::fractureConvex(
    const std::vector<glm::vec3>& vertices,
    const std::vector<uint32_t>& indices,
    int fragmentCount,
    const glm::vec3& impactPoint,
    uint32_t seed)
{
    FractureResult result;

    if (vertices.empty() || indices.empty() || fragmentCount < 2)
    {
        result.success = false;
        return result;
    }

    // Compute bounding box
    AABB bounds;
    bounds.min = glm::vec3(std::numeric_limits<float>::max());
    bounds.max = glm::vec3(std::numeric_limits<float>::lowest());
    for (const auto& v : vertices)
    {
        bounds.min = glm::min(bounds.min, v);
        bounds.max = glm::max(bounds.max, v);
    }

    const Tolerances tol = tolerancesFor(vertices);
    const float diagonal = glm::length(bounds.max - bounds.min);

    // Generate Voronoi seed points. Seeds clamped onto the same point would
    // skip each other's bisector and overlap, so a repeated seed makes one cell.
    std::vector<glm::vec3> seeds;
    for (const glm::vec3& s : generateSeeds(bounds, fragmentCount, impactPoint, seed))
    {
        bool repeated = false;
        for (const glm::vec3& kept : seeds)
        {
            repeated = repeated || glm::distance(kept, s) < 1e-4f * diagonal;
        }
        if (!repeated)
        {
            seeds.push_back(s);
        }
    }

    if (static_cast<int>(seeds.size()) < 2)
    {
        result.success = false;
        return result;
    }

    const auto surfacePlanes = meshFacePlanes(vertices, indices, tol.plane);

    // Each Voronoi cell starts as the (slightly grown) bounding box, is cut
    // by the bisector plane between its seed and every other seed (interior
    // faces), then down to the mesh by its face planes (surface faces). The
    // few bisectors come first, so that most of the many face planes miss
    // what is left.
    for (size_t si = 0; si < seeds.size(); ++si)
    {
        const glm::vec3& cellSeed = seeds[si];
        const glm::vec3 grow(1e-3f * diagonal);
        Cell cell = makeBoxCell(bounds.min - grow, bounds.max + grow, tol.weld);

        for (size_t sj = 0; sj < seeds.size() && cell.size() >= 4; ++sj)
        {
            if (si == sj)
                continue;

            // Bisector plane: midpoint between seeds, keeping cellSeed's side
            glm::vec3 diff = cellSeed - seeds[sj];
            float diffLen = glm::length(diff);  // > 0: repeated seeds were dropped
            clipCell(cell, 0.5f * (cellSeed + seeds[sj]), diff / diffLen, true, tol);
        }

        for (const auto& [point, outward] : surfacePlanes)
        {
            if (cell.size() < 4)
                break;
            clipCell(cell, point, -outward, false, tol);
        }

        if (cell.size() < 4)
            continue;  // nothing (or a flat sliver) left of this cell

        FractureFragment fragment;
        for (const CellFace& face : cell)
        {
            triangulateFace(face.polygon, face.normal,
                            fragment.positions, fragment.normals,
                            fragment.uvs, fragment.indices,
                            face.interior, fragment.isInteriorFace);
        }

        fragment.volume = computeVolume(fragment.positions, fragment.indices);

        // Centre of mass: volume-weighted centroids of the tetrahedra the
        // triangles make with the origin.
        glm::vec3 weighted(0.0f);
        for (size_t t = 0; t + 2 < fragment.indices.size(); t += 3)
        {
            const glm::vec3& a = fragment.positions[fragment.indices[t]];
            const glm::vec3& b = fragment.positions[fragment.indices[t + 1]];
            const glm::vec3& c = fragment.positions[fragment.indices[t + 2]];
            weighted += glm::dot(a, glm::cross(b, c)) / 6.0f * (a + b + c) / 4.0f;
        }

        // Slivers below a fraction of the mesh's size are dropped.
        if (fragment.volume > 1e-5f * diagonal * diagonal * diagonal)
        {
            fragment.centroid = weighted / fragment.volume;
            result.fragments.push_back(std::move(fragment));
        }
    }

    result.success = !result.fragments.empty();
    return result;
}

std::vector<glm::vec3> Fracture::generateSeeds(
    const AABB& bounds,
    int count,
    const glm::vec3& impactBias,
    uint32_t seed)
{
    std::mt19937 rng(seed);
    std::vector<glm::vec3> seeds;
    seeds.reserve(static_cast<size_t>(count));

    glm::vec3 bMin = bounds.min;
    glm::vec3 bMax = bounds.max;
    glm::vec3 bSize = bMax - bMin;

    if (bSize.x < 0.001f || bSize.y < 0.001f || bSize.z < 0.001f)
        return seeds;

    std::uniform_real_distribution<float> dist(0.0f, 1.0f);

    // Bias distribution: 60% of seeds near impact, 40% uniform
    int biasedCount = count * 3 / 5;
    int uniformCount = count - biasedCount;

    // Clamp impact point to bounds
    glm::vec3 clampedImpact = glm::clamp(impactBias, bMin, bMax);

    // Biased seeds: Gaussian around impact point
    float sigma = glm::length(bSize) * 0.25f;
    std::normal_distribution<float> gaussDist(0.0f, sigma);

    for (int i = 0; i < biasedCount; ++i)
    {
        glm::vec3 offset(gaussDist(rng), gaussDist(rng), gaussDist(rng));
        glm::vec3 point = glm::clamp(clampedImpact + offset, bMin, bMax);
        seeds.push_back(point);
    }

    // Uniform seeds
    for (int i = 0; i < uniformCount; ++i)
    {
        glm::vec3 point(
            bMin.x + dist(rng) * bSize.x,
            bMin.y + dist(rng) * bSize.y,
            bMin.z + dist(rng) * bSize.z
        );
        seeds.push_back(point);
    }

    return seeds;
}

float Fracture::computeVolume(
    const std::vector<glm::vec3>& positions,
    const std::vector<uint32_t>& indices)
{
    float volume = 0.0f;

    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const glm::vec3& v0 = positions[indices[i]];
        const glm::vec3& v1 = positions[indices[i + 1]];
        const glm::vec3& v2 = positions[indices[i + 2]];

        // Divergence theorem: V = (1/6) * sum(dot(v0, cross(v1, v2)))
        volume += glm::dot(v0, glm::cross(v1, v2));
    }

    return volume / 6.0f;
}

bool Fracture::isConvex(
    const std::vector<glm::vec3>& vertices,
    const std::vector<uint32_t>& indices)
{
    if (vertices.empty())
        return true;

    glm::vec3 bMin = vertices[0];
    glm::vec3 bMax = vertices[0];
    for (const glm::vec3& v : vertices)
    {
        bMin = glm::min(bMin, v);
        bMax = glm::max(bMax, v);
    }
    // Relative to the mesh size, so float noise on a big mesh is not a dent
    // and a small mesh's dent is not lost in it.
    const float tolerance = 1e-4f * glm::length(bMax - bMin);

    for (const auto& [point, outward] : meshFacePlanes(vertices, indices, tolerancesFor(vertices).plane))
    {
        for (const glm::vec3& v : vertices)
        {
            if (glm::dot(v - point, outward) > tolerance)
                return false;
        }
    }
    return true;
}

glm::vec3 Fracture::computeCentroid(const std::vector<glm::vec3>& points)
{
    if (points.empty())
        return glm::vec3(0.0f);

    glm::vec3 sum(0.0f);
    for (const auto& p : points)
    {
        sum += p;
    }
    return sum / static_cast<float>(points.size());
}

void Fracture::triangulateFace(
    const std::vector<glm::vec3>& polygon,
    const glm::vec3& faceNormal,
    std::vector<glm::vec3>& outPositions,
    std::vector<glm::vec3>& outNormals,
    std::vector<glm::vec2>& outUvs,
    std::vector<uint32_t>& outIndices,
    bool isInterior,
    std::vector<bool>& outInterior)
{
    if (polygon.size() < 3)
        return;

    auto baseIdx = static_cast<uint32_t>(outPositions.size());

    // Add vertices
    for (const auto& p : polygon)
    {
        outPositions.push_back(p);
        outNormals.push_back(faceNormal);

        // Planar UV projection
        // Build a local 2D frame on the face
        glm::vec3 tangent;
        if (std::abs(faceNormal.y) < 0.9f)
            tangent = glm::normalize(glm::cross(faceNormal, glm::vec3(0, 1, 0)));
        else
            tangent = glm::normalize(glm::cross(faceNormal, glm::vec3(1, 0, 0)));
        glm::vec3 bitangent = glm::cross(faceNormal, tangent);

        outUvs.emplace_back(glm::dot(p, tangent), glm::dot(p, bitangent));
    }

    // Fan triangulation
    for (size_t i = 1; i + 1 < polygon.size(); ++i)
    {
        outIndices.push_back(baseIdx);
        outIndices.push_back(baseIdx + static_cast<uint32_t>(i));
        outIndices.push_back(baseIdx + static_cast<uint32_t>(i + 1));

        outInterior.push_back(isInterior);
        outInterior.push_back(isInterior);
        outInterior.push_back(isInterior);
    }
}

} // namespace Vestige
