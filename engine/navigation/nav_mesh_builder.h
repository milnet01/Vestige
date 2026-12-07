// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_builder.h
/// @brief Wraps Recast for navmesh generation from scene geometry.
#pragma once

#include "navigation/nav_mesh_config.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// Forward declarations for Detour types
class dtNavMesh;

namespace Vestige
{

class Scene;

/// @brief Initialises a single-tile @a navMesh from Detour tile @a data.
///
/// Detour owns @a data only once its tile is added. On success it frees the
/// data with the navmesh; on failure this function frees it, so the caller
/// never does either way.
/// @return True if the navmesh was initialised.
bool initNavMeshTakingData(dtNavMesh& navMesh, unsigned char* data, int dataSize);

/// @brief Generates a navigation mesh from scene triangle geometry using Recast.
///
/// Collects vertex/index data from all static mesh entities in a scene,
/// voxelizes the geometry, and builds a Detour-compatible navmesh.
/// This is an editor-time operation (not real-time).
class NavMeshBuilder
{
public:
    NavMeshBuilder();
    ~NavMeshBuilder();

    // Non-copyable
    NavMeshBuilder(const NavMeshBuilder&) = delete;
    NavMeshBuilder& operator=(const NavMeshBuilder&) = delete;

    /// @brief Builds a navmesh from all static geometry in the scene.
    /// @param scene The scene to extract geometry from.
    /// @param config Build parameters (cell size, agent dimensions, etc.).
    /// @return True if the navmesh was built successfully.
    bool buildFromScene(Scene& scene, const NavMeshBuildConfig& config = {});

    /// @brief Releases the built navmesh.
    void clear();

    /// @brief Whether a navmesh has been built.
    bool hasMesh() const { return m_navMesh != nullptr; }

    /// @brief Gets the built Detour navmesh (for query use).
    dtNavMesh* getNavMesh() { return m_navMesh; }
    const dtNavMesh* getNavMesh() const { return m_navMesh; }

    /// @brief Gets the number of polygons in the built navmesh.
    int getPolyCount() const { return m_polyCount; }

    /// @brief Gets the time taken for the last build in milliseconds.
    float getLastBuildTimeMs() const { return m_lastBuildTimeMs; }

    /// @brief Changes whenever the navmesh does (a build or a clear), so a
    ///        cache of anything derived from it knows when to rebuild.
    std::uint64_t getRevision() const { return m_revision; }

    /// @brief Appends polygon-edge line segments to the output buffer.
    /// Each consecutive pair of vec3s forms one edge segment (suitable for
    /// `GL_LINES` consumption). No-op if no navmesh is built. The optional
    /// @a yLift is added to each vertex's Y to lift edges off coincident
    /// ground geometry (avoids z-fighting with the floor in debug overlay).
    void extractPolygonEdges(std::vector<glm::vec3>& outSegments,
                              float yLift = 0.0f) const;

private:
    dtNavMesh* m_navMesh = nullptr;
    int m_polyCount = 0;
    float m_lastBuildTimeMs = 0.0f;
    std::uint64_t m_revision = 0;

    /// @brief Collects all triangle geometry from the scene.
    void collectSceneGeometry(Scene& scene,
                              std::vector<float>& vertices,
                              std::vector<int>& indices);
};

} // namespace Vestige
