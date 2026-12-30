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

#include <algorithm>
#include <cstddef>
#include <iterator>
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

/// The same with a floor 3 m above part of it, and stairs of 0.3 m a step up to that.
/// The floor lies from x = -6 to 2, over the ground; the stairs lead up to it from x = 6.
inline NavMeshGeometry groundWithUpperFloor()
{
    NavMeshGeometry geometry = openGround();
    addBox(geometry, {-6.0f, 2.8f, -5.0f}, {2.0f, 3.0f, 5.0f});
    for (int i = 0; i < 10; ++i)
    {
        const float high = 6.0f - 0.4f * static_cast<float>(i);
        addBox(geometry, {high - 0.4f, 0.0f, 3.0f},
               {high, 0.3f * static_cast<float>(i + 1), 5.0f});
    }
    return geometry;
}

/// A rectangle of ground at height 0, its corners in whole metres.
struct GroundCell
{
    int lowX = 0;
    int lowZ = 0;
    int highX = 0;
    int highZ = 0;
};

/// A navmesh with one polygon for each cell. Each cell leads to the next one, with
/// which it must share a whole side, and to nothing else.
inline std::unique_ptr<dtNavMesh, NavMeshDeleter> makeChain(const std::vector<GroundCell>& cells)
{
    constexpr int VERTS_PER_POLY = 4;
    constexpr unsigned short NO_NEIGHBOUR = 0xffff;
    const auto asShort = [](std::size_t value) { return static_cast<unsigned short>(value); };
    dtNavMeshCreateParams params = {};
    std::vector<unsigned short> verts;
    std::vector<unsigned short> polys;
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        const GroundCell& cell = cells[i];
        const auto lowX = static_cast<unsigned short>(cell.lowX);
        const auto lowZ = static_cast<unsigned short>(cell.lowZ);
        const auto highX = static_cast<unsigned short>(cell.highX);
        const auto highZ = static_cast<unsigned short>(cell.highZ);
        verts.insert(verts.end(), {lowX, 0, lowZ, lowX, 0, highZ, highX, 0, highZ, highX, 0, lowZ});
        // What lies beyond the sides at low X, high Z, high X and low Z.
        unsigned short beyond[VERTS_PER_POLY] = {NO_NEIGHBOUR, NO_NEIGHBOUR, NO_NEIGHBOUR,
                                                 NO_NEIGHBOUR};
        const auto join = [&](std::size_t other)
        {
            const GroundCell& next = cells[other];
            const int side = next.highX == cell.lowX   ? 0
                             : next.lowZ == cell.highZ ? 1
                             : next.lowX == cell.highX ? 2
                                                       : 3;
            beyond[side] = asShort(other);
        };
        if (i > 0)
        {
            join(i - 1);
        }
        if (i + 1 < cells.size())
        {
            join(i + 1);
        }
        for (std::size_t corner = 0; corner < VERTS_PER_POLY; ++corner)
        {
            polys.push_back(asShort(VERTS_PER_POLY * i + corner));
        }
        polys.insert(polys.end(), std::begin(beyond), std::end(beyond));
        params.bmax[0] = std::max(params.bmax[0], static_cast<float>(cell.highX));
        params.bmax[2] = std::max(params.bmax[2], static_cast<float>(cell.highZ));
    }
    std::vector<unsigned char> areas(cells.size(), 0);
    std::vector<unsigned short> flags(cells.size(), 1);

    params.verts = verts.data();
    params.vertCount = static_cast<int>(verts.size() / 3);
    params.polys = polys.data();
    params.polyAreas = areas.data();
    params.polyFlags = flags.data();
    params.polyCount = static_cast<int>(cells.size());
    params.nvp = VERTS_PER_POLY;
    params.walkableHeight = 1.8f;
    params.walkableRadius = 0.4f;
    params.walkableClimb = 0.4f;
    params.bmax[1] = 1.0f;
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

/// A straight strip of @a length polygons, 1 m along X and 4 m wide.
inline std::unique_ptr<dtNavMesh, NavMeshDeleter> makeStrip(int length)
{
    std::vector<GroundCell> cells;
    for (int x = 0; x < length; ++x)
    {
        cells.push_back({x, 0, x + 1, 4});
    }
    return makeChain(cells);
}

/// A path 1 m wide that goes to and fro along X, in lanes with 1 m between them. A
/// polygon is 1 m x 1 m. It starts at the origin.
inline std::unique_ptr<dtNavMesh, NavMeshDeleter> makeSwitchback(int lanes, int laneLength)
{
    std::vector<GroundCell> cells;
    for (int lane = 0; lane < lanes; ++lane)
    {
        const int z = 2 * lane;
        for (int i = 0; i < laneLength; ++i)
        {
            const int x = lane % 2 == 0 ? i : laneLength - 1 - i;
            cells.push_back({x, z, x + 1, z + 1});
        }
        if (lane + 1 < lanes)
        {
            const int x = cells.back().lowX;
            cells.push_back({x, z + 1, x + 1, z + 2});
        }
    }
    return makeChain(cells);
}

} // namespace Vestige::Test
