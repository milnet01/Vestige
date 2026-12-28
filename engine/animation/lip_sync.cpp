// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file lip_sync.cpp
/// @brief Lip sync player: Rhubarb track playback and amplitude fallback.
///
/// Supports two input modes:
///   1. Pre-baked track (Rhubarb JSON/TSV) with interpolation and coarticulation
///   2. Real-time amplitude analysis with RMS + spectral centroid
///
/// Output is fed to FacialAnimator::setLipSyncWeights() which handles the
/// emotion/lip-sync merge in mergeAndApply().
#include "animation/lip_sync.h"
#include "utils/json_number.h"

#include "animation/facial_animation.h"
#include "core/logger.h"
#include "utils/path_sandbox.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Vestige
{

namespace
{
// Process-wide sandbox roots for LipSyncPlayer::loadTrack (Slice 5 D11).
std::vector<std::filesystem::path>& lipSyncSandboxRoots()
{
    static std::vector<std::filesystem::path> roots;
    return roots;
}
}  // namespace

void LipSyncPlayer::setSandboxRoots(std::vector<std::filesystem::path> roots)
{
    lipSyncSandboxRoots() = std::move(roots);
}

const std::vector<std::filesystem::path>& LipSyncPlayer::getSandboxRoots()
{
    return lipSyncSandboxRoots();
}

LipSyncPlayer::LipSyncPlayer() = default;
LipSyncPlayer::~LipSyncPlayer() = default;

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------

void LipSyncPlayer::update(float deltaTime)
{
    drainAudioFeed(deltaTime);

    if (m_facialAnimator == nullptr)
    {
        return;
    }

    // Both modes follow play(), pause() and stop().
    if (m_state != LipSyncState::PLAYING)
    {
        return;
    }

    if (m_amplitudeMode)
    {
        applyAmplitudeWeights(deltaTime);
        return;
    }

    // Track mode
    if (!m_hasTrack)
    {
        return;
    }

    m_time += deltaTime;

    // End of track
    if (m_time >= m_track.duration)
    {
        if (m_looping && m_track.duration > 0.0f)
        {
            m_time = std::fmod(m_time, m_track.duration);
        }
        else
        {
            m_time = m_track.duration;
            m_state = LipSyncState::STOPPED;
            m_facialAnimator->clearLipSync();
            return;
        }
    }

    applyTrackWeights(deltaTime);
}

void LipSyncPlayer::updateAt(float time, float deltaTime)
{
    if (m_facialAnimator == nullptr || !m_hasTrack)
    {
        return;
    }
    setTime(time);
    applyTrackWeights(deltaTime);
}

std::optional<Emotion> LipSyncPlayer::trackExpression() const
{
    std::optional<Emotion> current;
    if (m_hasTrack && m_time < m_track.duration)
    {
        for (const ExpressionCue& cue : m_track.expressions)
        {
            if (cue.start > m_time)
            {
                break;
            }
            current = cue.expression;
        }
    }
    return current;
}

void LipSyncPlayer::relax(float deltaTime)
{
    smoothWeights(VisemeWeights{}, deltaTime);
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

void LipSyncPlayer::setFacialAnimator(FacialAnimator* animator)
{
    m_facialAnimator = animator;
}

// ---------------------------------------------------------------------------
// Track loading — Rhubarb JSON
// ---------------------------------------------------------------------------

bool LipSyncPlayer::loadTrack(const std::string& trackPath)
{
    // Path sandbox (Slice 5 D11): only a .json or .tsv file inside a
    // configured root is opened. With no roots configured nothing is trusted.
    const auto& roots = lipSyncSandboxRoots();
    const std::filesystem::path extension = std::filesystem::path(trackPath).extension();
    const bool isTsv = (extension == ".tsv");
    if (roots.empty() || (extension != ".json" && !isTsv))
    {
        Logger::error("LipSyncPlayer: track path refused (no sandbox root or not .json/.tsv): "
            + Logger::fileNameForLog(trackPath));
        return false;
    }
    const std::string safePath = PathSandbox::validateInsideRoots(
        std::filesystem::path(trackPath), roots);
    if (safePath.empty())
    {
        Logger::error("LipSyncPlayer: path rejected (" + PathSandbox::refusalReason(trackPath) + "): "
            + Logger::fileNameForLog(trackPath));
        return false;
    }

    // Rhubarb tracks are small (seconds of audio → KB of JSON); cap at 16 MB
    // to reject pathological inputs without eliminating legitimate tracks.
    namespace fs = std::filesystem;
    std::error_code ec;
    const std::uintmax_t sz = fs::file_size(safePath, ec);
    if (ec)
    {
        Logger::error("LipSyncPlayer: Failed to stat track file: " + trackPath);
        return false;
    }
    constexpr std::uintmax_t MAX_LIPSYNC_BYTES = 16ULL * 1024ULL * 1024ULL;
    if (sz > MAX_LIPSYNC_BYTES)
    {
        Logger::error("LipSyncPlayer: Track file exceeds "
            + std::to_string(MAX_LIPSYNC_BYTES) + "-byte cap: " + trackPath
            + " (" + std::to_string(sz) + " bytes)");
        return false;
    }

    std::ifstream file(safePath);
    if (!file.is_open())
    {
        Logger::error("LipSyncPlayer: Failed to open track file: " + trackPath);
        return false;
    }

    std::string content((std::istreambuf_iterator<char>(file)),
                         std::istreambuf_iterator<char>());
    return isTsv ? loadTrackFromTSV(content) : loadTrackFromString(content);
}

bool LipSyncPlayer::loadTrackFromString(const std::string& json)
{
    try
    {
        auto doc = nlohmann::json::parse(json);

        // Build into a local track: a failure part-way keeps the loaded one.
        LipSyncTrack track;

        // Read metadata
        if (doc.contains("metadata"))
        {
            const auto& meta = doc["metadata"];
            if (meta.contains("soundFile"))
            {
                track.soundFile = meta["soundFile"].get<std::string>();
            }
            if (meta.contains("duration"))
            {
                if (!JsonNumber::toFloat(meta["duration"], track.duration))
                {
                    Logger::error("LipSyncPlayer: metadata duration is not a usable number");
                    return false;
                }
            }
        }

        // Read mouth cues
        if (!doc.contains("mouthCues") || !doc["mouthCues"].is_array())
        {
            Logger::error("LipSyncPlayer: JSON missing 'mouthCues' array");
            return false;
        }

        for (const auto& cue : doc["mouthCues"])
        {
            LipSyncCue lsc;
            const auto startIt = cue.find("start");
            const auto endIt = cue.find("end");
            if (!cue.is_object() || startIt == cue.end() || endIt == cue.end()
                || !JsonNumber::toFloat(*startIt, lsc.start)
                || !JsonNumber::toFloat(*endIt, lsc.end))
            {
                Logger::error("LipSyncPlayer: a mouth cue has a missing or unusable time");
                return false;
            }

            const auto valueIt = cue.find("value");
            const std::string value = (valueIt != cue.end() && valueIt->is_string())
                                          ? valueIt->get<std::string>() : std::string();
            lsc.viseme = value.empty() ? Viseme::X : VisemeMap::fromRhubarbChar(value[0]);

            track.cues.push_back(lsc);

            // Track duration from last cue if not in metadata
            if (lsc.end > track.duration)
            {
                track.duration = lsc.end;
            }
        }

        const auto expressionCues = doc.find("expressionCues");
        if (expressionCues != doc.end() && expressionCues->is_array())
        {
            for (const auto& cue : *expressionCues)
            {
                const auto startIt = cue.find("start");
                const auto valueIt = cue.find("value");
                ExpressionCue parsed{};
                const std::optional<Emotion> expression =
                    (valueIt != cue.end() && valueIt->is_string())
                        ? emotionFromName(valueIt->get<std::string>()) : std::nullopt;
                if (!expression || startIt == cue.end()
                    || !JsonNumber::toFloat(*startIt, parsed.start))
                {
                    Logger::error("LipSyncPlayer: an expression cue has an unusable time or name");
                    return false;
                }
                parsed.expression = *expression;
                track.expressions.push_back(parsed);
            }
            std::sort(track.expressions.begin(), track.expressions.end(),
                      [](const ExpressionCue& a, const ExpressionCue& b)
                      {
                          return a.start < b.start;
                      });
        }

        // Sort by start time (should already be sorted, but be safe)
        std::sort(track.cues.begin(), track.cues.end(),
                  [](const LipSyncCue& a, const LipSyncCue& b)
                  {
                      return a.start < b.start;
                  });

        m_track = std::move(track);
        m_hasTrack = true;
        m_time = 0.0f;
        m_state = LipSyncState::STOPPED;

        Logger::info("LipSyncPlayer: Loaded track with " +
                     std::to_string(m_track.cues.size()) + " cues, duration " +
                     std::to_string(m_track.duration) + "s");
        return true;
    }
    catch (const std::exception& e)
    {
        Logger::error(std::string("LipSyncPlayer: Failed to parse JSON: ") + e.what());
        return false;
    }
}

// ---------------------------------------------------------------------------
// Track loading — Rhubarb TSV
// ---------------------------------------------------------------------------

bool LipSyncPlayer::loadTrackFromTSV(const std::string& tsv)
{
    std::istringstream stream(tsv);
    std::string line;

    struct RawCue
    {
        float time;
        char shape;
    };
    std::vector<RawCue> rawCues;

    while (std::getline(stream, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }

        std::istringstream ls(line);
        float time = 0.0f;
        std::string shape;
        if (ls >> time >> shape && !shape.empty())
        {
            rawCues.push_back({time, shape[0]});
        }
    }

    if (rawCues.empty())
    {
        Logger::error("LipSyncPlayer: TSV contains no cues");
        return false;
    }

    // Each Rhubarb TSV line is a start time and the cue runs until the next
    // one, so order the rows by time first; findCueAtTime also needs sorted cues.
    std::stable_sort(rawCues.begin(), rawCues.end(),
                     [](const RawCue& a, const RawCue& b)
                     {
                         return a.time < b.time;
                     });

    // Build into a local track: a failure keeps the loaded one.
    LipSyncTrack track;
    for (size_t i = 0; i < rawCues.size(); ++i)
    {
        LipSyncCue lsc;
        lsc.start = rawCues[i].time;
        lsc.end = (i + 1 < rawCues.size()) ? rawCues[i + 1].time : rawCues[i].time + 0.1f;
        lsc.viseme = VisemeMap::fromRhubarbChar(rawCues[i].shape);
        track.cues.push_back(lsc);

        if (lsc.end > track.duration)
        {
            track.duration = lsc.end;
        }
    }

    m_track = std::move(track);
    m_hasTrack = true;
    m_time = 0.0f;
    m_state = LipSyncState::STOPPED;

    Logger::info("LipSyncPlayer: Loaded TSV track with " +
                 std::to_string(m_track.cues.size()) + " cues, duration " +
                 std::to_string(m_track.duration) + "s");
    return true;
}

void LipSyncPlayer::clearTrack()
{
    m_track = LipSyncTrack{};
    m_hasTrack = false;
    m_time = 0.0f;
    m_state = LipSyncState::STOPPED;
}

const LipSyncTrack* LipSyncPlayer::getTrack() const
{
    return m_hasTrack ? &m_track : nullptr;
}

// ---------------------------------------------------------------------------
// Playback control
// ---------------------------------------------------------------------------

void LipSyncPlayer::play()
{
    if (!m_hasTrack && !m_amplitudeMode)
    {
        Logger::warning("LipSyncPlayer: No track loaded and amplitude mode not enabled");
        return;
    }
    m_state = LipSyncState::PLAYING;
}

void LipSyncPlayer::pause()
{
    if (m_state == LipSyncState::PLAYING)
    {
        m_state = LipSyncState::PAUSED;
    }
}

void LipSyncPlayer::stop()
{
    m_state = LipSyncState::STOPPED;
    m_time = 0.0f;
    m_currentWeights.fill(0.0f);
    if (m_facialAnimator != nullptr)
    {
        m_facialAnimator->clearLipSync();
    }
}

LipSyncState LipSyncPlayer::getState() const
{
    return m_state;
}

void LipSyncPlayer::setTime(float time)
{
    m_time = std::max(0.0f, time);
}

float LipSyncPlayer::getTime() const
{
    return m_time;
}

void LipSyncPlayer::setLooping(bool loop)
{
    m_looping = loop;
}

bool LipSyncPlayer::isLooping() const
{
    return m_looping;
}

// ---------------------------------------------------------------------------
// Smoothing
// ---------------------------------------------------------------------------

void LipSyncPlayer::setSmoothing(float factor)
{
    m_smoothing = std::clamp(factor, 0.0f, 1.0f);
}

float LipSyncPlayer::getSmoothing() const
{
    return m_smoothing;
}

// ---------------------------------------------------------------------------
// Amplitude mode
// ---------------------------------------------------------------------------

void LipSyncPlayer::enableAmplitudeMode()
{
    m_amplitudeMode = true;
}

void LipSyncPlayer::disableAmplitudeMode()
{
    m_amplitudeMode = false;
    m_analyzer.reset();
}

bool LipSyncPlayer::isAmplitudeMode() const
{
    return m_amplitudeMode;
}

void LipSyncPlayer::feedAudioSamples(const float* samples, size_t count, int sampleRate)
{
    m_analyzer.feedSamples(samples, count, sampleRate);
}

void LipSyncPlayer::enableAudioFeed(int sampleRate, size_t capacity)
{
    m_feed.reset(new AudioFeed{SpscRing<float>(capacity), {}, sampleRate});
    m_feed->block.resize(m_feed->ring.capacity());
}

size_t LipSyncPlayer::pushAudioSamples(const float* samples, size_t count) noexcept
{
    return (m_feed && samples != nullptr) ? m_feed->ring.push(samples, count) : 0;
}

void LipSyncPlayer::drainAudioFeed(float deltaTime)
{
    if (!m_feed)
    {
        return;
    }
    // Longer than any audio callback's block, so a gap between two blocks is
    // not taken for the end of the sound.
    constexpr float kSilentAfterSeconds = 0.1f;

    const size_t count = m_feed->ring.pop(m_feed->block.data(), m_feed->block.size());
    if (count > 0)
    {
        m_feed->secondsWithoutSamples = 0.0f;
        m_analyzer.feedSamples(m_feed->block.data(), count, m_feed->sampleRate);
        return;
    }
    m_feed->secondsWithoutSamples += deltaTime;
    if (m_feed->secondsWithoutSamples > kSilentAfterSeconds)
    {
        m_analyzer.reset();
    }
}

const AudioAnalyzer& LipSyncPlayer::getAnalyzer() const
{
    return m_analyzer;
}

// ---------------------------------------------------------------------------
// Track weight application
// ---------------------------------------------------------------------------

int LipSyncPlayer::findCueAtTime(float time) const
{
    if (m_track.cues.empty())
    {
        return -1;
    }

    // Binary search for the cue containing 'time'
    int lo = 0;
    int hi = static_cast<int>(m_track.cues.size()) - 1;

    while (lo <= hi)
    {
        int mid = lo + (hi - lo) / 2;
        if (time < m_track.cues[static_cast<size_t>(mid)].start)
        {
            hi = mid - 1;
        }
        else if (time >= m_track.cues[static_cast<size_t>(mid)].end)
        {
            lo = mid + 1;
        }
        else
        {
            return mid;
        }
    }

    return -1;
}

void LipSyncPlayer::applyTrackWeights(float deltaTime)
{
    VisemeWeights targetWeights{};  // all zero: the rest pose

    int idx = findCueAtTime(m_time);
    if (idx < 0)
    {
        // No cue at current time — smoothly decay all weights to rest pose.
        smoothWeights(targetWeights, deltaTime);
        return;
    }

    const auto& currentCue = m_track.cues[static_cast<size_t>(idx)];
    Viseme currentViseme = currentCue.viseme;

    // Check for transition blending with next cue (last 20% of current cue)
    float cueDuration = currentCue.end - currentCue.start;
    float cueProgress = (m_time - currentCue.start) / std::max(cueDuration, 0.001f);
    // TODO: revisit via Formula Workbench (hand-picked coarticulation start).
    float transitionZone = 0.8f;  // Start blending at 80% through the cue

    if (cueProgress > transitionZone &&
        static_cast<size_t>(idx) + 1 < m_track.cues.size())
    {
        // Blend with next cue for coarticulation
        Viseme nextViseme = m_track.cues[static_cast<size_t>(idx) + 1].viseme;
        float blendT = (cueProgress - transitionZone) / (1.0f - transitionZone);
        // Smoothstep for natural transition
        blendT = blendT * blendT * (3.0f - 2.0f * blendT);
        VisemeMap::blendWeights(currentViseme, nextViseme, blendT, targetWeights);
    }
    else
    {
        // Pure current viseme
        VisemeMap::blendWeights(currentViseme, currentViseme, 0.0f, targetWeights);
    }

    smoothWeights(targetWeights, deltaTime);
}

// ---------------------------------------------------------------------------
// Amplitude weight application
// ---------------------------------------------------------------------------

void LipSyncPlayer::applyAmplitudeWeights(float deltaTime)
{
    Viseme estimated = m_analyzer.getEstimatedViseme();

    VisemeWeights targetWeights{};
    VisemeMap::blendWeights(estimated, estimated, 0.0f, targetWeights);

    // Scale by the jaw weight (smoothstep of the level from the silence
    // threshold to 0.3) so quiet speech has subtler movement and silence none.
    const float amplitudeScale = m_analyzer.getJawOpenWeight();
    for (float& weight : targetWeights)
    {
        weight *= amplitudeScale;
    }

    smoothWeights(targetWeights, deltaTime);
}

// ---------------------------------------------------------------------------
// Exponential smoothing
// ---------------------------------------------------------------------------

void LipSyncPlayer::smoothWeights(const VisemeWeights& target, float deltaTime)
{
    // m_smoothing is the share of the gap closed in one 60 FPS frame. Raising
    // what is left to the number of such frames in deltaTime closes the same
    // share per unit of time at any frame rate.
    constexpr float kReferenceFps = 60.0f;
    const float alpha = 1.0f - std::pow(1.0f - m_smoothing,
                                        std::max(deltaTime, 0.0f) * kReferenceFps);

    for (size_t i = 0; i < MOUTH_SHAPE_COUNT; ++i)
    {
        float& current = m_currentWeights[i];
        current += alpha * (target[i] - current);
        // A shape decaying to rest snaps to 0 once it is too small to see.
        if (target[i] == 0.0f && current < 0.001f)
        {
            current = 0.0f;
        }
    }

    // Apply to FacialAnimator (weights at or below 0.001 count as unset)
    if (m_facialAnimator != nullptr)
    {
        m_facialAnimator->setLipSyncWeights(m_currentWeights);
    }
}

} // namespace Vestige
