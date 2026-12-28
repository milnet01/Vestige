// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_system.h
/// @brief Domain system for audio playback and spatial sound.
#pragma once

#include "core/i_system.h"
#include "audio/audio_engine.h"
#include "audio/audio_doppler.h"
#include "audio/audio_ducking.h"
#include "audio/audio_lod.h"
#include "audio/audio_source_mute_solo.h"
#include "audio/audio_source_tracker.h"
#include "core/event_bus.h"
#include "core/scene_playback_gate.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class AudioSourceComponent;

/// @brief Manages audio playback, spatial sound, and listener positioning.
///
/// Owns the AudioEngine subsystem that wraps OpenAL for 3D audio. Syncs
/// the listener to the camera each frame. Plays the sound an AudioPlayEvent
/// asks for. Fails gracefully if no audio hardware is available — the engine
/// continues without sound.
class AudioSystem : public ISystem
{
public:
    AudioSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    bool runsInRealTime() const override { return true; }

    /// @brief Queues the scene's sound clips for decoding as background work.
    void onSceneLoad(Scene& scene) override;

    /// @brief Stops the unloading scene's auto-played sounds and frees the
    ///        cached sound buffers nothing is playing any more.
    void onSceneUnload(Scene& scene) override;

    /// @brief Audio runs in the PostCamera phase so the listener-sync at
    ///        the top of `update()` reads the camera transform after the
    ///        camera has been stepped this frame (Phase 10.9 Slice 11 Sy1
    ///        — closes the W6 listener-after-camera dependency).
    UpdatePhase getUpdatePhase() const override { return UpdatePhase::PostCamera; }

    // -- Accessors --
    AudioEngine& getAudioEngine() { return m_audioEngine; }
    const AudioEngine& getAudioEngine() const { return m_audioEngine; }

    /// @brief Whether audio hardware is available.
    bool isAvailable() const { return m_audioEngine.isAvailable(); }

    /// @brief How far into its clip the entity's auto-played sound is, in
    ///        seconds; nullopt while it makes none.
    std::optional<float> playbackSeconds(std::uint32_t entityId) const;

    /// @brief What a scene source's own voice does this frame.
    enum class SceneVoice
    {
        Silent,    ///< None: idle, finished, waiting to retry, or edit mode.
        Starting,  ///< `update` tries to start it this frame.
        Playing,
    };
    SceneVoice sceneVoice(std::uint32_t entityId, const AudioSourceComponent& source) const;

    /// @brief AX13 — installs the side-chain duck routes (normally loaded
    ///        from `assets/audio/mix_graph.json` at init; also used by
    ///        gameplay/tests). Resets the per-route state.
    void setDuckingRoutes(std::vector<DuckingRoute> routes)
    {
        m_duckingRouter.setRoutes(std::move(routes));
    }

    /// @brief AX13 — read-only access to the router (tests / debug panel).
    const DuckingRouter& duckingRouter() const { return m_duckingRouter; }

    /// @brief Phase 10.9 P2 — read-only access to the per-entity
    ///        active-source map. Tests use this to verify the
    ///        auto-play + source-tracking pipeline without touching AL.
    const std::unordered_map<std::uint32_t, AudioSourceTracker::TrackedSource>&
    activeSources() const { return m_sourceTracker.active(); }

    /// @brief The auto-play bookkeeping behind `activeSources`. Tests seed it.
    AudioSourceTracker& sourceTracker() { return m_sourceTracker; }

    /// @brief Stops and forgets the auto-played sound of every entity
    ///        `isGone` names, and forgets playbacks that have ended.
    ///
    /// A looping sound never ends on its own, so an entity deleted
    /// mid-scene must have its sound stopped here (3D_E-0993). A source
    /// that eviction handed to another sound is left playing.
    void releaseSources(const std::function<bool(std::uint32_t)>& isGone);

    /// @brief `releaseSources` for every tracked entity that has left
    ///        @a scene or lost its `AudioSourceComponent`. `update` calls
    ///        it each frame.
    void releaseSourcesGoneFrom(Scene& scene);

    /// @brief Per-entity Mute and Solo, applied to each auto-played source's
    ///        output gain every frame. The Audio panel writes to it.
    AudioSourceMuteSolo& sourceMuteSolo() { return m_sourceMuteSolo; }
    const AudioSourceMuteSolo& sourceMuteSolo() const { return m_sourceMuteSolo; }

    /// @brief Hands the clip of every `AudioSourceComponent` in `scene` to
    ///        `AudioEngine::prefetchClip`, so a source first played after
    ///        its decode has finished only uploads it on that frame.
    ///        `onSceneLoad` calls it.
    void prefetchSceneClips(Scene& scene, JobSystem& jobs);

    /// @brief False while the editor is in EDIT mode: scene sources are not
    ///        started then (the Audio panel's preview still plays).
    bool isScenePlaying() const { return m_playbackGate.playing(); }

private:
    /// @brief Leaving PLAY: stops every sound the scene started and forgets
    ///        the auto-play bookkeeping, so the next PLAY starts them afresh.
    void stopSceneSounds();

    static inline const std::string m_name = "Audio";
    ScenePlaybackGate m_playbackGate;
    AudioEngine m_audioEngine;
    Engine* m_engine = nullptr;
    SubscriptionId m_playRequestSubscription = 0;  ///< For AudioPlayEvent.

    /// @brief Phase 10.9 P2 — entity ID → OpenAL source for every
    ///        auto-played `AudioSourceComponent`, and when to start one
    ///        (3D_E-0738). Entries are reaped when the source stops or the
    ///        entity leaves the scene.
    AudioSourceTracker m_sourceTracker;

    /// @brief Editor Mute / Solo per entity; pruned with the tracker.
    AudioSourceMuteSolo m_sourceMuteSolo;

    /// @brief AX5 — per-entity LOD tier from the previous frame, the
    ///        `previousTier` input to `audioLodTier` (hysteresis). Reaped
    ///        alongside `m_sourceTracker`. The tuning config stays at its
    ///        defaults; only the master enable is user-facing (read each
    ///        frame from the AudioEngine).
    std::unordered_map<std::uint32_t, AudioLodTier> m_lodTiers;
    AudioLodConfig m_lodConfig;

    /// @brief AX13 — side-chain duck routes (additive to the global manual
    ///        duck). Empty by default → manual-duck-only (pre-AX13).
    DuckingRouter m_duckingRouter;

    /// @brief AX13 — last frame's per-bus activity, fed to the router this
    ///        frame (one-frame latency; imperceptible against the ~80 ms
    ///        duck attack and feedback-free since it reads source volume,
    ///        not the already-ducked gain).
    std::array<bool, AudioBusCount> m_busActivePrev{};

    /// 3D_E-1057 — listener and emitter velocity from frame-to-frame motion,
    /// the input OpenAL's Doppler shift reads.
    MotionVelocityTracker m_listenerMotion;
    MotionVelocityTracker m_sourceMotion;
};

} // namespace Vestige
