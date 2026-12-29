// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_builder.h
/// @brief Wraps Recast for navmesh generation from scene geometry.
#pragma once

#include "navigation/nav_mesh_config.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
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

/// @brief The meshes of a scene as a bake needs them: copies, so that a worker
///        can read them while the scene goes on.
struct NavMeshGeometry
{
    struct MeshData
    {
        std::vector<glm::vec3> positions;
        std::vector<std::uint32_t> indices;
    };
    struct Instance
    {
        std::size_t mesh = 0;  ///< Index into meshes.
        glm::mat4 world = glm::mat4(1.0f);
    };

    std::vector<MeshData> meshes;     ///< Each mesh once, however many entities show it.
    std::vector<Instance> instances;
};

/// @brief Reads the geometry of every entity with a mesh back from the GPU,
///        characters left out: they are walkers, not ground.
///        Main thread only; leaves the GL bindings as they were.
NavMeshGeometry collectNavMeshGeometry(Scene& scene);

/// @brief Frees a Detour navmesh.
struct NavMeshDeleter
{
    void operator()(dtNavMesh* navMesh) const;
};

/// @brief What a build made; a null navMesh when it failed or was cancelled.
struct NavMeshBuildResult
{
    std::unique_ptr<dtNavMesh, NavMeshDeleter> navMesh;
    int polyCount = 0;
    float buildTimeMs = 0.0f;
};

/// @brief Follows a build on another thread, and stops it.
struct NavMeshBuildProgress
{
    static constexpr int STEP_COUNT = 10;
    std::atomic<int> stepsDone{0};
    std::atomic<bool> cancelRequested{false};  ///< Obeyed after the running step.
    /// Called after each step, on the thread that builds.
    std::function<void(int stepsDone)> onStep;
};

/// @brief How large a bake may be. The defaults are what Recast can hold and a
///        memory limit; a test passes smaller ones to reach them cheaply.
struct NavMeshBuildLimits
{
    /// What Recast stores for a cell with one surface in it: a pointer and a
    /// span in the first grid, and an entry in the second.
    static constexpr size_t BYTES_PER_CELL = 28;

    /// Cells in the grid, empty ones included: 8 GiB with ground or a backdrop
    /// over every cell, under half of that when most are empty.
    size_t maxCells = (size_t{8} << 30) / BYTES_PER_CELL;
    /// Walkable surfaces in all cells together: Recast finds them by a 24-bit index.
    size_t maxWalkableSpans = size_t{1} << 24;
    /// How far, in cells, walkable ground may lie from the grid's low edge:
    /// polygon corners are 16-bit cell numbers.
    size_t maxWalkableCellsAcross = 65535;
};

/// @brief Builds a navmesh with Recast. Touches neither the scene nor GL, so
///        any thread may call it.
NavMeshBuildResult buildNavMesh(const NavMeshGeometry& geometry,
                                const NavMeshBuildConfig& config,
                                NavMeshBuildProgress* progress = nullptr,
                                const NavMeshBuildLimits& limits = {});

/// @brief Holds the navmesh of a scene, and bakes one on the calling thread.
///
/// This is an editor-time operation (not real-time). NavMeshBakeJob bakes on
/// a worker instead.
class NavMeshBuilder
{
public:
    NavMeshBuilder();
    ~NavMeshBuilder();

    // Non-copyable
    NavMeshBuilder(const NavMeshBuilder&) = delete;
    NavMeshBuilder& operator=(const NavMeshBuilder&) = delete;

    /// @brief Builds a navmesh from the geometry of the scene's meshes. The one
    ///        built before stays when this fails.
    /// @param scene The scene to extract geometry from.
    /// @param config Build parameters (cell size, agent dimensions, etc.).
    /// @return True if the navmesh was built successfully.
    bool buildFromScene(Scene& scene, const NavMeshBuildConfig& config = {});

    /// @brief Takes over a finished build. The navmesh held before stays when
    ///        @a result has none.
    /// @return True if @a result had a navmesh.
    bool install(NavMeshBuildResult result);

    /// @brief Releases the built navmesh.
    void clear();

    /// @brief Whether a navmesh has been built.
    bool hasMesh() const { return m_navMesh != nullptr; }

    /// @brief Gets the built Detour navmesh (for query use).
    dtNavMesh* getNavMesh() { return m_navMesh.get(); }
    const dtNavMesh* getNavMesh() const { return m_navMesh.get(); }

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
    std::unique_ptr<dtNavMesh, NavMeshDeleter> m_navMesh;
    int m_polyCount = 0;
    float m_lastBuildTimeMs = 0.0f;
    std::uint64_t m_revision = 0;
};

} // namespace Vestige
