// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_voice_eviction.cpp
/// @brief 3D_E-1257 — when the source pool is full, the eviction score reads
///        what the listener hears of each voice: its distance attenuation,
///        and for a component-driven voice the gain composed for it
///        (occlusion, volume, LOD tier). Of two voices in the same tier the
///        one the listener can barely hear goes first. Also pins what the
///        per-frame engine passes leave on a component-driven voice.
///
/// Opens OpenAL Soft's null backend (see audio_device_helpers.h); where no
/// device opens the tests skip. POSIX only, like the other device tests.
#include "audio/audio_engine.h"
#include "audio/audio_mixer.h"
#include "audio/audio_occlusion.h"
#include "audio/audio_source_component.h"
#include "audio/audio_source_state.h"
#include "audio_device_helpers.h"

#include <gtest/gtest.h>

#include <AL/al.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace Vestige;

#ifndef _WIN32

using Vestige::TestAudio::openNullAudioDevice;
using Vestige::TestAudio::writeTestWav;

namespace
{

/// An engine on the null device with the listener at the origin and a
/// one-second looping test clip. Skips the test when no device opens.
class AudioVoiceEviction : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!openNullAudioDevice(m_engine))
        {
            GTEST_SKIP() << "no OpenAL device could be opened";
        }
        m_wav = writeTestWav("vestige_eviction_" + std::string(
            ::testing::UnitTest::GetInstance()->current_test_info()->name()) + ".wav", 1.0f, 1);
        listenAt(glm::vec3(0.0f));
    }

    void TearDown() override
    {
        m_engine.shutdown();
        if (!m_wav.empty())
        {
            std::filesystem::remove(m_wav);
        }
    }

    void listenAt(const glm::vec3& position)
    {
        m_engine.updateListener(position, glm::vec3(0.0f, 0.0f, -1.0f),
                                glm::vec3(0.0f, 1.0f, 0.0f));
    }

    unsigned int play(const glm::vec3& position)
    {
        return m_engine.playSound(m_wav.string(), position, 1.0f, /*loop=*/true,
                                  AudioBus::Sfx, SoundPriority::Low);
    }

    /// Fills every pool slot but the last with a Low-tier voice at @a at.
    void fillAllButOne(const glm::vec3& at)
    {
        for (int i = 0; i < AudioEngine::MAX_SOURCES - 1; ++i)
        {
            ASSERT_NE(play(at), 0u);
        }
    }

    static AudioSourceComponent component()
    {
        AudioSourceComponent comp;
        comp.spatial          = true;
        comp.volume           = 1.0f;
        comp.minDistance      = 1.0f;
        comp.maxDistance      = 50.0f;
        comp.rolloffFactor    = 1.0f;
        comp.attenuationModel = AttenuationModel::InverseDistance;
        return comp;
    }

    /// Plays the newest voice at @a at and drives it as a component would.
    unsigned int playComponentVoice(const AudioSourceComponent& comp, const glm::vec3& at,
                                    AudioLodTier tier = AudioLodTier::Full)
    {
        const unsigned int source = play(at);
        EXPECT_NE(source, 0u);
        m_engine.applySourceState(source,
            composeAudioSourceAlState(comp, at, AudioMixer{}, 1.0f, glm::vec3(0.0f),
                                      AirAbsorptionParams{}, tier));
        return source;
    }

    AudioEngine m_engine;
    std::filesystem::path m_wav;
};

const glm::vec3 kNear(0.0f, 0.0f, -2.0f);
const glm::vec3 kFar(0.0f, 0.0f, -40.0f);

}  // namespace

TEST_F(AudioVoiceEviction, DistantVoiceIsEvictedBeforeANearOne)
{
    fillAllButOne(kNear);
    // The newest voice, so age alone would keep it: 40 m away it is
    // attenuated to 1/40 under the default inverse-distance curve.
    const unsigned int far = play(kFar);
    ASSERT_NE(far, 0u);
    EXPECT_EQ(m_engine.acquireSource(SoundPriority::High), far)
        << "a near voice was evicted before the distant one";
}

TEST_F(AudioVoiceEviction, DistancesFollowTheListener)
{
    fillAllButOne(kNear);
    const unsigned int placed = play(kFar);
    ASSERT_NE(placed, 0u);
    // The listener walks to the once-distant voice: now the others are far.
    listenAt(kFar + glm::vec3(0.0f, 0.0f, 1.0f));
    const unsigned int granted = m_engine.acquireSource(SoundPriority::High);
    EXPECT_NE(granted, placed) << "the voice next to the listener was evicted";
    EXPECT_NE(granted, 0u);
}

TEST_F(AudioVoiceEviction, OccludedVoiceIsEvictedBeforeAClearOne)
{
    fillAllButOne(kNear);
    AudioSourceComponent comp = component();
    comp.occlusionMaterial = AudioOcclusionMaterialPreset::Concrete;
    comp.occlusionFraction = 1.0f;
    const unsigned int walled = playComponentVoice(comp, kNear);
    EXPECT_EQ(m_engine.acquireSource(SoundPriority::High), walled)
        << "a clear voice was evicted before the occluded one";
}

TEST_F(AudioVoiceEviction, MutedVoiceIsEvictedBeforeAnAudibleOne)
{
    fillAllButOne(kNear);
    const unsigned int muted = playComponentVoice(component(), kNear, AudioLodTier::Mute);
    EXPECT_EQ(m_engine.acquireSource(SoundPriority::High), muted)
        << "an audible voice was evicted before the LOD-muted one";
}

TEST_F(AudioVoiceEviction, QuietComponentVoiceIsEvictedBeforeALoudOne)
{
    fillAllButOne(kNear);
    AudioSourceComponent comp = component();
    comp.volume = 0.02f;  // turned down after it started
    const unsigned int quiet = playComponentVoice(comp, kNear);
    EXPECT_EQ(m_engine.acquireSource(SoundPriority::High), quiet)
        << "the component's current volume was not scored";
}

TEST_F(AudioVoiceEviction, DistantVoiceDroppedTo2DIsEvictedBeforeANearOne)
{
    fillAllButOne(kNear);
    const unsigned int dropped = playComponentVoice(component(), kFar, AudioLodTier::Drop2D);
    EXPECT_EQ(m_engine.acquireSource(SoundPriority::High), dropped)
        << "a voice dropped to 2D scored as if it were next to the listener";
}

// The engine's per-frame gain pass runs before AudioSystem pushes each
// component's state; it must not put back a gain without the component's
// occlusion and mute, which OpenAL could play until the push lands.
TEST_F(AudioVoiceEviction, UpdateGainsKeepsAComponentVoicesComposedGain)
{
    const unsigned int muted = playComponentVoice(component(), kNear, AudioLodTier::Mute);
    ASSERT_NE(muted, 0u);
    m_engine.updateGains();
    ALfloat gain = -1.0f;
    alGetSourcef(muted, AL_GAIN, &gain);
    EXPECT_FLOAT_EQ(gain, 0.0f) << "updateGains overwrote the composed (muted) gain";
}

// A pooled source handed to a plain sound is the engine's again: updateGains
// sets its gain, whatever the component voice that used it before was.
TEST_F(AudioVoiceEviction, ReusedSlotIsNoLongerComponentDriven)
{
    const unsigned int first = playComponentVoice(component(), kNear, AudioLodTier::Mute);
    ASSERT_NE(first, 0u);
    m_engine.stopSound(first);
    const unsigned int reused = play(kNear);
    ASSERT_EQ(reused, first) << "the freed slot was not the one reused";
    alSourcef(reused, AL_GAIN, 0.25f);
    m_engine.updateGains();
    ALfloat gain = 0.0f;
    alGetSourcef(reused, AL_GAIN, &gain);
    EXPECT_FLOAT_EQ(gain, 1.0f) << "updateGains still skipped the reused source";
}

TEST_F(AudioVoiceEviction, SetDistanceModelKeepsAComponentVoicesOwnCurve)
{
    AudioSourceComponent comp = component();
    comp.attenuationModel = AttenuationModel::Linear;
    const unsigned int voice = playComponentVoice(comp, kNear);
    const unsigned int plain = play(kNear);
    ASSERT_NE(plain, 0u);
    m_engine.setDistanceModel(AttenuationModel::Exponential);
    ALint model = 0;
    alGetSourcei(voice, AL_DISTANCE_MODEL, &model);
    EXPECT_EQ(model, AL_LINEAR_DISTANCE_CLAMPED) << "the component's own curve was replaced";
    alGetSourcei(plain, AL_DISTANCE_MODEL, &model);
    EXPECT_EQ(model, AL_EXPONENT_DISTANCE_CLAMPED) << "a plain voice did not follow the engine curve";
}

#endif
