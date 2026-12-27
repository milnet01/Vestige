// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file reverb_system.h
/// @brief AX2 R3 — drives the engine reverb aux slot from scene reverb zones.
#pragma once

#include "audio/acoustic_bake_job.h"
#include "audio/acoustics_stale_tracker.h"
#include "core/i_system.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class Engine;
class AudioEngine;
struct ReverbParams;
class Scene;
struct AcousticBakeResult;  // engine/audio/acoustic_baker.h (B5 bake driver).

/// @brief Directory a scene's acoustic sidecar lives in:
///        `<scene-dir>/<scene-stem>_acoustics/`. The single source of truth for
///        where a bake **writes** (B5) and where the runtime **reads** (B4) — the
///        two must never diverge. Empty when `sceneSourcePath` is empty (an
///        in-memory scene has nowhere to put a sidecar).
std::string acousticsSidecarDir(const std::string& sceneSourcePath);

/// @brief One probe as loaded from a scene's baked `acoustics_index.json` (B4),
///        with its IR path resolved against the sidecar directory.
struct LoadedAcousticProbe
{
    glm::vec3     position{ 0.0f };
    float         influenceRadius = 0.0f;
    std::string   irPath;  ///< Full path to the probe's IR .wav (sidecar dir + filename).
    std::uint32_t id = 0;  ///< Source probe id (for the Debug read-out label).
};

/// @brief Reads `<scene-dir>/<scene-stem>_acoustics/acoustics_index.json` and
///        returns its probes with IR paths resolved against the sidecar dir.
///
/// Pure file read — no engine or physics state. Returns empty when
/// `sceneSourcePath` is empty, no sidecar exists, or the index is malformed. An
/// index `ir` entry containing a path separator is rejected (it must be a bare
/// filename inside the sidecar dir, so a hand-edited index cannot escape it).
std::vector<LoadedAcousticProbe> loadAcousticsIndex(const std::string& sceneSourcePath);

/// @brief Selects the winning `ReverbZoneComponent` each frame and drives the
///        engine's single reverb aux slot from it.
///
/// Mirrors `AudioOcclusionSystem`'s shape: `UpdatePhase::PostCamera`, registered
/// **before** `AudioSystem` so the stable-sort runs it first — it reads the
/// settled listener (camera already stepped), picks the highest-weighted zone,
/// pushes the blended parametric character (or swaps the convolution IR), slews
/// the slot wet gain, and writes each spatial source's `reverbSend`, all of
/// which `AudioSystem`'s compose loop consumes the same frame.
///
/// A scene with sources but neither authored reverb zones nor baked acoustic
/// probes (B4) stays dry: `update()` finds no zone, so the slot slews to 0 and
/// no source gets a send. That is the intended no-reverb path.
///
/// Design of record: docs/phases/phase_10_audio_reverb_design.md § 5.
class ReverbSystem : public ISystem
{
public:
    ReverbSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief Asks for the scene's reverb IRs to be pooled again: a scene
    ///        reloaded in place may name other files.
    void onSceneLoad(Scene& scene) override;

    /// @brief PostCamera — same phase as AudioSystem, registered before it.
    UpdatePhase getUpdatePhase() const override { return UpdatePhase::PostCamera; }

    // -- Debug read-outs (AX2 R4 audio-panel Debug tab) --

    /// @brief Name of the zone entity currently driving the slot this frame,
    ///        or empty when the listener is dry / reverb is disabled.
    const std::string& winningZoneName() const { return m_winningZoneName; }

    /// @brief The current slewed slot wet gain [0, 1] (0 = dry).
    float currentWetGain() const { return m_slotWetGain; }

    /// @brief Forces a baked-probe reload on the next `update`. Called after a
    ///        re-bake so the runtime picks up fresh IRs without a scene reload
    ///        (AX3 B5 editor "Bake Acoustics" button).
    void invalidateBakedProbes() { m_bakedScene = nullptr; }

    /// @brief B5 — bakes `scene`'s acoustics into its sidecar dir and forces a
    ///        runtime reload. Walks the scene's static physics bodies +
    ///        `AcousticProbeComponent`s, runs the offline image-source baker
    ///        (`bakeScene`, MT2-parallel across probes) via the engine's
    ///        `PhysicsWorld` + `JobSystem`, then `invalidateBakedProbes()`.
    ///
    /// Returns `AcousticBakeResult{ok=false}` (nothing written) when the system
    /// is uninitialised, the scene has no on-disk path (save it first — an
    /// in-memory scene has nowhere to write the sidecar), or a background bake
    /// is running. Synchronous, all on the calling thread: the
    /// `--bake-acoustics` CLI calls it. The editor button calls
    /// `startBakeAcoustics` instead.
    AcousticBakeResult bakeAcoustics(Scene& scene);

    /// @brief The editor "Bake Acoustics" button: the same bake as
    ///        `bakeAcoustics`, with only the scene walk and the Jolt geometry
    ///        reads on this (main) thread and the rest on a background job
    ///        (`AcousticBakeJob`). Returns false, starting nothing, when the
    ///        system is uninitialised, the scene is unsaved, or a bake is
    ///        already running. The result arrives through `pollAcousticsJobs`.
    bool startBakeAcoustics(Scene& scene);

    /// @brief True while a background bake runs.
    bool isBakingAcoustics() const { return m_bakeJob.isActive(); }
    int bakeProbesDone() const { return m_bakeJob.probesDone(); }
    int bakeProbesTotal() const { return m_bakeJob.probesTotal(); }

    /// @brief The last background bake's result; null before one has ended.
    const AcousticBakeResult* lastBakeResult() const { return m_lastBakeResult.get(); }

    /// @brief True when the loaded bake no longer matches the active scene —
    ///        its static geometry, probes or bake settings changed since. Set
    ///        by a background up-to-date check owed when the bake loads, which
    ///        runs only in the editor's edit mode, once no bake is running.
    bool bakedAcousticsStale() const { return m_staleTracker.isStale(); }

    /// @brief Collects finished background bakes and checks. Called from
    ///        `update`; the editor panel calls it too, so a result shows up
    ///        even while systems are not updating. Idempotent.
    void pollAcousticsJobs();

private:
    /// @brief Slews the wet gain towards `targetWetGain` (held to the
    ///        accessibility ceiling) and sends it to the slot. When `irPath`
    ///        names an IR that is not attached, attaches it first. When there is
    ///        no IR to play (empty, or its file does not load), plays `preset`
    ///        instead; null keeps what the slot has. A change from or to an IR
    ///        drops the wet gain to 0, for the slew to bring back over the next
    ///        frames: a click-free swap without a second slot (§5.2 step 3).
    void driveSlot(float targetWetGain, const std::string& irPath,
                   const ReverbParams* preset, float deltaTime);

    /// @brief Makes the slot play the IR at `irPath`. False when it does not
    ///        load.
    bool playIr(const std::string& irPath);

    /// @brief Lists the IRs to pool ahead of the listener: the baked probes',
    ///        or with no bake the authored zones'.
    void listIrsToPreload(Scene& scene);

    /// @brief Pools the next listed IR, one per frame.
    void preloadNextIr();

    /// @brief Drives the slot from the nearest baked probe's IR when the active
    ///        scene has a bake, taking precedence over authored zones (§6.3).
    ///        Convolution-only (probes are IR, never parametric params); returns
    ///        false — deferring to the zone path — when reverb is off, the
    ///        backend is parametric, or the scene has no baked probes.
    bool driveFromBakedProbes(const glm::vec3& listenerPos, float deltaTime, Scene& scene);

    static inline const std::string m_name = "Reverb";

    Engine* m_engine = nullptr;

    /// @brief Cached at init from AudioSystem — the slot the reverb lives on.
    ///        Null in test harnesses with no AudioSystem; then update no-ops.
    AudioEngine* m_audioEngine = nullptr;

    /// @brief Slewed slot wet gain, carried across frames so entering / leaving
    ///        a zone fades rather than steps (§5.2 step 5).
    float m_slotWetGain = 0.0f;

    /// @brief Path of the IR currently attached to the convolution slot, so a
    ///        winning-zone change triggers exactly one load + swap + wet dip.
    std::string m_attachedIrPath;

    /// @brief Name of the winning zone entity this frame (for the Debug tab).
    std::string m_winningZoneName;

    // -- AX3 B4: baked acoustic probes for the active scene --

    /// @brief Identity of the scene whose bake is currently loaded, so a scene
    ///        switch (or reload) re-reads the index. Compared, never dereferenced.
    Scene* m_bakedScene = nullptr;

    /// @brief Source path of `m_bakedScene`, so an in-place reload (same Scene
    ///        object, new file) also refreshes the bake.
    std::string m_bakedScenePath;

    // -- AX3 B5: background bake and the up-to-date check after a load --
    AcousticBakeJob m_bakeJob;
    AcousticBakeJob m_staleCheckJob;
    std::string m_staleCheckScenePath;  ///< Scene the running check is for.
    std::shared_ptr<const AcousticBakeResult> m_lastBakeResult;
    AcousticsStaleTracker m_staleTracker;

    /// @brief Starts the owed up-to-date check when the tracker allows it.
    void startOwedStaleCheck();

    /// @brief IRs still to pool, and the next one's index; at the end when done.
    std::vector<std::string> m_irsToPreload;
    std::size_t m_irPreloadNext = 0;

    /// @brief Set by onSceneLoad: list the IRs again at the next update.
    bool m_preloadListStale = true;

    /// @brief Probes loaded from the active scene's `acoustics_index.json`.
    std::vector<LoadedAcousticProbe> m_bakedProbes;

    /// @brief Probe positions, parallel to `m_bakedProbes`, for the nearest-probe
    ///        query (`nearestAcousticProbeIndex`).
    std::vector<glm::vec3> m_bakedProbePositions;
};

} // namespace Vestige
