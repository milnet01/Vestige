// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_reverb_system.cpp
/// @brief ReverbSystem pools a scene's authored zone IRs before the listener
///        reaches a zone, in a bare engine on OpenAL's null device. POSIX only,
///        as the device helper is.
#include "audio/audio_engine.h"
#include "audio/reverb_zone_component.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/system_registry.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/audio_system.h"
#include "systems/reverb_system.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <string>

#ifndef _WIN32

using namespace Vestige;

namespace
{

constexpr float kFrame = 1.0f / 60.0f;

/// A bare engine with an AudioSystem on the null device and an active scene.
struct AudioRig
{
    Engine engine;
    AudioSystem* audio = nullptr;
    Scene* scene = nullptr;
    bool ready = false;

    AudioRig()
    {
        audio = engine.getSystemRegistry().registerSystem<AudioSystem>();
        ready = TestAudio::withNullAudioDriver([this]
        {
            audio->initialize(engine);
            return audio->isAvailable();
        });
        engine.getSceneManager().createScene("audio");
        engine.getSceneManager().setActiveScene("audio");
        scene = engine.getSceneManager().getActiveScene();
    }

    ~AudioRig() { audio->shutdown(); }

    AudioEngine& device() { return audio->getAudioEngine(); }
};

/// A reverb zone `distance` metres from the listener.
void addZone(AudioRig& rig, const std::string& irPath, float distance)
{
    Entity* entity = rig.scene->createEntity("zone");
    entity->transform.position =
        rig.engine.getCamera().getPosition() + glm::vec3(distance, 0.0f, 0.0f);
    entity->update(0.0f);
    entity->addComponent<ReverbZoneComponent>()->irPath = irPath;
}

bool hasConvolution(AudioRig& rig)
{
    return rig.ready
        && rig.device().reverbBackend() == AudioEngine::ReverbBackend::Convolution;
}

}  // namespace

TEST(ReverbSystemPreload, ZoneIrsArePooledOnePerFrameBeforeTheListenerArrives)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("hall_a.wav", 0.2f);
    const auto b = TestAudio::writeTestWav("hall_b.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string(), b.string()});
    addZone(rig, a.string(), 500.0f);
    addZone(rig, "", 550.0f);  // a zone without an IR takes no frame
    addZone(rig, b.string(), 600.0f);

    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    ASSERT_EQ(rig.device().reverbIrCount(), 0u);
    reverb.update(kFrame);
    EXPECT_EQ(rig.device().reverbIrCount(), 1u);
    reverb.update(kFrame);
    EXPECT_EQ(rig.device().reverbIrCount(), 2u);
    EXPECT_FLOAT_EQ(reverb.currentWetGain(), 0.0f) << "the listener is outside every zone";
    reverb.shutdown();
}

TEST(ReverbSystemPreload, ReloadingTheSceneInPlacePoolsItsNewIrs)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("old_hall.wav", 0.2f);
    const auto b = TestAudio::writeTestWav("new_hall.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string(), b.string()});
    addZone(rig, a.string(), 500.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 5; ++i) reverb.update(kFrame);
    ASSERT_EQ(rig.device().reverbIrCount(), 1u);

    addZone(rig, b.string(), 500.0f);
    reverb.onSceneLoad(*rig.scene);
    for (int i = 0; i < 5; ++i) reverb.update(kFrame);
    EXPECT_EQ(rig.device().reverbIrCount(), 2u);
    reverb.shutdown();
}

TEST(ReverbSystemPreload, EnteringAZoneFadesItsReverbIn)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("near_hall.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string()});
    addZone(rig, a.string(), 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    reverb.update(kFrame);
    EXPECT_FLOAT_EQ(reverb.currentWetGain(), 0.0f) << "the swap frame must be dry";
    for (int i = 0; i < 120; ++i) reverb.update(kFrame);
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    reverb.shutdown();
}

#endif  // _WIN32
