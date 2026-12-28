// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file triangle_weld.h
/// @brief Finds the vertices that the triangles of a collision mesh share.
#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Triangles as three vertex numbers each.
struct WeldedTriangles
{
    std::vector<glm::vec3> vertices;
    std::vector<std::array<std::uint32_t, 3>> triangles;
};

/// @brief Gives triangles that meet the same vertex numbers where they meet.
///
/// Jolt looks for the edges two triangles share by vertex number, and things
/// sliding over a floor catch on one it takes for an outer edge. That is every
/// edge which one triangle has, or more than two.
///
/// A double-sided mesh has each triangle twice, the second one reversed. The
/// two sides get vertices of their own, or four triangles would share an edge.
/// @param indices Three for each triangle. One past the vertices stays as it is.
WeldedTriangles weldTriangles(const std::vector<glm::vec3>& vertices,
                              const std::vector<std::uint32_t>& indices);

} // namespace Vestige
