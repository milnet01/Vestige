// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file lip_sync.h
/// @brief Lip sync player: pre-baked track playback and real-time amplitude fallback.
#pragma once

#include "animation/audio_analyzer.h"
#include "animation/facial_presets.h"
#include "animation/viseme_map.h"
#include "utils/spsc_ring.h"

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

class FacialAnimator;

/// @brief A single timed mouth cue from a Rhubarb lip sync track.
struct LipSyncCue
{
    float start;     ///< Start time in seconds.
    float end;       ///< End time in seconds.
    Viseme viseme;   ///< Mouth shape for this interval.
};

/// @brief A change of expression during a line, from the track's optional
///        "expressionCues" array: `{"start": 1.5, "value": "Happy"}`. Rhubarb
///        writes none; an author adds them. It holds until the next one.
struct ExpressionCue
{
    float start;
    Emotion expression;
};

/// @brief A complete lip sync track: a sequence of timed mouth cues.
struct LipSyncTrack
{
    std::vector<LipSyncCue> cues;   ///< Ordered by start time.
    std::vector<ExpressionCue> expressions;  ///< Ordered by start time; often empty.
    float duration = 0.0f;          ///< Total duration in seconds.
    std::string soundFile;          ///< Source audio filename (metadata).
};

/// @brief Lip sync playback state.
enum class LipSyncState : uint8_t
{
    STOPPED,
    PLAYING,
    PAUSED
};

/// @brief Turns a mouth-cue track or raw audio into lip sync weights on a
///        FacialAnimator.
///
/// Two modes of operation:
///   1. Track mode (primary): Loads a pre-baked Rhubarb JSON/TSV file and plays
///      back the timed mouth cues with interpolation and coarticulation smoothing.
///   2. Amplitude mode (fallback): Accepts raw audio samples and uses RMS energy
///      plus spectral analysis to estimate mouth shapes in real time.
///
/// A scene uses it through LipSyncComponent, which FacialAnimationSystem
/// drives. Used directly, in track mode:
/// @code
///     lipSync.setFacialAnimator(&facialAnimator);
///     lipSync.loadTrack("dialogue.json");
///     lipSync.play();
///     // each frame:
///     lipSync.update(deltaTime);          // on its own clock
///     lipSync.updateAt(seconds, deltaTime);  // or on the audio's
/// @endcode
///
/// In amplitude mode, call enableAmplitudeMode() and play(), then each frame
/// feedAudioSamples() before update().
///
/// Both modes move the mouth only while playing: pause() holds it, stop()
/// clears it.
///
/// Threading: every method but pushAudioSamples() belongs to the game thread
/// that runs update(). An audio thread hands over its samples with
/// pushAudioSamples(), after the game thread has called enableAudioFeed().
///
/// Per-frame work allocates nothing.
class LipSyncPlayer
{
public:
    LipSyncPlayer();
    ~LipSyncPlayer();

    /// @brief Per-frame update: advances playback and applies viseme weights.
    void update(float deltaTime);

    /// @brief Shows the track as it is at @a time seconds, for a track that
    ///        follows another clock (a sound's playback position), whatever
    ///        the playback state. Past the track's end the mouth rests.
    void updateAt(float time, float deltaTime);

    /// @brief The expression the track asks for at the current time; nullopt
    ///        before its first expression cue and after the track's end.
    std::optional<Emotion> trackExpression() const;

    /// @brief Moves the mouth smoothly back to rest.
    void relax(float deltaTime);

    // --- Setup ---

    /// @brief Sets the target FacialAnimator that receives lip sync weights.
    void setFacialAnimator(FacialAnimator* animator);

    // --- Track mode ---

    /// @brief Loads a Rhubarb lip sync track from a JSON or TSV file.
    /// @param trackPath Path to a Rhubarb-format `.json` or `.tsv` file; the
    ///                 extension picks the parser. Subject to the
    ///                 process-wide path-sandbox configured via
    ///                 `setSandboxRoots` (Phase 10.9 Slice 5 D11); a path
    ///                 outside every configured root, or any path while no
    ///                 root is configured, is rejected before the file is opened.
    /// @return true on success.
    bool loadTrack(const std::string& trackPath);

    /// @brief Phase 10.9 Slice 5 D11 — installs the process-wide sandbox
    ///        roots used by `loadTrack`. Mirrors `AudioEngine` /
    ///        `ResourceManager`, but stored as a static so callers
    ///        configure it once per process rather than per-component
    ///        instance (LipSyncPlayer is a `Component` and is constructed
    ///        many times per scene).
    ///
    /// Empty roots (the default) means no file is trusted: `loadTrack`
    /// refuses every path until roots are set.
    static void setSandboxRoots(std::vector<std::filesystem::path> roots);

    /// @brief Returns the currently configured sandbox roots.
    static const std::vector<std::filesystem::path>& getSandboxRoots();

    /// @brief Loads a Rhubarb lip sync track from a JSON string (for testing).
    /// @return true on success.
    bool loadTrackFromString(const std::string& json);

    /// @brief Loads a Rhubarb lip sync track from TSV data (one "time shape"
    ///        row per cue, in any order). On failure the loaded track is kept.
    /// @return true on success.
    bool loadTrackFromTSV(const std::string& tsv);

    /// @brief Forgets the track, so none is loaded.
    void clearTrack();

    /// @brief Returns the loaded track (or nullptr if none loaded).
    const LipSyncTrack* getTrack() const;

    // --- Playback control ---

    /// @brief Starts or resumes playback.
    void play();

    /// @brief Pauses playback at the current time.
    void pause();

    /// @brief Stops playback and resets to the beginning.
    void stop();

    /// @brief Returns the current playback state.
    LipSyncState getState() const;

    /// @brief Sets the playback position in seconds.
    void setTime(float time);

    /// @brief Gets the current playback position in seconds.
    float getTime() const;

    /// @brief Enables or disables looping.
    void setLooping(bool loop);

    /// @brief Returns true if looping is enabled.
    bool isLooping() const;

    // --- Smoothing ---

    /// @brief Sets the exponential smoothing factor [0, 1]. Default 0.15.
    /// Lower = smoother (more lag), higher = snappier (more jitter).
    /// It is the share of the gap to the target closed in one frame at
    /// 60 FPS; other frame rates close the same share per unit of time.
    void setSmoothing(float factor);

    /// @brief Gets the smoothing factor.
    float getSmoothing() const;

    // --- Amplitude mode ---

    /// @brief Switches to amplitude-based lip sync mode (real-time fallback).
    void enableAmplitudeMode();

    /// @brief Switches back to track-based mode.
    void disableAmplitudeMode();

    /// @brief Returns true if amplitude mode is active.
    bool isAmplitudeMode() const;

    /// @brief Feeds raw audio samples for amplitude analysis. Game thread
    ///        only; an audio thread uses pushAudioSamples().
    /// @param samples Normalized float PCM [-1, 1].
    /// @param count   Number of samples.
    /// @param sampleRate Sample rate in Hz.
    void feedAudioSamples(const float* samples, size_t count, int sampleRate);

    /// @brief Largest block of samples the audio thread may leave unread, at
    ///        48 kHz about a third of a second.
    static constexpr size_t DEFAULT_FEED_CAPACITY = 16384;

    /// @brief Opens the hand-off an audio thread writes to, replacing an
    ///        earlier one. Call it before that thread starts pushing, and stop
    ///        the thread before calling it again or destroying the player.
    /// @param sampleRate Rate of the samples to come, in Hz.
    /// @param capacity   Samples held between two update() calls.
    void enableAudioFeed(int sampleRate, size_t capacity = DEFAULT_FEED_CAPACITY);

    /// @brief Audio thread only: hands over mono samples for the next update()
    ///        to analyse. Does not lock, wait or allocate.
    /// @return How many were taken; the rest did not fit and are dropped.
    size_t pushAudioSamples(const float* samples, size_t count) noexcept;

    /// @brief Gets the audio analyzer (for querying RMS, spectral data, etc.).
    const AudioAnalyzer& getAnalyzer() const;

private:
    /// @brief Takes a Rhubarb track out of a parsed document. On failure the
    ///        loaded track is kept.
    bool loadTrackFromJson(const nlohmann::json& doc);

    /// @brief Finds the cue index active at the given time (binary search).
    int findCueAtTime(float time) const;

    /// @brief Applies viseme weights from track playback to the FacialAnimator.
    void applyTrackWeights(float deltaTime);

    /// @brief Hands the samples the audio thread left to the analyzer. When
    ///        none have come for a while, the sound has stopped: silence.
    void drainAudioFeed(float deltaTime);

    /// @brief Applies viseme weights from amplitude analysis to the FacialAnimator.
    void applyAmplitudeWeights(float deltaTime);

    /// @brief Moves the output weights toward @a target over @a deltaTime and
    ///        hands them to the FacialAnimator.
    void smoothWeights(const VisemeWeights& target, float deltaTime);

    FacialAnimator* m_facialAnimator = nullptr;
    LipSyncTrack m_track;
    bool m_hasTrack = false;

    // Playback
    LipSyncState m_state = LipSyncState::STOPPED;
    float m_time = 0.0f;
    bool m_looping = false;

    // Smoothing
    float m_smoothing = 0.15f;
    VisemeWeights m_currentWeights{};

    // Amplitude mode
    bool m_amplitudeMode = false;
    AudioAnalyzer m_analyzer;

    /// @brief The audio thread's hand-off, made by enableAudioFeed().
    struct AudioFeed
    {
        SpscRing<float> ring;
        std::vector<float> block;       ///< One frame's samples, in one piece for the FFT.
        int sampleRate;
        float secondsWithoutSamples = 0.0f;
    };
    std::unique_ptr<AudioFeed> m_feed;
};

} // namespace Vestige
