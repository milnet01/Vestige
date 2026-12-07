// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_overlay_cache.h
/// @brief Keeps the navmesh overlay's edge list between frames.
#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Vestige
{

class NavMeshBuilder;

/// @brief The editor's navmesh overlay draws the same edges every frame. This
///        holds them and re-walks the navmesh only after a bake or a clear, or
///        when the overlay's lift changes (3D_E-1202).
class NavMeshOverlayCache
{
public:
    /// @brief The overlay's edge segments (pairs of points), current for
    ///        @a builder's navmesh lifted by @a yLift.
    const std::vector<glm::vec3>& segments(const NavMeshBuilder& builder, float yLift);

    /// @brief How many times the edges were rebuilt (for tests).
    int getRebuildCount() const { return m_rebuildCount; }

private:
    std::vector<glm::vec3> m_segments;
    std::uint64_t m_revision = 0;
    float m_yLift = 0.0f;
    bool m_valid = false;
    int m_rebuildCount = 0;
};

} // namespace Vestige
