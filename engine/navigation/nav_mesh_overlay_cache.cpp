// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_overlay_cache.cpp
/// @brief NavMeshOverlayCache implementation.
#include "navigation/nav_mesh_overlay_cache.h"

#include "navigation/nav_mesh_builder.h"

namespace Vestige
{

const std::vector<glm::vec3>& NavMeshOverlayCache::segments(const NavMeshBuilder& builder,
                                                            float yLift)
{
    if (!m_valid || m_revision != builder.getRevision() || m_yLift != yLift)
    {
        m_segments.clear();  // keeps its capacity
        builder.extractPolygonEdges(m_segments, yLift);
        m_revision = builder.getRevision();
        m_yLift = yLift;
        m_valid = true;
        ++m_rebuildCount;
    }
    return m_segments;
}

} // namespace Vestige
