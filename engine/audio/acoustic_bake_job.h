// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustic_bake_job.h
/// @brief One acoustic bake, or up-to-date check, run off the main thread.
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace Vestige
{

class JobSystem;
class PhysicsWorld;
class Scene;
struct AcousticBakeResult;
struct BakeParams;

/// @brief Runs `bakeInputsAndWrite` as a `JobSystem::submitBackground` job so
///        the editor stays responsive during a bake.
///
/// `start` reads the scene and decodes the static Jolt geometry on the main
/// thread (`gatherBakeInputs`); the facet merge, probe bakes and file writes
/// then run on one worker from copies, touching no scene or engine state. The
/// worker shares only a reference-counted state block with this object.
///
/// `cancel` is best effort (see `bakeAndWrite`): the worker stops before its
/// next probe or just before the commit's rename, so the previous sidecar stays
/// as it was — but a cancel that arrives during the commit may still commit a
/// complete, consistent bake. A cancelled job stays active, and `start`
/// refuses, until its worker has really finished, so two bakes from one job
/// never run at once; its result is then dropped. Destroying the job never
/// waits: it requests a cancel and detaches, and the worker finishes on its
/// own (`~JobSystem` waits for it). All members are main-thread-only.
class AcousticBakeJob
{
public:
    AcousticBakeJob() = default;
    ~AcousticBakeJob();

    AcousticBakeJob(const AcousticBakeJob&) = delete;
    AcousticBakeJob& operator=(const AcousticBakeJob&) = delete;

    /// @brief Gathers the inputs and queues the bake. `checkOnly` writes
    ///        nothing and only answers whether the sidecar is up to date.
    ///        Returns false, starting nothing, while an earlier job is active,
    ///        cancelled or not.
    ///        `onProbeBaked` runs on the worker after each probe (see
    ///        `AcousticBakeProgress::onProbeBaked`).
    bool start(Scene& scene, PhysicsWorld& world, JobSystem& jobs,
               const std::string& outputDir, const BakeParams& params, bool checkOnly,
               std::function<void(int)> onProbeBaked = {});

    /// @brief True from `start` until `takeResult` returns the result or, for
    ///        a cancelled job, until its worker has finished.
    bool isActive() const;

    int probesDone() const;
    int probesTotal() const;

    /// @brief The finished job's result, once; null while it runs, when idle,
    ///        and for a cancelled job (whose finish it also collects).
    std::shared_ptr<const AcousticBakeResult> takeResult();

    /// @brief Asks an active job to stop (best effort); its result is dropped.
    ///        The job stays active until its worker finishes.
    void cancel();

    /// @brief Output folder of the last job started.
    const std::string& outputDir() const { return m_outputDir; }

private:
    /// Forgets a cancelled job whose worker has finished.
    void reapCancelled();

    struct State;
    std::shared_ptr<State> m_state;
    bool m_cancelled = false;  ///< `cancel` was called on the current job.
    std::string m_outputDir;
};

} // namespace Vestige
