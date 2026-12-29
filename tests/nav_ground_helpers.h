// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_ground_helpers.h
/// @brief Ground to walk on, for navmesh tests that need no scene and no GL.
#pragma once

#include "navigation/nav_crowd.h"
#include "navigation/nav_mesh_builder.h"

#include <DetourNavMesh.h>
#include <glm/glm.hpp>

#include <utility>

namespace Vestige::Test
{

/// Adds a box from @a low to @a high; a floor is one whose top is walked on.
inline void addBox(NavMeshGeometry& geometry, const glm::vec3& low, const glm::vec3& high)
{
    if (geometry.meshes.empty())
    {
        NavMeshGeometry::MeshData cube;
        for (int i = 0; i < 8; ++i)
        {
            cube.positions.emplace_back(i & 1 ? 1.0f : 0.0f, i & 2 ? 1.0f : 0.0f,
                                        i & 4 ? 1.0f : 0.0f);
        }
        cube.indices = {2, 6, 7, 2, 7, 3,   // up
                        0, 1, 5, 0, 5, 4,   // down
                        0, 2, 3, 0, 3, 1,   4, 5, 7, 4, 7, 6,
                        0, 4, 6, 0, 6, 2,   1, 3, 7, 1, 7, 5};
        geometry.meshes.push_back(std::move(cube));
    }
    glm::mat4 world(1.0f);
    world[0].x = high.x - low.x;
    world[1].y = high.y - low.y;
    world[2].z = high.z - low.z;
    world[3] = glm::vec4(low, 1.0f);
    geometry.instances.push_back({0, world});
}

inline NavMeshBuildConfig streetConfig()
{
    NavMeshBuildConfig config;
    config.cellSize = 0.1f;
    config.cellHeight = 0.1f;
    config.agentRadius = NavWalkerBody{}.radius;
    return config;
}

/// Flat ground 20 m x 20 m about the origin.
inline NavMeshGeometry openGround()
{
    NavMeshGeometry geometry;
    addBox(geometry, {-10.0f, -0.5f, -10.0f}, {10.0f, 0.0f, 10.0f});
    return geometry;
}

/// The same with a wall along x = 0 and a gap in the middle of it.
inline NavMeshGeometry groundWithDoorway(float width)
{
    NavMeshGeometry geometry = openGround();
    addBox(geometry, {-0.15f, 0.0f, -10.0f}, {0.15f, 3.0f, -0.5f * width});
    addBox(geometry, {-0.15f, 0.0f, 0.5f * width}, {0.15f, 3.0f, 10.0f});
    return geometry;
}

} // namespace Vestige::Test
