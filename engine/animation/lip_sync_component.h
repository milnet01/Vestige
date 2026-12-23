// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file lip_sync_component.h
/// @brief Component that moves a face's mouth to speech.
#pragma once

#include "animation/lip_sync.h"
#include "scene/component.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Moves the mouth of the FacialAnimationComponent on the same entity.
///
/// With an AudioSourceComponent on the entity too, the mouth follows that
/// sound's playback position, so a loop or a seek moves it as well, and it
/// rests while the sound does not play. That counts a paused sound, which
/// AudioSystem lets go of, and one a script node started: only the sound
/// AudioSystem plays for the component itself is followed. Without an
/// AudioSourceComponent, a cue track plays by itself from the moment the scene
/// runs.
class LipSyncComponent : public Component
{
public:
    enum class Source : uint8_t
    {
        TRACK,     ///< The mouth cues in trackPath (Rhubarb Lip Sync .json or .tsv).
        LOUDNESS   ///< Guessed from the sound itself: no track file, less exact.
    };

    static constexpr float MIN_SMOOTHING = 0.01f;  ///< At 0 the mouth would never move.

    Source source = Source::TRACK;
    std::string trackPath;    ///< Relative to the asset folder.
    bool loop = false;        ///< Repeat the track; with a sound, the sound's own Loop decides.
    float strength = 0.8f;    ///< How far speech overrides the expression's mouth, 0 to 1.
    /// Share of the way to the next mouth shape covered in 1/60 s: lower is
    /// smoother, higher is crisper.
    float smoothing = 0.3f;

    /// @brief Copies the settings; the copy starts silent.
    std::unique_ptr<Component> clone() const override;

    /// @brief The player behind this mouth. An audio thread may hand it live
    ///        sound (LipSyncPlayer::pushAudioSamples) with Source::LOUDNESS on
    ///        an entity that has no AudioSourceComponent.
    LipSyncPlayer& player() { return m_player; }

private:
    friend class FacialAnimationSystem;

    /// @brief A clip's samples, decoded on a worker thread. Written by the job
    ///        until `ready` is set, only read after that.
    struct DecodedClip
    {
        std::atomic<bool> ready{false};
        std::vector<int16_t> mono;
        int sampleRate = 0;
    };

    LipSyncPlayer m_player;
    std::string m_loadedTrack;               ///< trackPath last loaded, or tried and refused.
    bool m_ownClockStarted = false;          ///< A track plays by itself once.
    std::string m_decodedPath;               ///< Clip path last handed to a worker.
    std::shared_ptr<DecodedClip> m_decoded;  ///< Shared with that worker.
};

} // namespace Vestige
