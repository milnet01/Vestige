// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_distance_model.cpp
/// @brief 3D_E-1057 (D-14) — a source's attenuation curve reaches OpenAL.
///
/// The Inspector's "Attenuation" combo stored a model that nothing used.
/// applySourceState now sets the source's own distance model.
///
/// Opens OpenAL's null device; skips where none opens. POSIX only.

#include "audio/audio_engine.h"
#include "audio/audio_source_state.h"
#include "audio_device_helpers.h"

#include <gtest/gtest.h>
#include <AL/al.h>
#include <AL/alext.h>

#include <filesystem>

namespace Vestige::AudioDistanceModel::Test
{

#ifndef _WIN32
TEST(AudioDistanceModel, SourceStateSetsTheSourcesCurve_1057)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav("vestige_distance_model.wav", 0.5f, 1);
    const unsigned int source = engine.playSoundSpatial(
        wav.string(), glm::vec3(3.0f, 0.0f, 0.0f), AttenuationParams{}, 1.0f, true);
    ASSERT_NE(source, 0u);

    AudioSourceAlState state;
    state.attenuationModel = AttenuationModel::Linear;
    engine.applySourceState(source, state);

    ALint model = 0;
    alGetSourcei(source, AL_DISTANCE_MODEL, &model);
    EXPECT_EQ(model, alDistanceModelFor(AttenuationModel::Linear))
        << "the source kept the default curve";
    EXPECT_EQ(alIsEnabled(AL_SOURCE_DISTANCE_MODEL), AL_TRUE)
        << "per-source curves are ignored unless AL_SOURCE_DISTANCE_MODEL is on";

    state.attenuationModel = AttenuationModel::Exponential;
    engine.applySourceState(source, state);
    alGetSourcei(source, AL_DISTANCE_MODEL, &model);
    EXPECT_EQ(model, alDistanceModelFor(AttenuationModel::Exponential));

    engine.stopSound(source);
    std::filesystem::remove(wav);
}

// A plain sound that no component drives follows the engine-wide curve.
TEST(AudioDistanceModel, PlainSoundFollowsEngineWideCurve_1057)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav("vestige_distance_model2.wav", 0.5f, 1);
    engine.setDistanceModel(AttenuationModel::Exponential);
    const unsigned int source = engine.playSound2D(wav.string(), 1.0f, AudioBus::Sfx,
                                                   SoundPriority::Normal, true);
    ASSERT_NE(source, 0u);
    ALint model = 0;
    alGetSourcei(source, AL_DISTANCE_MODEL, &model);
    EXPECT_EQ(model, alDistanceModelFor(AttenuationModel::Exponential));
    engine.stopSound(source);
    std::filesystem::remove(wav);
}
#endif

}  // namespace Vestige::AudioDistanceModel::Test
