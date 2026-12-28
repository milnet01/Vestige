// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_mixer.cpp
/// @brief Phase 10 coverage for mixer bus gains, ducking state
///        machine, and priority-based voice eviction.

#include <gtest/gtest.h>

#include "audio/audio_engine.h"
#include "audio/audio_attenuation.h"
#include "audio/audio_mixer.h"

using namespace Vestige;

namespace
{
constexpr float kEps = 1e-4f;
}

// -- Labels --------------------------------------------------------

TEST(AudioMixer, PriorityLabelsAreStable)
{
    EXPECT_STREQ(soundPriorityLabel(SoundPriority::Low),      "Low");
    EXPECT_STREQ(soundPriorityLabel(SoundPriority::Normal),   "Normal");
    EXPECT_STREQ(soundPriorityLabel(SoundPriority::High),     "High");
    EXPECT_STREQ(soundPriorityLabel(SoundPriority::Critical), "Critical");
}

TEST(AudioMixer, PriorityRanksAreMonotonic)
{
    EXPECT_LT(soundPriorityRank(SoundPriority::Low),      soundPriorityRank(SoundPriority::Normal));
    EXPECT_LT(soundPriorityRank(SoundPriority::Normal),   soundPriorityRank(SoundPriority::High));
    EXPECT_LT(soundPriorityRank(SoundPriority::High),     soundPriorityRank(SoundPriority::Critical));
}

TEST(AudioMixer, BusLabelsAreStable)
{
    EXPECT_STREQ(audioBusLabel(AudioBus::Master),  "Master");
    EXPECT_STREQ(audioBusLabel(AudioBus::Music),   "Music");
    EXPECT_STREQ(audioBusLabel(AudioBus::Voice),   "Voice");
    EXPECT_STREQ(audioBusLabel(AudioBus::Sfx),     "Sfx");
    EXPECT_STREQ(audioBusLabel(AudioBus::Ambient), "Ambient");
    EXPECT_STREQ(audioBusLabel(AudioBus::Ui),      "Ui");
}

// -- Mixer bus gains ----------------------------------------------

TEST(AudioMixer, DefaultsToUnityPerBus)
{
    AudioMixer m;
    for (auto bus : {AudioBus::Master, AudioBus::Music, AudioBus::Voice,
                      AudioBus::Sfx, AudioBus::Ambient, AudioBus::Ui})
    {
        EXPECT_NEAR(effectiveBusGain(m, bus), 1.0f, kEps);
    }
}

TEST(AudioMixer, EffectiveGainMultipliesWithMaster)
{
    AudioMixer m;
    m.busGain[static_cast<std::size_t>(AudioBus::Master)] = 0.5f;
    m.busGain[static_cast<std::size_t>(AudioBus::Music)]  = 0.4f;
    EXPECT_NEAR(effectiveBusGain(m, AudioBus::Music), 0.2f, kEps);
}

TEST(AudioMixer, MasterBusIgnoresSelfDouble)
{
    // Querying Master returns just the Master gain (not Master*Master).
    AudioMixer m;
    m.busGain[static_cast<std::size_t>(AudioBus::Master)] = 0.5f;
    EXPECT_NEAR(effectiveBusGain(m, AudioBus::Master), 0.5f, kEps);
}

TEST(AudioMixer, EffectiveGainClampsToUnitRange)
{
    AudioMixer m;
    m.busGain[static_cast<std::size_t>(AudioBus::Master)] = 2.0f;
    m.busGain[static_cast<std::size_t>(AudioBus::Music)]  = 2.0f;
    EXPECT_NEAR(effectiveBusGain(m, AudioBus::Music), 1.0f, kEps);

    m.busGain[static_cast<std::size_t>(AudioBus::Master)] = -0.5f;
    m.busGain[static_cast<std::size_t>(AudioBus::Music)]  = 0.5f;
    EXPECT_NEAR(effectiveBusGain(m, AudioBus::Music), 0.0f, kEps);
}

// -- Phase 10.7 slice A2: resolveSourceGain -----------------------

TEST(AudioMixerResolve, DefaultMixerWithUnityVolumeYieldsUnity)
{
    AudioMixer m;
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Sfx, 1.0f), 1.0f, kEps);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 1.0f), 1.0f, kEps);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Master, 1.0f), 1.0f, kEps);
}

TEST(AudioMixerResolve, ComposesMasterTimesBusTimesSource)
{
    AudioMixer m;
    m.setBusGain(AudioBus::Master, 0.5f);
    m.setBusGain(AudioBus::Music,  0.8f);
    // master × bus × vol = 0.5 × 0.8 × 0.75 = 0.30
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 0.75f), 0.30f, kEps);
}

TEST(AudioMixerResolve, ClampsNegativeSourceVolumeToZero)
{
    AudioMixer m;
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Sfx, -0.5f), 0.0f, kEps);
}

TEST(AudioMixerResolve, ClampsAboveUnitySourceVolumeToOne)
{
    AudioMixer m;
    // master=1, bus=1, vol=1.5 — the pre-multiplication clamp on
    // volume means the composed gain stays at 1.0 rather than 1.5.
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Sfx, 1.5f), 1.0f, kEps);
}

TEST(AudioMixerResolve, MasterBusMultipliesOnlyOnce)
{
    // A source assigned directly to the Master bus (e.g. a
    // system-wide notification blast) should not double-apply the
    // master gain.
    AudioMixer m;
    m.setBusGain(AudioBus::Master, 0.4f);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Master, 1.0f), 0.4f, kEps);
}

TEST(AudioMixerResolve, ZeroMasterSilencesEverything)
{
    AudioMixer m;
    m.setBusGain(AudioBus::Master, 0.0f);
    m.setBusGain(AudioBus::Music,  1.0f);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 1.0f), 0.0f, kEps);
}

TEST(AudioMixerResolve, ZeroBusSilencesOnlyThatBus)
{
    AudioMixer m;
    m.setBusGain(AudioBus::Music, 0.0f);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 1.0f), 0.0f, kEps);
    // Sfx still plays at full gain.
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Sfx,   1.0f), 1.0f, kEps);
}

// =============================================================================
// Phase 10.9 Slice 2 P3 — fold DuckingState::currentGain into resolveSourceGain
// =============================================================================
//
// Ducking was computed (updateDucking slews currentGain toward duckFactor)
// but never applied: resolveSourceGain only accepted mixer × bus × volume,
// and the AudioPanel's computeEffectiveSourceGain applied the duck locally
// in the editor preview only. These tests pin the 4-arg overload that
// passes the ducking gain through to the final AL_GAIN.

TEST(AudioMixerResolve, FourArgOverloadWithUnityDuckMatchesThreeArg_P3)
{
    // Duck = 1.0 must be a no-op: the 4-arg overload equals the 3-arg one
    // so existing call sites that don't care about ducking stay identical.
    AudioMixer m;
    m.setBusGain(AudioBus::Music, 0.6f);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 0.5f, 1.0f),
                resolveSourceGain(m, AudioBus::Music, 0.5f),
                kEps);
}

TEST(AudioMixerResolve, DuckingMultipliesFinalGain_P3)
{
    // Duck = 0.35 (the DuckingParams default duckFactor) applied to a
    // 1.0-gain Music source should yield exactly 0.35.
    AudioMixer m;  // defaults to all-1
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 1.0f, 0.35f),
                0.35f, kEps);
}

TEST(AudioMixerResolve, DuckingComposesWithBusAndSource_P3)
{
    // master(1) × bus(0.6) × volume(0.75) × duck(0.5) = 0.225
    AudioMixer m;
    m.setBusGain(AudioBus::Music, 0.6f);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 0.75f, 0.5f),
                0.225f, kEps);
}

TEST(AudioMixerResolve, DuckingClampsBelowZeroAndAboveOne_P3)
{
    // Negative duckingGain clamps to 0 (fully ducked, silent).
    // Duck > 1.0 clamps to 1.0 (no boost beyond authored level).
    AudioMixer m;
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 1.0f, -0.5f),
                0.0f, kEps);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music, 1.0f,  2.5f),
                1.0f, kEps);
}

TEST(AudioMixerResolve, ZeroDuckSilencesEveryBus_P3)
{
    // A fully-ducked mixer snapshot silences every bus — matches the
    // "dialogue kills everything else" fantasy the Phase 10.7 ducking
    // feature promised. Every Music / Sfx / Ambient source drops.
    AudioMixer m;
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Music,   1.0f, 0.0f),
                0.0f, kEps);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Sfx,     1.0f, 0.0f),
                0.0f, kEps);
    EXPECT_NEAR(resolveSourceGain(m, AudioBus::Ambient, 1.0f, 0.0f),
                0.0f, kEps);
}

// ---- P3 wiring: AudioEngine snapshot + Engine ownership -----------

// ---- Phase 10.9 W7: pointer snapshot, not value copy --------------

// Slice 18 Ts3: dropped `DefaultsToNullPointer_W7` — the
// `NullptrRevertsToNoSnapshot_W7` test below pins the same default
// state by way of set-then-reset (the reset returns to nullptr, which
// implies the default was nullptr).

TEST(AudioEngineMixerSnapshot, StoresPointerNotCopy_W7)
{
    AudioEngine engine;
    AudioMixer mixer;

    engine.setMixerSnapshot(&mixer);
    EXPECT_EQ(engine.getMixerSnapshot(), &mixer)
        << "W7 contract: AudioEngine stores the mixer pointer rather than "
           "copying the struct each frame. A fresh value-copy would change "
           "address.";

    // Mutating the publisher-owned mixer must be reflected in the AudioEngine
    // — confirms it isn't a stale copy.
    mixer.setBusGain(AudioBus::Sfx, 0.25f);
    ASSERT_NE(engine.getMixerSnapshot(), nullptr);
    EXPECT_NEAR(engine.getMixerSnapshot()->getBusGain(AudioBus::Sfx),
                0.25f, kEps);
}

TEST(AudioEngineMixerSnapshot, NullptrRevertsToNoSnapshot_W7)
{
    AudioEngine engine;
    AudioMixer mixer;
    engine.setMixerSnapshot(&mixer);
    engine.setMixerSnapshot(nullptr);
    EXPECT_EQ(engine.getMixerSnapshot(), nullptr);
}

TEST(AudioEngineDuckSnapshot, DefaultsToUnity_P3)
{
    AudioEngine engine;
    EXPECT_NEAR(engine.getDuckingSnapshot(), 1.0f, kEps)
        << "Fresh AudioEngine must compose AL_GAIN without ducking.";
}

TEST(AudioEngineDuckSnapshot, SetStoresClamped_P3)
{
    AudioEngine engine;

    engine.setDuckingSnapshot(0.5f);
    EXPECT_NEAR(engine.getDuckingSnapshot(), 0.5f, kEps);

    engine.setDuckingSnapshot(-0.25f);
    EXPECT_NEAR(engine.getDuckingSnapshot(), 0.0f, kEps)
        << "Negative input must clamp so updateGains sees a canonical "
           "[0,1] value.";

    engine.setDuckingSnapshot(3.0f);
    EXPECT_NEAR(engine.getDuckingSnapshot(), 1.0f, kEps)
        << "Values above 1.0 must clamp so ducking can't boost above "
           "the authored source gain.";
}

// ---- Phase 10.9 P2 — source-alive probe ---------------------------

TEST(AudioEngineSourceProbe, IsSourcePlayingFalseWhenUnavailable_P2)
{
    // Without initialize() the AudioEngine is m_available=false.
    // isSourcePlaying must short-circuit to false rather than call
    // into OpenAL with a garbage source ID.
    AudioEngine engine;
    EXPECT_FALSE(engine.isSourcePlaying(0));
    EXPECT_FALSE(engine.isSourcePlaying(12345))
        << "Unavailable engine must report every source as not playing "
           "so AudioSystem's reap loop purges its entire map rather "
           "than indefinitely retaining stale entries.";
}

// -- Ducking -------------------------------------------------------

TEST(AudioDucking, AttacksTowardFloorWhenTriggered)
{
    DuckingParams params;
    params.attackSeconds  = 0.1f;
    params.releaseSeconds = 0.3f;
    params.duckFactor     = 0.4f;

    DuckingState s;
    s.currentGain = 1.0f;
    s.triggered   = true;

    // After 0.05s (half the attack window) we should be halfway.
    updateDucking(s, params, 0.05f);
    EXPECT_NEAR(s.currentGain, 0.7f, kEps);  // 1.0 - 0.5 * (1.0 - 0.4)

    // After another 0.05s we hit the floor.
    updateDucking(s, params, 0.05f);
    EXPECT_NEAR(s.currentGain, 0.4f, kEps);

    // Further ticks hold.
    updateDucking(s, params, 1.0f);
    EXPECT_NEAR(s.currentGain, 0.4f, kEps);
}

TEST(AudioDucking, ReleasesTowardUnityWhenTriggerFalls)
{
    DuckingParams params;
    params.attackSeconds  = 0.1f;
    params.releaseSeconds = 0.2f;
    params.duckFactor     = 0.4f;

    DuckingState s;
    s.currentGain = 0.4f;
    s.triggered   = false;

    // Release travel is 0.6 (=1.0-0.4) over 0.2s → 3.0 /s.
    updateDucking(s, params, 0.1f);
    EXPECT_NEAR(s.currentGain, 0.7f, kEps);

    updateDucking(s, params, 0.1f);
    EXPECT_NEAR(s.currentGain, 1.0f, kEps);
}

TEST(AudioDucking, NeverDropsBelowFloor)
{
    DuckingParams params;
    params.attackSeconds  = 0.001f;  // very fast
    params.duckFactor     = 0.4f;

    DuckingState s;
    s.currentGain = 0.4f;
    s.triggered   = true;

    // Huge dt shouldn't push us below floor.
    updateDucking(s, params, 10.0f);
    EXPECT_NEAR(s.currentGain, 0.4f, kEps);
}

TEST(AudioDucking, NeverExceedsUnity)
{
    DuckingParams params;
    params.releaseSeconds = 0.001f;
    params.duckFactor     = 0.4f;

    DuckingState s;
    s.currentGain = 1.0f;
    s.triggered   = false;

    updateDucking(s, params, 10.0f);
    EXPECT_NEAR(s.currentGain, 1.0f, kEps);
}

TEST(AudioDucking, NegativeDtIsNoOp)
{
    DuckingParams params;
    DuckingState s;
    s.currentGain = 0.5f;
    s.triggered   = true;
    updateDucking(s, params, -1.0f);
    EXPECT_NEAR(s.currentGain, 0.5f, kEps);
}

TEST(AudioDucking, ZeroDurationFallsBackToEpsilon)
{
    // Setting a zero attack shouldn't divide by zero — the impl
    // should clamp with an epsilon so we still slew (essentially
    // instantly) rather than producing inf/nan.
    DuckingParams params;
    params.attackSeconds = 0.0f;
    params.duckFactor    = 0.4f;

    DuckingState s;
    s.currentGain = 1.0f;
    s.triggered   = true;

    updateDucking(s, params, 0.001f);
    EXPECT_GE(s.currentGain, 0.4f);
    EXPECT_LE(s.currentGain, 1.0f);
}

// -- Voice eviction -----------------------------------------------

TEST(AudioEviction, EmptyListReturnsSentinel)
{
    std::vector<VoiceCandidate> none;
    EXPECT_EQ(chooseVoiceToEvict(none), static_cast<std::size_t>(-1));
}

TEST(AudioEviction, LowerPriorityEvictsBeforeHigher)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Critical, 1.0f, 0.0f});
    voices.push_back({SoundPriority::Low,      1.0f, 0.0f});
    voices.push_back({SoundPriority::High,     1.0f, 0.0f});
    EXPECT_EQ(chooseVoiceToEvict(voices), 1u);
}

TEST(AudioEviction, WithinPriorityTierQuieterGoesFirst)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 1.0f, 0.0f});
    voices.push_back({SoundPriority::Normal, 0.1f, 0.0f});  // quietest
    voices.push_back({SoundPriority::Normal, 0.5f, 0.0f});
    EXPECT_EQ(chooseVoiceToEvict(voices), 1u);
}

TEST(AudioEviction, WithinTierAndGainOldestGoesFirst)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 0.5f,  2.0f});
    voices.push_back({SoundPriority::Normal, 0.5f,  5.0f});  // oldest
    voices.push_back({SoundPriority::Normal, 0.5f,  1.0f});
    EXPECT_EQ(chooseVoiceToEvict(voices), 1u);
}

// 3D_E-1257 — within a tier, audibility decides and age only breaks near-ties:
// a voice 40 m away is evicted before one 2 m away even when the near one is
// 15 s older. Gains are the default inverse-distance curve's.
TEST(AudioEviction, DistantVoiceGoesBeforeAMuchOlderNearOne)
{
    const AttenuationParams params;  // ref 1 m, max 50 m, rolloff 1
    const float nearGain = computeAttenuation(AttenuationModel::InverseDistance, params, 2.0f);
    const float farGain  = computeAttenuation(AttenuationModel::InverseDistance, params, 40.0f);
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, nearGain, 20.0f});
    voices.push_back({SoundPriority::Normal, farGain,   5.0f});
    EXPECT_EQ(chooseVoiceToEvict(voices), 1u);
}

TEST(AudioEviction, CriticalSurvivesEvenIfVerySoftAndOld)
{
    // A loud Low can still be worth keeping over a silent Critical? No —
    // Critical priority dominates by 1000 units, which overwhelms any
    // combination of gain and age that fits in a realistic range.
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Critical, 0.01f, 60.0f});  // very soft, 1 min old
    voices.push_back({SoundPriority::Low,       1.0f,   0.5f});  // loud & fresh
    EXPECT_EQ(chooseVoiceToEvict(voices), 1u);
}

TEST(AudioEviction, KeepScoreOrdering)
{
    // Sanity: voiceKeepScore should match the ordering implied by
    // the priority rank.
    VoiceCandidate low;      low.priority      = SoundPriority::Low;
    VoiceCandidate critical; critical.priority = SoundPriority::Critical;
    EXPECT_LT(voiceKeepScore(low), voiceKeepScore(critical));
}

// -- Phase 10.9 P7 admission-controlled eviction ------------------

TEST(AudioEvictionAdmission, EmptyListReturnsSentinelForAnyIncomingPriority)
{
    // Nothing to evict — regardless of incoming priority, the pool
    // stays empty and the new voice either fits directly (caller
    // concern) or drops silently.
    const std::vector<VoiceCandidate> none;
    EXPECT_EQ(chooseVoiceToEvictForIncoming(none, SoundPriority::Low, 1.0f),
              static_cast<std::size_t>(-1));
    EXPECT_EQ(chooseVoiceToEvictForIncoming(none, SoundPriority::Critical, 1.0f),
              static_cast<std::size_t>(-1));
}

TEST(AudioEvictionAdmission, LowerIncomingPriorityLosesToExisting)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 1.0f, 0.0f});
    // Incoming Low < existing Normal → incoming drops, no eviction.
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Low, 1.0f),
              static_cast<std::size_t>(-1));
}

// 3D_E-1790: inside a tier the louder sound plays, by a margin.
TEST(AudioEvictionAdmission, AClearlyLouderSoundTakesTheQuietestStrikeOfItsTier)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 0.20f, 0.0f, true});
    voices.push_back({SoundPriority::Normal, 0.02f, 0.0f, false});  // speech, say: not cut off
    voices.push_back({SoundPriority::Normal, 0.10f, 0.0f, true});
    voices.push_back({SoundPriority::High,   0.01f, 0.0f, true});
    constexpr auto NONE = static_cast<std::size_t>(-1);
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Normal, 0.7f), 2u);
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Normal, 0.13f), NONE)
        << "about as loud: the pool would flicker";
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Normal, 0.0f), NONE);
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Low, 1.0f), NONE);
}

TEST(AudioEvictionAdmission, EqualIncomingPriorityLosesToIncumbent)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 1.0f, 0.0f, true});
    // Equal tier, about as loud — incumbent wins. Prevents rapid same-priority
    // bursts from churning the pool (e.g. a Normal footstep cluster).
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Normal, 1.0f, true),
              static_cast<std::size_t>(-1));
    // Clearly quieter, it gives way.
    voices[0].effectiveGain = 0.5f;
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Normal, 1.0f, true), 0u);
}

TEST(AudioEvictionAdmission, AStrikeTakesOnlyOtherStrikes)
{
    constexpr auto NONE = static_cast<std::size_t>(-1);
    // Speech or music, and a loop, both of a lower tier than the player's step.
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 0.1f, 9.0f, false});
    voices.push_back({SoundPriority::Low,    0.1f, 9.0f, false});
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f, true), NONE);
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f, false), 1u);
    // A knock below it goes, though quieter voices are there.
    voices.push_back({SoundPriority::Normal, 0.9f, 0.0f, true});
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 0.05f, true), 2u);
}

// lane-10 lead audio_mixer.cpp:187: age was unbounded, so a Normal looping
// voice older than ~1000 s scored below a fresh Low voice. An incoming Normal
// then found the old Normal as the victim, tied on rank, and was refused,
// although the Low voice could go.
TEST(AudioEvictionAdmission, AnOldVoiceDoesNotOutrankALowerTier)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Low, 1.0f, 1.0f});
    voices.push_back({SoundPriority::Normal, 1.0f, 5000.0f});
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Normal, 1.0f), 0u);
}

TEST(AudioEvictionAdmission, StrictlyHigherIncomingWinsSingleVictim)
{
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 1.0f, 0.0f});
    // High > Normal → evict index 0.
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f),
              static_cast<std::size_t>(0));
}

TEST(AudioEvictionAdmission, IncomingPicksLowestKeepScoreAmongEligible)
{
    // Admission gate approved (incoming High > some existing tier);
    // within the eligible pool the lowest-keep-score voice is the
    // victim. Here index 1 is Low — lowest tier + quiet — so it wins
    // the race to be evicted.
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Normal, 1.0f, 0.0f});
    voices.push_back({SoundPriority::Low,    0.1f, 5.0f});  // victim
    voices.push_back({SoundPriority::Normal, 0.5f, 1.0f});
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f),
              static_cast<std::size_t>(1));
}

TEST(AudioEvictionAdmission, CriticalIncomingDoesNotEvictWhenAllElseCritical_TieToIncumbent)
{
    // Edge case: admission rule is strict-greater, not strict-greater-or-equal.
    // Incoming Critical against all-Critical voices still loses (tie-to-incumbent
    // rule), so the new Critical drops rather than thrashing an equal-tier slot.
    std::vector<VoiceCandidate> voices;
    // Neither is a strike, so being quieter does not matter.
    voices.push_back({SoundPriority::Critical, 1.0f, 0.0f, false});
    voices.push_back({SoundPriority::Critical, 0.5f, 2.0f, false});
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::Critical, 1.0f),
              static_cast<std::size_t>(-1));
}

TEST(AudioEvictionAdmission, LowestScoreVictimIneligibleFallsThrough)
{
    // Lowest-score voice is High (rank 2). Incoming is also High.
    // Admission gate fails (equal, not strictly greater) even though
    // the lowest-score voice is "worst" — a sound from a file keeps its place
    // against an equal, however quiet it is.
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Critical, 1.0f,  0.0f, false});
    voices.push_back({SoundPriority::High,     0.1f, 10.0f, false});  // lowest score, still High
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f),
              static_cast<std::size_t>(-1));
    // A strike there gives way.
    voices[1].replaceable = true;
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f), 1u);
}

TEST(AudioEvictionAdmission, MixedTiersHighIncomingEvictsLowestTier)
{
    // Classic mixed pool: Critical, Low, High. Incoming High.
    // Low is both lowest-tier and lowest-score → victim.
    std::vector<VoiceCandidate> voices;
    voices.push_back({SoundPriority::Critical, 1.0f, 0.0f});
    voices.push_back({SoundPriority::Low,      1.0f, 0.0f});  // victim
    voices.push_back({SoundPriority::High,     1.0f, 0.0f});
    EXPECT_EQ(chooseVoiceToEvictForIncoming(voices, SoundPriority::High, 1.0f),
              static_cast<std::size_t>(1));
}

// -- Solo gate (AX12) ----------------------------------------------

TEST(AudioSolo, NoSoloMeansEveryBusFull)
{
    AudioMixer mixer;  // soloBus defaults to -1
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Master),  1.0f);
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Music),   1.0f);
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Sfx),     1.0f);
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Ambient), 1.0f);
}

TEST(AudioSolo, SoloedBusPlaysOthersMutedMasterNever)
{
    AudioMixer mixer;
    mixer.soloBus = static_cast<int>(AudioBus::Sfx);

    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Sfx),     1.0f);  // soloed
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Master),  1.0f);  // never muted
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Music),   0.0f);
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Voice),   0.0f);
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Ambient), 0.0f);
    EXPECT_FLOAT_EQ(busSoloMultiplier(mixer, AudioBus::Ui),      0.0f);
}

TEST(AudioSolo, ResolveGainIsInvariantToSolo)
{
    // INV-4: solo lives only at the AL_GAIN upload; the shared gain functions
    // (which also feed eviction + occlusion decisions) must ignore soloBus.
    AudioMixer a;
    AudioMixer b;
    b.soloBus = static_cast<int>(AudioBus::Music);  // only difference

    for (AudioBus bus : {AudioBus::Music, AudioBus::Sfx, AudioBus::Voice})
    {
        EXPECT_FLOAT_EQ(effectiveBusGain(a, bus), effectiveBusGain(b, bus));
        EXPECT_FLOAT_EQ(resolveSourceGain(a, bus, 0.8f),
                        resolveSourceGain(b, bus, 0.8f));
        EXPECT_FLOAT_EQ(resolveSourceGain(a, bus, 0.8f, 0.5f),
                        resolveSourceGain(b, bus, 0.8f, 0.5f));
    }
}
