// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file fracture_pieces.cpp
/// @brief Turns fracture cells into drawable pieces.
#include "physics/fracture_pieces.h"

#include "physics/fracture.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Vestige
{

namespace
{

/// Adds one float to an FNV-1a hash through its bit pattern, so the result is
/// the same with every standard library (std::hash<float> is not). +0 and -0
/// hash alike.
std::uint32_t hashFloatBits(std::uint32_t hash, float value)
{
    std::uint32_t bits = 0;
    if (value != 0.0f)
    {
        std::memcpy(&bits, &value, sizeof(bits));
    }
    for (int shift = 0; shift < 32; shift += 8)
    {
        hash ^= (bits >> shift) & 0xFFu;
        hash *= 16777619u;
    }
    return hash;
}

/// Leaves at most MAX_HULL_CORNERS corners: those that stick out furthest in
/// directions spread evenly over a sphere. A piece of a finely divided sphere
/// has hundreds, and the physics engine builds the hull in the frame of the
/// break.
void thinHull(std::vector<glm::vec3>& hull)
{
    if (hull.size() <= MAX_HULL_CORNERS)
    {
        return;
    }
    std::vector<std::size_t> chosen;
    chosen.reserve(MAX_HULL_CORNERS);
    const float goldenAngle = 3.14159265f * (3.0f - std::sqrt(5.0f));
    for (std::size_t i = 0; i < MAX_HULL_CORNERS; ++i)
    {
        // A Fibonacci spiral from pole to pole.
        const float step = static_cast<float>(i) + 0.5f;
        const float y = 1.0f - 2.0f * step / static_cast<float>(MAX_HULL_CORNERS);
        const float radius = std::sqrt(1.0f - y * y);
        const glm::vec3 direction(radius * std::cos(goldenAngle * step), y,
                                  radius * std::sin(goldenAngle * step));
        std::size_t furthest = 0;
        for (std::size_t c = 1; c < hull.size(); ++c)
        {
            if (glm::dot(hull[c], direction) > glm::dot(hull[furthest], direction))
            {
                furthest = c;
            }
        }
        chosen.push_back(furthest);
    }
    std::sort(chosen.begin(), chosen.end());
    chosen.erase(std::unique(chosen.begin(), chosen.end()), chosen.end());
    std::vector<glm::vec3> kept;
    kept.reserve(chosen.size());
    for (const std::size_t c : chosen)
    {
        kept.push_back(hull[c]);
    }
    hull = std::move(kept);
}

/// A source triangle, at the object's real size.
struct SurfaceTriangle
{
    const Vertex* corners[3];
    glm::vec3 a;
    glm::vec3 ab;
    glm::vec3 ac;
    glm::vec3 normal;
};

/// The weights of the triangle's corners at @p p (projected onto its plane).
/// They sum to 1; a negative one means outside.
glm::vec3 cornerWeights(const SurfaceTriangle& t, const glm::vec3& p)
{
    const glm::vec3 ap = p - t.a;
    const float bb = glm::dot(t.ab, t.ab);
    const float bc = glm::dot(t.ab, t.ac);
    const float cc = glm::dot(t.ac, t.ac);
    const float pb = glm::dot(ap, t.ab);
    const float pc = glm::dot(ap, t.ac);
    const float denominator = bb * cc - bc * bc;  // > 0: slivers were left out
    const float v = (cc * pb - bc * pc) / denominator;
    const float w = (bb * pc - bc * pb) / denominator;
    return {1.0f - v - w, v, w};
}

std::vector<SurfaceTriangle> surfaceTriangles(const FractureSource& source,
                                              const std::vector<glm::vec3>& positions)
{
    std::vector<SurfaceTriangle> triangles;
    triangles.reserve(source.indices.size() / 3);
    for (std::size_t i = 0; i + 2 < source.indices.size(); i += 3)
    {
        const std::uint32_t ia = source.indices[i];
        const std::uint32_t ib = source.indices[i + 1];
        const std::uint32_t ic = source.indices[i + 2];
        SurfaceTriangle t;
        t.a = positions[ia];
        t.ab = positions[ib] - t.a;
        t.ac = positions[ic] - t.a;
        const glm::vec3 normal = glm::cross(t.ab, t.ac);
        const float length = glm::length(normal);
        if (!(length > 1e-3f * glm::length(t.ab) * glm::length(t.ac)))
        {
            continue;  // a sliver has no usable plane
        }
        t.normal = normal / length;
        t.corners[0] = &source.vertices[ia];
        t.corners[1] = &source.vertices[ib];
        t.corners[2] = &source.vertices[ic];
        triangles.push_back(t);
    }
    return triangles;
}

/// The source triangle a face of the original surface was cut from: on the
/// same plane, and the one that holds (or comes nearest to holding) @p center.
const SurfaceTriangle* findSource(const std::vector<SurfaceTriangle>& triangles,
                                  const glm::vec3& center, const glm::vec3& normal,
                                  float planeTolerance)
{
    const SurfaceTriangle* best = nullptr;
    float bestInside = -std::numeric_limits<float>::max();
    for (const SurfaceTriangle& t : triangles)
    {
        // abs: a mirrored object's triangles face inward.
        if (std::abs(glm::dot(t.normal, normal)) < 0.999f
            || std::abs(glm::dot(center - t.a, t.normal)) > planeTolerance)
        {
            continue;
        }
        const glm::vec3 weights = cornerWeights(t, center);
        const float inside = std::min({weights.x, weights.y, weights.z});
        if (inside > bestInside)
        {
            bestInside = inside;
            best = &t;
        }
    }
    return best;
}

/// Gives @p vertex the texture coordinates, colour and smooth normal the
/// source triangle has at @p position.
void copySurface(const SurfaceTriangle& t, const glm::vec3& position,
                 const glm::mat3& normalMatrix, Vertex& vertex)
{
    const glm::vec3 w = cornerWeights(t, position);
    const Vertex& a = *t.corners[0];
    const Vertex& b = *t.corners[1];
    const Vertex& c = *t.corners[2];
    vertex.texCoord = w.x * a.texCoord + w.y * b.texCoord + w.z * c.texCoord;
    vertex.color = glm::max(w.x * a.color + w.y * b.color + w.z * c.color, glm::vec3(0.0f));
    const glm::vec3 smooth = normalMatrix * (w.x * a.normal + w.y * b.normal + w.z * c.normal);
    const float length = glm::length(smooth);
    // Keep the flat normal when the smooth one is unusable or faces away.
    if (length > 1e-6f && glm::dot(smooth, vertex.normal) > 0.0f)
    {
        vertex.normal = smooth / length;
    }
}

FracturePiece makePiece(const FractureFragment& cell, const FractureSource& source,
                        const std::vector<SurfaceTriangle>& triangles,
                        const glm::mat3& normalMatrix, float planeTolerance)
{
    FracturePiece piece;
    piece.centroid = cell.centroid;
    piece.volume = cell.volume;

    // Each face is a fan: its triangles share their first index, and its
    // corners are in a row from there.
    for (std::size_t first = 0; first < cell.indices.size();)
    {
        const std::uint32_t base = cell.indices[first];
        std::size_t end = first;
        std::uint32_t last = base;
        while (end < cell.indices.size() && cell.indices[end] == base)
        {
            last = cell.indices[end + 2];
            end += 3;
        }

        const bool inside = cell.isInteriorFace[first];
        const SurfaceTriangle* from = nullptr;
        if (!inside)
        {
            glm::vec3 center(0.0f);
            for (std::uint32_t i = base; i <= last; ++i)
            {
                center += cell.positions[i];
            }
            center /= static_cast<float>(last - base + 1);
            from = findSource(triangles, center, cell.normals[base], planeTolerance);
        }

        const bool toInside = inside && source.separateInside;
        std::vector<Vertex>& vertices = toInside ? piece.insideVertices : piece.vertices;
        std::vector<std::uint32_t>& indices = toInside ? piece.insideIndices : piece.indices;
        const auto offset = static_cast<std::uint32_t>(vertices.size());
        for (std::uint32_t i = base; i <= last; ++i)
        {
            Vertex vertex{};
            vertex.position = cell.positions[i] - cell.centroid;
            vertex.normal = cell.normals[i];
            vertex.color = glm::vec3(1.0f);
            vertex.texCoord = cell.uvs[i];
            if (from != nullptr)
            {
                copySurface(*from, cell.positions[i], normalMatrix, vertex);
            }
            vertices.push_back(vertex);

            // The same corner is reached from each of its faces, a rounding
            // error apart.
            const bool seen = std::any_of(piece.hull.begin(), piece.hull.end(),
                [&](const glm::vec3& p)
                { return glm::distance(p, vertex.position) <= planeTolerance; });
            if (!seen)
            {
                piece.hull.push_back(vertex.position);
            }
        }
        for (std::size_t i = first; i < end; ++i)
        {
            indices.push_back(cell.indices[i] - base + offset);
        }
        first = end;
    }

    thinHull(piece.hull);
    calculateTangents(piece.vertices, piece.indices);
    calculateTangents(piece.insideVertices, piece.insideIndices);
    return piece;
}

} // namespace

std::uint32_t fractureSeed(const std::vector<glm::vec3>& positions)
{
    std::uint32_t seed = 2166136261u;  // FNV-1a offset basis
    for (const glm::vec3& p : positions)
    {
        seed = hashFloatBits(seed, p.x);
        seed = hashFloatBits(seed, p.y);
        seed = hashFloatBits(seed, p.z);
    }
    return seed;
}

FracturePieces cutIntoPieces(const FractureSource& source)
{
    FracturePieces result;
    const auto fail = [&result](FractureStatus why)
    {
        result.status = why;
        return result;
    };

    const std::size_t vertexCount = source.vertices.size();
    if (vertexCount == 0 || source.indices.size() < 3
        || std::any_of(source.indices.begin(), source.indices.end(),
                       [vertexCount](std::uint32_t i) { return i >= vertexCount; }))
    {
        return fail(FractureStatus::NoMesh);
    }
    if (source.indices.size() / 3 > MAX_FRACTURE_TRIANGLES)
    {
        return fail(FractureStatus::TooManyTriangles);
    }

    std::vector<glm::vec3> positions;
    positions.reserve(vertexCount);
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    for (const Vertex& v : source.vertices)
    {
        const glm::vec3 p = source.linear * v.position;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        {
            return fail(FractureStatus::NoMesh);
        }
        positions.push_back(p);
        low = glm::min(low, p);
        high = glm::max(high, p);
    }

    // Cut about the middle of the mesh and move the pieces back at the end:
    // volumes and centres of mass are summed from the origin, and far from it
    // single precision loses them.
    const glm::vec3 center = 0.5f * (low + high);
    for (glm::vec3& p : positions)
    {
        p -= center;
    }

    // Flat meshes pass the convexity test, so ask for thickness first.
    const glm::vec3 size = high - low;
    const float diagonal = glm::length(size);
    if (!(std::min({size.x, size.y, size.z}) > 1e-3f * diagonal))
    {
        return fail(FractureStatus::TooThin);
    }
    if (!Fracture::isConvex(positions, source.indices))
    {
        return fail(FractureStatus::NotConvex);
    }

    const FractureResult cells = Fracture::fractureConvex(
        positions, source.indices, source.pieceCount, glm::vec3(0.0f), fractureSeed(positions));
    if (!cells.success || cells.fragments.size() < 2)
    {
        return fail(FractureStatus::TooThin);
    }

    // Thickness above keeps the matrix invertible.
    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(source.linear));
    const std::vector<SurfaceTriangle> triangles = surfaceTriangles(source, positions);
    result.pieces.reserve(cells.fragments.size());
    for (const FractureFragment& cell : cells.fragments)
    {
        result.pieces.push_back(
            makePiece(cell, source, triangles, normalMatrix, 1e-4f * diagonal));
        result.pieces.back().centroid += center;
    }
    result.status = FractureStatus::Ready;
    return result;
}

} // namespace Vestige
