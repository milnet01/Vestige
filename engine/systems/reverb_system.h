// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file reverb_system.h
/// @brief AX2 R3 — drives the engine's reverb slots from scene reverb zones.
#pragma once

#include "audio/acoustic_bake_job.h"
#include "audio/acoustics_stale_tracker.h"
#include "audio/audio_reverb.h"
#include "core/i_system.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class Engine;
class AudioEngine;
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
    float         wetGain = 0.30f;  ///< How loud the room's reverb is [0, 1].
};

/// @brief Reads `<scene-dir>/<scene-stem>_acoustics/acoustics_index.json` and
///        returns its probes with IR paths resolved against the sidecar dir.
///
/// Pure file read — no engine or physics state. Returns empty when
/// `sceneSourcePath` is empty, no sidecar exists, or the index is malformed. An
/// index `ir` entry containing a path separator is rejected (it must be a bare
/// filename inside the sidecar dir, so a hand-edited index cannot escape it).
/// A bake of an earlier version, which names no wet gain, loads with an authored
/// zone's default one and a warning that it should be baked again.
std::vector<LoadedAcousticProbe> loadAcousticsIndex(const std::string& sceneSourcePath);

/// @brief Selects the winning `ReverbZoneComponent` each frame and drives the
///        engine's reverb slots from it.
///
/// Mirrors `AudioOcclusionSystem`'s shape: `UpdatePhase::PostCamera`, registered
/// **before** `AudioSystem` so the stable-sort runs it first — it reads the
/// settled listener (camera already stepped), picks the highest-weighted zone,
/// pushes the blended parametric character (or turns to the slot that holds the
/// room's IR), slews the slots' wet gains, and writes each spatial source's
/// `reverbSend`, all of which `AudioSystem`'s compose loop consumes the same
/// frame.
///
/// The IRs of the nearest rooms are prepared in slots of their own before they
/// are needed, one per frame from the moment the scene loads: walking through a
/// doorway then changes gains only.
///
/// A scene with sources but neither authored reverb zones nor baked acoustic
/// probes (B4) stays dry: `update()` finds no zone, so the slots slew to 0 and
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

    /// @brief Name of the zone entity the listener hears the reverb of,
    ///        or empty when the listener is dry / reverb is disabled.
    const std::string& winningZoneName() const { return m_winningZoneName; }

    /// @brief The slewed wet gain [0, 1] of the room the listener is in, or was
    ///        in last (0 = dry).
    float currentWetGain() const;

    /// @brief The engine reverb slot that room plays from; -1 before the first.
    int currentSlot() const { return m_currentSlot; }

    /// @brief The loaded bake's probe at @a position, or null when the bake has
    ///        none there. By place, as an entity's id is new on each scene load.
    const LoadedAcousticProbe* bakedProbeAt(const glm::vec3& position) const;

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
    /// @brief Readies one more of the IRs the scene needs, if any is left.
    void prepareIrs();

    /// @brief A room with an IR, for prepareNearestRooms.
    struct IrRoom
    {
        const std::string* irPath = nullptr;
        float distance = 0.0f;  ///< Listener to its edge (m); negative inside.
        bool  winner = false;   ///< The room the listener hears.
    };

    /// @brief Gives the winner and the nearest rooms of m_irRooms an IR slot
    ///        each, and empties the silent slots of the others. Loads and
    ///        prepares at most one IR. Sorts m_irRooms, most needed first.
    /// @return Whether it prepared one.
    bool prepareNearestRooms();

    /// @brief The slot that holds the IR at @a irPath, or -1.
    int slotHolding(const std::string& irPath) const;

    /// @brief Turns to the slot that holds the IR at `irPath`, or when none
    ///        does (empty, or its file does not load) to the presets' with
    ///        `preset`. With no preset either, the last room fades out. Slews
    ///        that slot's wet gain towards `targetWetGain` (held to the
    ///        accessibility ceiling) and the others' to 0, then chooses the
    ///        slots that sounds feed: this one, and the one fading out or next
    ///        along the way.
    void playRoom(float targetWetGain, const std::string& irPath,
                  const ReverbParams* preset, float deltaTime);

    /// @brief Sets every spatial AudioSourceComponent's reverbSend by whether
    ///        it is inside m_regions, and hands those to the engine for the
    ///        sounds it places itself.
    void sendSoundsToReverb(Scene& scene);

    /// @brief Lists the IRs to pool ahead of the listener: the baked probes',
    ///        then the authored zones'.
    void listIrsToPreload(Scene& scene);

    /// @brief Pools the next listed IR.
    void preloadNextIr();

    /// @brief Plays the IR of the baked probe the listener is at when the active
    ///        scene has a bake, taking precedence over authored zones (§6.3).
    ///        Convolution-only (probes are IR, never parametric params); returns
    ///        false — deferring to the zone path — when reverb is off, the
    ///        backend is parametric, or the listener is in the room of no probe
    ///        whose IR loads.
    bool driveFromBakedProbes(const glm::vec3& listenerPos, float deltaTime, Scene& scene);

    static inline const std::string m_name = "Reverb";

    Engine* m_engine = nullptr;

    /// @brief Cached at init from AudioSystem — the slot the reverb lives on.
    ///        Null in test harnesses with no AudioSystem; then update no-ops.
    AudioEngine* m_audioEngine = nullptr;

    /// @brief What one of the engine's reverb slots holds.
    struct Slot
    {
        std::string irPath;     ///< Empty in the presets' slot and a free one.
        float wetGain = 0.0f;   ///< Slewed, so rooms fade rather than step (§5.2).
    };
    std::array<Slot, kReverbSlots> m_slots;
    int m_currentSlot = -1;  ///< See currentSlot().
    std::array<int, 2> m_sends{{-1, -1}};  ///< The slots that sounds feed; -1 for none.

    /// The winning room's IR is being read, or read and without a slot yet.
    bool m_winnersIrIsComing = false;
    std::string m_awaitedIr;       ///< The IR that `playRoom` last asked a slot for.
    float m_irReadSeconds = 0.0f;  ///< How long its file has been read since.

    // Kept between frames for their storage.
    std::vector<IrRoom> m_irRooms;
    std::vector<ReverbRegion> m_regions;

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

    /// @brief Probe positions and reaches, parallel to `m_bakedProbes`, for
    ///        `acousticProbeIndexAt`.
    std::vector<glm::vec3> m_bakedProbePositions;
    std::vector<float> m_bakedProbeRadii;
};

} // namespace Vestige
