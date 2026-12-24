// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_bake_job.h
/// @brief One navmesh bake run off the main thread.
#pragma once

#include "navigation/nav_mesh_builder.h"

#include <functional>
#include <memory>
#include <optional>

namespace Vestige
{

class JobSystem;

/// @brief Runs `buildNavMesh` as a `JobSystem::submitBackground` job, so the
///        editor stays responsive during a bake.
///
/// The worker reads a copy of the geometry and shares only a reference-counted
/// state block with this object. A cancelled job stops after its running step
/// and drops its result; it stays active, and `start` refuses, until its worker
/// has finished, so two bakes from one job never run at once. Destroying the
/// job never waits: it requests a cancel and detaches, and the worker finishes
/// on its own (`~JobSystem` waits for it). All members are main-thread-only.
class NavMeshBakeJob
{
public:
    NavMeshBakeJob() = default;
    ~NavMeshBakeJob();

    NavMeshBakeJob(const NavMeshBakeJob&) = delete;
    NavMeshBakeJob& operator=(const NavMeshBakeJob&) = delete;

    /// @brief Queues a bake of @a geometry. Returns false, starting nothing,
    ///        while an earlier job is active, cancelled or not.
    /// @param onStep Runs on the worker after each step.
    bool start(NavMeshGeometry geometry, const NavMeshBuildConfig& config, JobSystem& jobs,
               std::function<void(int)> onStep = {});

    /// @brief True from `start` until `takeResult` returns the result or, for
    ///        a cancelled job, until its worker has finished.
    bool isActive() const;

    /// @brief Steps finished, of NavMeshBuildProgress::STEP_COUNT.
    int stepsDone() const;

    /// @brief The finished job's result, once. Nothing while it runs, when
    ///        idle, and for a cancelled job (whose finish it also collects).
    std::optional<NavMeshBuildResult> takeResult();

    /// @brief Asks an active job to stop; its result is dropped.
    void cancel();

    /// @brief True while a job runs that nobody has cancelled.
    bool isBaking() const { return isActive() && !m_cancelled; }

private:
    struct State;
    std::shared_ptr<State> m_state;
    bool m_cancelled = false;  ///< `cancel` was called on the current job.
};

} // namespace Vestige
