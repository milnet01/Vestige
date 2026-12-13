// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustic_bake_job.cpp
/// @brief One acoustic bake, or up-to-date check, run off the main thread.

#include "audio/acoustic_bake_job.h"

#include "audio/acoustic_baker.h"
#include "core/job_system.h"
#include "core/logger.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <utility>

namespace Vestige
{

struct AcousticBakeJob::State
{
    AcousticBakeProgress progress;
    std::atomic<bool> finished{ false };
    /// Written by the worker before `finished` is set; read after.
    std::shared_ptr<const AcousticBakeResult> result;
};

AcousticBakeJob::~AcousticBakeJob()
{
    // Detach without waiting: the worker keeps its own reference to the state.
    if (m_state != nullptr)
    {
        m_state->progress.cancelRequested.store(true);
    }
}

bool AcousticBakeJob::isActive() const
{
    return m_state != nullptr &&
           !(m_cancelled && m_state->finished.load(std::memory_order_acquire));
}

void AcousticBakeJob::reapCancelled()
{
    if (m_state != nullptr && m_cancelled && m_state->finished.load(std::memory_order_acquire))
    {
        m_state.reset();
        m_cancelled = false;
    }
}

bool AcousticBakeJob::start(Scene& scene, PhysicsWorld& world, JobSystem& jobs,
                            const std::string& outputDir, const BakeParams& params,
                            bool checkOnly, std::function<void(int)> onProbeBaked)
{
    reapCancelled();
    if (m_state != nullptr)
    {
        return false;
    }

    const auto start = std::chrono::steady_clock::now();
    AcousticBakeInputs inputs = gatherBakeInputs(scene, world);
    auto state = std::make_shared<State>();
    state->progress.probesTotal.store(static_cast<int>(inputs.probes.size()));
    state->progress.onProbeBaked = std::move(onProbeBaked);
    m_state = state;
    m_outputDir = outputDir;

    jobs.submitBackground(
        [state, inputs = std::move(inputs), params, outputDir, checkOnly]()
        {
            std::shared_ptr<const AcousticBakeResult> result;
            try
            {
                result = std::make_shared<const AcousticBakeResult>(
                    bakeInputsAndWrite(inputs, params, outputDir, &state->progress, checkOnly));
            }
            catch (const std::exception& e)
            {
                Logger::error(std::string("[AcousticBaker] bake failed: ") + e.what());
            }
            catch (...)
            {
                Logger::error("[AcousticBaker] bake failed with an unknown error");
            }
            if (result == nullptr)
            {
                result = std::make_shared<const AcousticBakeResult>();
            }
            state->result = std::move(result);
            state->finished.store(true, std::memory_order_release);
        });

    Logger::info(std::string("[AcousticBaker] ") + (checkOnly ? "up-to-date check" : "bake") +
                 " queued after " +
                 std::to_string(std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - start).count()) +
                 " ms on the main thread");
    return true;
}

int AcousticBakeJob::probesDone() const
{
    return m_state != nullptr ? m_state->progress.probesDone.load() : 0;
}

int AcousticBakeJob::probesTotal() const
{
    return m_state != nullptr ? m_state->progress.probesTotal.load() : 0;
}

std::shared_ptr<const AcousticBakeResult> AcousticBakeJob::takeResult()
{
    if (m_state == nullptr || !m_state->finished.load(std::memory_order_acquire))
    {
        return nullptr;
    }
    std::shared_ptr<const AcousticBakeResult> result = std::move(m_state->result);
    m_state.reset();
    const bool wasCancelled = m_cancelled;
    m_cancelled = false;
    return wasCancelled ? nullptr : result;
}

void AcousticBakeJob::cancel()
{
    if (m_state != nullptr)
    {
        m_state->progress.cancelRequested.store(true);
        m_cancelled = true;
    }
}

} // namespace Vestige
