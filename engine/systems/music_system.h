// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file music_system.h
/// @brief Phase 10.9 Slice 8 W8 (part 2/2) — MusicSystem ISystem wrapper.
///
/// Thin `ISystem` that gives streaming music a canonical phase slot in
/// the dispatch loop and a public surface for gameplay to push the
/// intensity / silence mix at, without coupling gameplay to
/// `AudioMusicPlayer`. Parallel to `AudioSystem` owning `AudioEngine` —
/// here the player is owned by `Engine` and this system borrows it.
///
/// Spec: `docs/engine/audio/spec.md` §2/§3/§5 names `MusicSystem` as one
/// of the three audio `ISystem` implementations; §5 puts it in the
/// default Update phase (no camera dependence, unlike `AudioSystem`).
#pragma once

#include <string>

#include "audio/audio_music.h"
#include "core/i_system.h"
#include "core/scene_playback_gate.h"

#include <array>

namespace Vestige
{

class AudioMusicPlayer;
struct MusicStinger;

class MusicSystem final : public ISystem
{
public:
    explicit MusicSystem(AudioMusicPlayer& player);

    // ---- ISystem ----------------------------------------------------

    const std::string& getSystemName() const override { return m_name; }

    /// The player is constructed + owned by Engine; this system only holds
    /// the reference. It follows the scene's play / edit state.
    bool initialize(Engine& engine) override;

    void shutdown() override;

    /// Puts intensity and silence back to 0: they belong to the scene that
    /// set them.
    void onSceneLoad(Scene& scene) override;

    void update(float deltaSeconds) override;
    bool runsInRealTime() const override { return true; }

    // getUpdatePhase() not overridden — default UpdatePhase::Update
    // matches spec.md §5 (separate ISystem, Update phase).

    // ---- Gameplay surface -------------------------------------------

    /// Gameplay-driven mix inputs. Last write within a frame wins; the
    /// next `update(dt)` applies them via `intensityToLayerWeights`.
    /// Both go back to 0 on a scene load and on leaving PLAY.
    void setIntensity(float intensity) { m_intensity = intensity; }
    void setSilence(float silence) { m_silence = silence; }

    /// 3D_E-S0018 — queues a one-off musical accent on the player; it
    /// plays after `stinger.delaySeconds` on the Music bus.
    void playStinger(const MusicStinger& stinger);

    float getIntensity() const { return m_intensity; }
    float getSilence() const { return m_silence; }

private:
    /// @brief While the scene is not playing: stops every playing layer and
    ///        remembers it, and any that played to its end, so the next PLAY
    ///        plays them again.
    void silenceLayers();
    void resumeLayers();

    /// @brief Puts the intensity and silence inputs back to 0.
    void resetMix();

    AudioMusicPlayer& m_player;
    ScenePlaybackGate m_playbackGate;
    std::array<bool, MusicLayerCount> m_silenced{};
    const std::string m_name = "MusicSystem";
    float m_intensity = 0.0f;
    float m_silence   = 0.0f;
};

} // namespace Vestige
