// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file navigation_system.h
/// @brief Domain system for navmesh pathfinding and navigation.
#pragma once

#include "core/event_bus.h"
#include "core/i_system.h"
#include "navigation/nav_mesh_bake_job.h"
#include "navigation/nav_mesh_builder.h"
#include "navigation/nav_mesh_query.h"
#include "navigation/nav_mesh_config.h"

#include <string>

namespace Vestige
{

/// @brief Manages navigation mesh generation and pathfinding queries.
///
/// Owns the NavMeshBuilder (Recast) and NavMeshQuery (Detour) subsystems.
/// Navmesh is baked on demand from the editor (not at startup). It answers
/// path queries only: nothing moves an entity with a NavAgentComponent yet.
class NavigationSystem : public ISystem
{
public:
    NavigationSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void drawDebug() override;

    // -- Accessors --
    NavMeshBuilder& getBuilder() { return m_builder; }
    NavMeshQuery& getQuery() { return m_query; }

    // -- Editor-facing API --

    /// @brief Starts baking a navmesh from the meshes of @a scene on a worker.
    ///        Their geometry is read back here; update() installs the result.
    ///        The navmesh in use stays until then, and when the bake fails.
    ///        Leaving @a scene cancels the bake.
    /// @return False, starting nothing, while a bake runs or when the scene
    ///         has no geometry.
    bool startBakeNavMesh(Scene& scene, const NavMeshBuildConfig& config = {});

    /// @brief True while a bake runs that nobody has cancelled.
    bool isBakingNavMesh() const { return m_bakeJob.isBaking(); }

    /// @brief Steps the running bake has finished, of
    ///        NavMeshBuildProgress::STEP_COUNT.
    int bakeStepsDone() const { return m_bakeJob.stepsDone(); }

    /// @brief Drops the running bake; the navmesh in use stays.
    void cancelBakeNavMesh() { m_bakeJob.cancel(); }

    /// @brief True when the last startBakeNavMesh() gave no navmesh.
    bool hasBakeFailed() const { return m_bakeFailed; }

    /// @brief Bakes a navmesh from the meshes of @a scene and waits for it.
    ///        Cancels a bake that startBakeNavMesh() left running.
    /// @param scene The scene to bake from.
    /// @param config Build parameters (optional, uses defaults).
    /// @return True if bake succeeded.
    bool bakeNavMesh(Scene& scene, const NavMeshBuildConfig& config = {});

    /// @brief Whether a navmesh has been built.
    bool hasNavMesh() const { return m_builder.hasMesh(); }

    /// @brief Clears the baked navmesh.
    void clearNavMesh();

    // -- Runtime query API --

    /// @brief Finds a path between two world positions.
    std::vector<glm::vec3> findPath(const glm::vec3& start, const glm::vec3& end);

    /// @brief Finds the nearest point on the navmesh.
    glm::vec3 findNearestPoint(const glm::vec3& point);

private:
    static inline const std::string m_name = "Navigation";
    NavMeshBuilder m_builder;
    NavMeshQuery m_query;
    NavMeshBakeJob m_bakeJob;
    const Scene* m_bakeScene = nullptr;     ///< Only compared; it may be gone.
    const Scene* m_navMeshScene = nullptr;  ///< What the navmesh was baked from; only compared.
    bool m_bakeFailed = false;
    SubscriptionId m_sceneUnloadedSub = 0;
    Engine* m_engine = nullptr;

    /// @brief Installs a finished build of @a scene, points the query at it and
    ///        tells the engine.
    bool install(NavMeshBuildResult result, const Scene* scene);
};

} // namespace Vestige
