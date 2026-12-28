// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_mixer.cpp
/// @brief Mixer bus gains + ducking state + priority-based eviction.
#include "audio/audio_mixer.h"

#include <algorithm>
#include <limits>

namespace Vestige
{

const char* soundPriorityLabel(SoundPriority p)
{
    switch (p)
    {
        case SoundPriority::Low:      return "Low";
        case SoundPriority::Normal:   return "Normal";
        case SoundPriority::High:     return "High";
        case SoundPriority::Critical: return "Critical";
    }
    return "Unknown";
}

int soundPriorityRank(SoundPriority p)
{
    switch (p)
    {
        case SoundPriority::Low:      return 0;
        case SoundPriority::Normal:   return 1;
        case SoundPriority::High:     return 2;
        case SoundPriority::Critical: return 3;
    }
    return 0;
}

const char* audioBusLabel(AudioBus bus)
{
    switch (bus)
    {
        case AudioBus::Master:  return "Master";
        case AudioBus::Music:   return "Music";
        case AudioBus::Voice:   return "Voice";
        case AudioBus::Sfx:     return "Sfx";
        case AudioBus::Ambient: return "Ambient";
        case AudioBus::Ui:      return "Ui";
    }
    return "Unknown";
}

bool audioBusFromString(const std::string& name, AudioBus& out)
{
    if (name == "master")  { out = AudioBus::Master;  return true; }
    if (name == "music")   { out = AudioBus::Music;   return true; }
    if (name == "voice")   { out = AudioBus::Voice;   return true; }
    if (name == "sfx")     { out = AudioBus::Sfx;     return true; }
    if (name == "ambient") { out = AudioBus::Ambient; return true; }
    if (name == "ui")      { out = AudioBus::Ui;      return true; }
    return false;
}

void AudioMixer::setBusGain(AudioBus bus, float gain)
{
    const float clamped = std::max(0.0f, std::min(1.0f, gain));
    busGain[static_cast<std::size_t>(bus)] = clamped;
}

float AudioMixer::getBusGain(AudioBus bus) const
{
    return busGain[static_cast<std::size_t>(bus)];
}

float effectiveBusGain(const AudioMixer& mixer, AudioBus bus)
{
    const float master = mixer.busGain[static_cast<std::size_t>(AudioBus::Master)];
    const float self   = mixer.busGain[static_cast<std::size_t>(bus)];
    const float product = (bus == AudioBus::Master) ? master : master * self;
    return std::max(0.0f, std::min(1.0f, product));
}

float resolveSourceGain(const AudioMixer& mixer,
                        AudioBus bus,
                        float sourceVolume)
{
    // Guard against negative input. Clamp the per-source volume to
    // [0, 1] before multiplication so an authoring bug (e.g.
    // `volume = 1.5f`) does not push the composed gain above 1.0,
    // which the downstream `effectiveBusGain` clamp would *not*
    // re-clamp (it clamps the bus product, not the final product).
    const float vol = std::max(0.0f, std::min(1.0f, sourceVolume));
    const float busGain = effectiveBusGain(mixer, bus);
    return std::max(0.0f, std::min(1.0f, busGain * vol));
}

float resolveSourceGain(const AudioMixer& mixer,
                        AudioBus bus,
                        float sourceVolume,
                        float duckingGain)
{
    // Phase 10.9 P3: fold the DuckingState::currentGain snapshot into
    // the composed gain. clamp01(duckingGain) before multiplying so
    // a state that overshoots its floor / ceiling during attack or
    // release slew can't push AL_GAIN outside unit range.
    const float duck = std::max(0.0f, std::min(1.0f, duckingGain));
    const float base = resolveSourceGain(mixer, bus, sourceVolume);
    return std::max(0.0f, std::min(1.0f, base * duck));
}

float busSoloMultiplier(const AudioMixer& mixer, AudioBus bus)
{
    // No solo, or this is the soloed bus → full; Master is never solo-muted.
    if (mixer.soloBus < 0 || bus == AudioBus::Master ||
        static_cast<int>(bus) == mixer.soloBus)
    {
        return 1.0f;
    }
    return 0.0f;  // some other bus is soloed → mute this one on the live output
}

void updateDucking(DuckingState& state,
                    const DuckingParams& params,
                    float deltaSeconds)
{
    if (deltaSeconds < 0.0f)
    {
        deltaSeconds = 0.0f;
    }

    const float floor = std::max(0.0f, std::min(1.0f, params.duckFactor));
    const float target = state.triggered ? floor : 1.0f;

    const float duration = state.triggered
        ? std::max(1e-6f, params.attackSeconds)
        : std::max(1e-6f, params.releaseSeconds);

    // Slew speed = (full swing) / duration, scaled by dt.
    // `full swing` is 1 − floor, so attack = releases travel the
    // same dB distance at the configured times.
    const float fullSwing = 1.0f - floor;
    const float maxStep   = (fullSwing / duration) * deltaSeconds;
    const float diff      = target - state.currentGain;

    if (std::abs(diff) <= maxStep)
    {
        state.currentGain = target;
    }
    else
    {
        state.currentGain += (diff > 0.0f ? maxStep : -maxStep);
    }
    state.currentGain = std::max(floor, std::min(1.0f, state.currentGain));
}

float voiceKeepScore(const VoiceCandidate& v)
{
    const int   rank = soundPriorityRank(v.priority);
    const float gain = std::max(0.0f, std::min(1.0f, v.effectiveGain));
    // Age is capped so priority stays the dominant axis: unbounded, a voice
    // older than ~1000 s scored below a fresh voice one rank lower, and an
    // old looping Normal voice could block eviction of a Low one.
    const float age  = std::clamp(v.ageSeconds, 0.0f, MAX_SCORED_AGE_SECONDS);
    return static_cast<float>(rank) * 1000.0f + gain * EVICTION_GAIN_WEIGHT
         - age * EVICTION_AGE_WEIGHT_PER_SECOND;
}

std::size_t chooseVoiceToEvict(const std::vector<VoiceCandidate>& voices)
{
    if (voices.empty())
    {
        return static_cast<std::size_t>(-1);
    }
    std::size_t worstIdx = 0;
    float       worstScore = std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < voices.size(); ++i)
    {
        const float score = voiceKeepScore(voices[i]);
        if (score < worstScore)
        {
            worstScore = score;
            worstIdx = i;
        }
    }
    return worstIdx;
}

std::size_t chooseVoiceToEvictForIncoming(
    const std::vector<VoiceCandidate>& voices,
    SoundPriority incomingPriority,
    float incomingGain,
    bool incomingIsStrike)
{
    std::size_t lowest = static_cast<std::size_t>(-1);
    float lowestScore = std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < voices.size(); ++i)
    {
        const VoiceCandidate& v = voices[i];
        const float score = voiceKeepScore(v);
        if (soundPriorityRank(v.priority) < soundPriorityRank(incomingPriority)
            && (v.replaceable || !incomingIsStrike) && score < lowestScore)
        {
            lowest = i;
            lowestScore = score;
        }
    }
    if (lowest != static_cast<std::size_t>(-1))
    {
        return lowest;
    }
    std::size_t quietest = static_cast<std::size_t>(-1);
    float quietestGain = incomingGain / SAME_TIER_EVICTION_MARGIN;
    for (std::size_t i = 0; i < voices.size(); ++i)
    {
        const VoiceCandidate& v = voices[i];
        if (v.priority == incomingPriority && v.replaceable && v.effectiveGain < quietestGain)
        {
            quietest = i;
            quietestGain = v.effectiveGain;
        }
    }
    return quietest;
}

} // namespace Vestige
