// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_bake_job.cpp
/// @brief NavMeshBakeJob implementation.
#include "navigation/nav_mesh_bake_job.h"

#include "core/job_system.h"
#include "core/logger.h"

#include <atomic>
#include <exception>
#include <string>
#include <utility>

namespace Vestige
{

struct NavMeshBakeJob::State
{
    NavMeshBuildProgress progress;
    std::atomic<bool> finished{false};
    /// Written by the worker before `finished` is set; read after.
    NavMeshBuildResult result;
};

NavMeshBakeJob::~NavMeshBakeJob()
{
    cancel();
}

bool NavMeshBakeJob::isActive() const
{
    return m_state != nullptr
        && !(m_cancelled && m_state->finished.load(std::memory_order_acquire));
}

bool NavMeshBakeJob::start(NavMeshGeometry geometry, const NavMeshBuildConfig& config,
                           JobSystem& jobs, std::function<void(int)> onStep)
{
    if (isActive())
    {
        return false;
    }
    auto state = std::make_shared<State>();
    state->progress.onStep = std::move(onStep);
    m_state = state;
    m_cancelled = false;

    jobs.submitBackground([state, config, geometry = std::move(geometry)]()
    {
        try
        {
            state->result = buildNavMesh(geometry, config, &state->progress);
        }
        catch (const std::exception& e)
        {
            Logger::error(std::string("[NavMeshBuilder] bake failed: ") + e.what());
        }
        state->finished.store(true, std::memory_order_release);
    });
    return true;
}

int NavMeshBakeJob::stepsDone() const
{
    return m_state != nullptr ? m_state->progress.stepsDone.load() : 0;
}

std::optional<NavMeshBuildResult> NavMeshBakeJob::takeResult()
{
    if (m_state == nullptr || !m_state->finished.load(std::memory_order_acquire))
    {
        return std::nullopt;
    }
    std::optional<NavMeshBuildResult> result;
    if (!m_cancelled)
    {
        result = std::move(m_state->result);
    }
    m_state.reset();
    m_cancelled = false;
    return result;
}

void NavMeshBakeJob::cancel()
{
    if (m_state != nullptr)
    {
        m_state->progress.cancelRequested.store(true);
        m_cancelled = true;
    }
}

} // namespace Vestige
