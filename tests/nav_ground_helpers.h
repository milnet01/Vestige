// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_ground_helpers.h
/// @brief Ground to walk on, for navmesh tests that need no scene and no GL.
#pragma once

#include "navigation/nav_crowd.h"
#include "navigation/nav_mesh_builder.h"

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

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

/// A straight strip of @a length square polygons, 1 m along X and 4 m wide.
inline std::unique_ptr<dtNavMesh, NavMeshDeleter> makeStrip(int length)
{
    constexpr int VERTS_PER_POLY = 4;
    constexpr unsigned short NO_NEIGHBOUR = 0xffff;
    std::vector<unsigned short> verts;
    for (int x = 0; x <= length; ++x)
    {
        const auto column = static_cast<unsigned short>(x);
        verts.insert(verts.end(), {column, 0, 0, column, 0, 4});
    }
    std::vector<unsigned short> polys;
    for (int i = 0; i < length; ++i)
    {
        const auto first = static_cast<unsigned short>(2 * i);
        const auto at = [first](int offset) { return static_cast<unsigned short>(first + offset); };
        const auto before = i > 0 ? static_cast<unsigned short>(i - 1) : NO_NEIGHBOUR;
        const auto after = i + 1 < length ? static_cast<unsigned short>(i + 1) : NO_NEIGHBOUR;
        polys.insert(polys.end(), {at(0), at(1), at(3), at(2),
                                   before, NO_NEIGHBOUR, after, NO_NEIGHBOUR});
    }
    std::vector<unsigned char> areas(static_cast<size_t>(length), 0);
    std::vector<unsigned short> flags(static_cast<size_t>(length), 1);

    dtNavMeshCreateParams params = {};
    params.verts = verts.data();
    params.vertCount = static_cast<int>(verts.size() / 3);
    params.polys = polys.data();
    params.polyAreas = areas.data();
    params.polyFlags = flags.data();
    params.polyCount = length;
    params.nvp = VERTS_PER_POLY;
    params.walkableHeight = 1.8f;
    params.walkableRadius = 0.4f;
    params.walkableClimb = 0.4f;
    params.bmax[0] = static_cast<float>(length);
    params.bmax[1] = 1.0f;
    params.bmax[2] = 4.0f;
    params.cs = 1.0f;
    params.ch = 1.0f;
    params.buildBvTree = true;

    unsigned char* data = nullptr;
    int size = 0;
    std::unique_ptr<dtNavMesh, NavMeshDeleter> mesh(dtAllocNavMesh());
    if (!dtCreateNavMeshData(&params, &data, &size) || !initNavMeshTakingData(*mesh, data, size))
    {
        return nullptr;
    }
    return mesh;
}

} // namespace Vestige::Test
