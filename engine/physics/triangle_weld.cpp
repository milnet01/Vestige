// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file triangle_weld.cpp
/// @brief Finds the vertices that the triangles of a collision mesh share.
#include "physics/triangle_weld.h"
#include "utils/weld.h"

#include <algorithm>
#include <limits>
#include <numeric>

namespace Vestige
{

namespace
{

using Triangle = std::array<uint32_t, 3>;

constexpr uint32_t kNone = std::numeric_limits<uint32_t>::max();

/// The same triangle, named from its smallest vertex number on.
Triangle fromSmallest(Triangle triangle)
{
    std::rotate(triangle.begin(), std::min_element(triangle.begin(), triangle.end()),
                triangle.end());
    return triangle;
}

/// One side of a triangle, in the order the triangle runs through it.
struct Edge
{
    uint32_t from;
    uint32_t to;
    uint32_t triangle;
};

bool isBefore(const Edge& a, const Edge& b)
{
    return a.from != b.from ? a.from < b.from : a.to < b.to;
}

/// Sets of triangles that grow together.
class TriangleGroups
{
public:
    explicit TriangleGroups(size_t count)
        : m_parent(count)
    {
        std::iota(m_parent.begin(), m_parent.end(), uint32_t{0});
    }

    /// The triangle that stands for this one's group.
    uint32_t of(uint32_t triangle)
    {
        while (m_parent[triangle] != triangle)
        {
            m_parent[triangle] = m_parent[m_parent[triangle]];
            triangle = m_parent[triangle];
        }
        return triangle;
    }

    void join(uint32_t a, uint32_t b)
    {
        m_parent[of(a)] = of(b);
    }

private:
    std::vector<uint32_t> m_parent;
};

/// Joins each triangle to the one it continues into over each edge. Two that
/// face the same way run through their edge in opposite directions. A triangle's
/// own reversed copy does so too, but is the other side of the mesh; where two
/// others are left, neither is known to be the right one.
/// @param first For each triangle, the first one like it.
/// @param reversed For each triangle, its reversed copy, or kNone.
TriangleGroups groupByFacing(const std::vector<Triangle>& triangles,
                             const std::vector<uint32_t>& first,
                             const std::vector<uint32_t>& reversed)
{
    std::vector<Edge> edges;
    edges.reserve(triangles.size() * 3);
    for (uint32_t t = 0; t < triangles.size(); ++t)
    {
        const Triangle& corners = triangles[t];
        if (first[t] == t)
        {
            edges.push_back({corners[0], corners[1], t});
            edges.push_back({corners[1], corners[2], t});
            edges.push_back({corners[2], corners[0], t});
        }
    }
    std::sort(edges.begin(), edges.end(), isBefore);

    TriangleGroups groups(triangles.size());
    for (const Edge& edge : edges)
    {
        const Edge opposite{edge.to, edge.from, edge.triangle};
        uint32_t next = kNone;
        bool isOnlyOne = true;
        for (auto it = std::lower_bound(edges.begin(), edges.end(), opposite, isBefore);
             isOnlyOne && it != edges.end() && !isBefore(opposite, *it); ++it)
        {
            if (it->triangle != reversed[edge.triangle])
            {
                isOnlyOne = next == kNone;
                next = it->triangle;
            }
        }
        if (isOnlyOne && next != kNone)
        {
            groups.join(edge.triangle, next);
        }
    }
    return groups;
}

/// Gives the second side of a double-sided mesh vertices of its own.
void separateSides(WeldedTriangles& mesh)
{
    std::vector<Triangle>& triangles = mesh.triangles;
    const size_t count = triangles.size();
    // Each triangle, and then each one reversed.
    const std::vector<uint32_t> same = firstWithSameKey(count * 2, [&triangles, count](size_t i)
    {
        const Triangle& t = triangles[i % count];
        return fromSmallest(i < count ? t : Triangle{t[2], t[1], t[0]});
    });
    std::vector<uint32_t> reversed(count, kNone);
    bool isDoubleSided = false;
    for (size_t t = 0; t < count; ++t)
    {
        const uint32_t copy = same[count + t];
        // One that uses a vertex twice is its own reversed copy.
        if (copy < count && copy != same[t])
        {
            reversed[t] = copy;
            isDoubleSided = true;
        }
    }
    if (!isDoubleSided)
    {
        return;
    }

    enum class Side : std::uint8_t { UNKNOWN, FIRST, SECOND };
    TriangleGroups groups = groupByFacing(triangles, same, reversed);
    std::vector<Side> sides(count, Side::UNKNOWN);  // of the triangle that stands for a group
    for (uint32_t t = 0; t < count; ++t)
    {
        if (reversed[t] == kNone)
        {
            continue;
        }
        const uint32_t group = groups.of(same[t]);
        const uint32_t other = groups.of(reversed[t]);
        if (sides[group] == Side::UNKNOWN)
        {
            sides[group] = sides[other] == Side::FIRST ? Side::SECOND : Side::FIRST;
        }
        if (sides[other] == Side::UNKNOWN)
        {
            sides[other] = sides[group] == Side::FIRST ? Side::SECOND : Side::FIRST;
        }
    }

    std::vector<uint32_t> ownVertex(mesh.vertices.size(), kNone);
    for (uint32_t t = 0; t < count; ++t)
    {
        if (sides[groups.of(same[t])] != Side::SECOND)
        {
            continue;
        }
        for (uint32_t& corner : triangles[t])
        {
            if (corner >= ownVertex.size())
            {
                continue;
            }
            if (ownVertex[corner] == kNone)
            {
                ownVertex[corner] = static_cast<uint32_t>(mesh.vertices.size());
                const glm::vec3 place = mesh.vertices[corner];
                mesh.vertices.push_back(place);
            }
            corner = ownVertex[corner];
        }
    }
}

} // namespace

WeldedTriangles weldTriangles(const std::vector<glm::vec3>& vertices,
                              const std::vector<uint32_t>& indices)
{
    const std::vector<uint32_t> first = firstWithSameKey(vertices.size(), [&vertices](size_t v)
    {
        const glm::vec3 place = vertices[v] + 0.0f;
        return std::array<float, 3>{place.x, place.y, place.z};
    });
    const auto weld = [&first](uint32_t index)
    {
        return index < first.size() ? first[index] : index;
    };
    WeldedTriangles mesh;
    mesh.vertices = vertices;
    mesh.triangles.reserve(indices.size() / 3);
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        mesh.triangles.push_back({weld(indices[i]), weld(indices[i + 1]), weld(indices[i + 2])});
    }
    separateSides(mesh);
    return mesh;
}

} // namespace Vestige
