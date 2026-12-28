// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_systems_engine.cpp
/// @brief What the audio systems do frame by frame in a bare engine on
///        OpenAL's null device: a caption shown once per failing clip, rays
///        only for sounds with a voice, strikes synthesised only when heard,
///        and no copying of ambient zones. POSIX only, as the device helper is.
#include "alloc_counter.h"
#include "audio/ambient_zone_component.h"
#include "audio/audio_engine.h"
#include "audio/audio_source_component.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "core/system_registry.h"
#include "physics/collision_event.h"
#include "physics/physics_world.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/ambient_system.h"
#include "systems/audio_occlusion_system.h"
#include "systems/audio_system.h"
#include "systems/impact_audio_system.h"
#include "test_helpers.h"
#include "utils/aabb.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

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

/// Fills every voice that a sound from a file may have with a looping one that
/// nothing may evict.
std::vector<unsigned int> fillVoices(AudioEngine& device, const std::string& wav)
{
    std::vector<unsigned int> sources;
    for (int i = 0; i < AudioEngine::MAX_SOURCES; ++i)
    {
        sources.push_back(device.playSound2D(wav, 1.0f, AudioBus::Sfx,
                                             SoundPriority::Critical, true));
    }
    return sources;
}

/// Fills the voices kept for strikes, with loud ones.
void fillStrikeVoices(AudioEngine& device)
{
    for (int i = 0; i < AudioEngine::STRIKE_SOURCES; ++i)
    {
        ASSERT_NE(device.playSynth(SurfaceMaterial::Stone, 12.0f, glm::vec3(0.0f)), 0u);
    }
}

/// The samples the mix monitor holds for the Sfx bus after this frame.
std::vector<float> sfxSamples(AudioEngine& device)
{
    device.mixMonitor().flushFrame();
    const MixMonitorRing ring = device.mixMonitor().ring(AudioBus::Sfx);
    return {ring.data(), ring.data() + ring.size()};
}

}  // namespace

// --- Captions of a clip that cannot start (3D_E-1192) ------------------------

TEST(AudioCaptionRetry, FailingSceneSourceShowsItsCaptionOnce)
{
    AudioRig rig;
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    std::vector<std::string> captions;
    rig.device().setCaptionAnnouncer([&](const std::string& c) { captions.push_back(c); });
    auto* source = rig.scene->createEntity("source")->addComponent<AudioSourceComponent>();
    source->clipPath = "/nonexistent/first.wav";
    source->autoPlay = true;

    for (int i = 0; i < 300; ++i) rig.audio->update(kFrame);
    EXPECT_EQ(captions, std::vector<std::string>{"/nonexistent/first.wav"});

    source->clipPath = "/nonexistent/second.wav";
    source->spatial = false;
    for (int i = 0; i < 300; ++i) rig.audio->update(kFrame);
    EXPECT_EQ(captions, (std::vector<std::string>{"/nonexistent/first.wav",
                                                  "/nonexistent/second.wav"}));
}

TEST(AudioCaptionRetry, FailingAmbientBedShowsItsCaptionOnce)
{
    AudioRig rig;
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    AmbientSystem ambient;
    ambient.initialize(rig.engine);
    int captions = 0;
    rig.device().setCaptionAnnouncer([&](const std::string&) { ++captions; });
    Entity* entity = rig.scene->createEntity("zone");
    entity->transform.position = rig.engine.getCamera().getPosition();
    entity->addComponent<AmbientZoneComponent>()->zone.clipPath = "/nonexistent/wind.wav";
    entity->update(0.0f);

    for (int i = 0; i < 1200; ++i) ambient.update(kFrame);
    EXPECT_EQ(captions, 1);
    ambient.shutdown();
}

// --- Strikes (3D_E-1193) -----------------------------------------------------

TEST(SynthStrikeVoices, NothingIsSynthesisedWhenNoVoiceIsToBeHad)
{
    AudioEngine device;
    if (!TestAudio::openNullAudioDevice(device)) GTEST_SKIP() << "no OpenAL device could be opened";
    const auto wav = TestAudio::writeTestWav("full_pool.wav", 1.0f);
    Testing::ScopedTempFiles files({wav.string()});
    for (unsigned int source : fillVoices(device, wav.string())) ASSERT_NE(source, 0u);

    fillStrikeVoices(device);
    const auto synthesised = device.synthesisCount();

    Logger::clearEntries();
    EXPECT_EQ(device.playSynth(SurfaceMaterial::Stone, 5.0f, glm::vec3(0.0f), 1.0f), 0u);
    EXPECT_EQ(device.playSynth(SurfaceMaterial::Stone, 5.0f, glm::vec3(0.0f), 1.0f), 0u);
    EXPECT_EQ(device.synthesisCount(), synthesised) << "synthesised a strike nobody can hear";
    const auto entries = Logger::getEntries();
    EXPECT_EQ(std::count_if(entries.begin(), entries.end(), [](const LogEntry& entry)
                            { return entry.message.find("was not played") != std::string::npos; }), 1)
        << "the log says once that strikes are dropped";
    device.shutdown();
}

// 3D_E-1790: with a file sound in every voice, the player walked in silence.
TEST(SynthStrikeVoices, SoundsFromFilesLeaveAFewVoicesToStrikes)
{
    AudioEngine device;
    if (!TestAudio::openNullAudioDevice(device)) GTEST_SKIP() << "no OpenAL device could be opened";
    const auto wav = TestAudio::writeTestWav("files_pool.wav", 1.0f);
    Testing::ScopedTempFiles files({wav.string()});
    // The first strikes take voices of their own, so every file sound fits.
    fillStrikeVoices(device);
    const std::vector<unsigned int> kept = fillVoices(device, wav.string());
    for (unsigned int source : kept) ASSERT_NE(source, 0u);
    EXPECT_EQ(device.playSound2D(wav.string(), 1.0f, AudioBus::Sfx, SoundPriority::Critical), 0u)
        << "a file sound took a voice that is kept for strikes";
    EXPECT_NE(device.playSynth(SurfaceMaterial::Stone, 14.0f, glm::vec3(0.0f), 1.0f, AudioBus::Sfx,
                               SoundPriority::High), 0u) << "the player's step is not heard";
    for (const unsigned int source : kept)
    {
        EXPECT_TRUE(device.isSourcePlaying(source)) << "cut off by a strike";
    }
    device.shutdown();
}

// 3D_E-1790: with the pool full of faint knocks, a crash beside the listener
// was not heard.
TEST(SynthStrikeVoices, TheLoudestHitPlaysWhenThePoolIsFull)
{
    AudioEngine device;
    if (!TestAudio::openNullAudioDevice(device)) GTEST_SKIP() << "no OpenAL device could be opened";
    const glm::vec3 distant(0.0f, 0.0f, -20.0f);
    for (int i = 0; i < AudioEngine::MAX_SOURCES + AudioEngine::STRIKE_SOURCES; ++i)
    {
        ASSERT_NE(device.playSynth(SurfaceMaterial::Stone, 3.0f, distant), 0u);
    }
    EXPECT_EQ(device.playSynth(SurfaceMaterial::Stone, 3.0f, distant), 0u) << "one more knock like them";
    EXPECT_NE(device.playSynth(SurfaceMaterial::Stone, 12.0f, glm::vec3(0.0f, 0.0f, -1.0f)), 0u)
        << "the loudest hit of all is lost";
    device.shutdown();
}

TEST(SynthStrikeVoices, AStrikeCutsOffNothingButStrikes)
{
    AudioEngine device;
    if (!TestAudio::openNullAudioDevice(device)) GTEST_SKIP() << "no OpenAL device could be opened";
    const auto wav = TestAudio::writeTestWav("low_pool.wav", 5.0f);
    Testing::ScopedTempFiles files({wav.string()});
    const glm::vec3 distant(0.0f, 0.0f, -20.0f);
    fillStrikeVoices(device);
    const unsigned int knock = device.playSynth(SurfaceMaterial::Stone, 3.0f, distant);
    ASSERT_NE(knock, 0u);
    // A line of speech, a bell a script rings, a loop.
    std::vector<unsigned int> kept = {
        device.playSound2D(wav.string(), 0.1f, AudioBus::Voice, SoundPriority::Normal),
        device.playSound2D(wav.string(), 0.1f, AudioBus::Sfx, SoundPriority::Normal)};
    while (static_cast<int>(kept.size()) + 1 < AudioEngine::MAX_SOURCES)
    {
        kept.push_back(device.playSound2D(wav.string(), 0.1f, AudioBus::Sfx, SoundPriority::Low, true));
    }
    const auto step = [&device]
    {
        return device.playSynth(SurfaceMaterial::Stone, 12.0f, glm::vec3(0.0f), 1.0f, AudioBus::Sfx,
                                SoundPriority::High);
    };
    EXPECT_EQ(step(), knock) << "the player's step takes the knock's place";
    for (int i = 0; i < AudioEngine::STRIKE_SOURCES; ++i) EXPECT_NE(step(), 0u);
    EXPECT_EQ(step(), 0u) << "and nothing else";
    EXPECT_EQ(device.playSynth(SurfaceMaterial::Stone, 12.0f, glm::vec3(0.0f)), 0u);
    for (const unsigned int source : kept)
    {
        EXPECT_TRUE(source != 0 && device.isSourcePlaying(source)) << "cut off";
    }
    device.shutdown();
}

TEST(SynthStrikeVoices, AStrikeSoundsTheSameWhetherOrNotAnEarlierOneFoundAVoice)
{
    const auto wav = TestAudio::writeTestWav("replay.wav", 1.0f);
    Testing::ScopedTempFiles files({wav.string()});
    // The second strike's samples; the first is dropped when `dropFirst`.
    const auto secondStrike = [&](bool dropFirst, std::vector<float>& out)
    {
        AudioEngine device;
        if (!TestAudio::openNullAudioDevice(device)) return false;
        fillStrikeVoices(device);
        std::vector<unsigned int> voices;
        if (dropFirst) voices = fillVoices(device, wav.string());
        const unsigned int first =
            device.playSynth(SurfaceMaterial::Sand, 5.0f, glm::vec3(0.0f), 1.0f);
        EXPECT_EQ(first == 0, dropFirst);
        for (unsigned int source : voices) device.stopSound(source);
        device.setMixMonitorActive(true);
        EXPECT_NE(device.playSynth(SurfaceMaterial::Sand, 5.0f, glm::vec3(0.0f), 1.0f), 0u);
        out = sfxSamples(device);
        device.shutdown();
        return true;
    };
    std::vector<float> played, dropped;
    if (!secondStrike(false, played) || !secondStrike(true, dropped))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    ASSERT_FALSE(played.empty());
    EXPECT_TRUE(played == dropped) << "the strike depends on whether a voice was free";
}

TEST(ImpactBurst, OnlyTheLoudestFewOfAFrameAreSynthesised)
{
    AudioRig rig;
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    ImpactAudioSystem impacts;
    impacts.initialize(rig.engine);
    for (int i = 0; i < 20; ++i)
    {
        CollisionEvent hit;
        hit.approachSpeed = 5.0f;
        hit.matA = SurfaceMaterial::Stone;
        rig.engine.getEventBus().publish(hit);
    }
    impacts.update(kFrame);
    EXPECT_EQ(rig.device().synthesisCount(), kMaxImpactsPerFrame);

    impacts.update(kFrame);
    EXPECT_EQ(rig.device().synthesisCount(), kMaxImpactsPerFrame) << "an impact sounded twice";
    impacts.shutdown();
}

TEST(ImpactBurst, AFarHitIsQuieterThanANearOne)
{
    AudioEngine device;
    EXPECT_GT(device.synthLoudnessAt(5.0f, glm::vec3(2.0f, 0.0f, 0.0f)),
              device.synthLoudnessAt(5.0f, glm::vec3(30.0f, 0.0f, 0.0f)));
    EXPECT_GT(device.synthLoudnessAt(8.0f, glm::vec3(2.0f, 0.0f, 0.0f)),
              device.synthLoudnessAt(1.0f, glm::vec3(2.0f, 0.0f, 0.0f)));
}

// --- Occlusion rays (3D_E-1295) ----------------------------------------------

TEST(AudioOcclusionVoices, OnlySoundsWithAVoiceAreMeasured)
{
    AudioRig rig;
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    PhysicsWorld& physics = rig.engine.getPhysicsWorld();
    ASSERT_TRUE(physics.initialize());
    AudioOcclusionSystem occlusion;
    occlusion.initialize(rig.engine);

    // A wall between the listener and both sources.
    const glm::vec3 listener = rig.engine.getCamera().getPosition();
    physics.createStaticBody(new JPH::BoxShape(JPH::Vec3(20.0f, 20.0f, 0.5f)),
                             listener + glm::vec3(0.0f, 0.0f, 5.0f));
    const auto wav = TestAudio::writeTestWav("behind_wall.wav", 1.0f);
    Testing::ScopedTempFiles files({wav.string()});
    const auto add = [&](const char* name, bool autoPlay)
    {
        Entity* entity = rig.scene->createEntity(name);
        entity->transform.position = listener + glm::vec3(0.0f, 0.0f, 10.0f);
        entity->update(0.0f);
        auto* source = entity->addComponent<AudioSourceComponent>();
        source->clipPath = wav.string();
        source->autoPlay = autoPlay;
        source->loop = true;
        return source;
    };
    const AudioSourceComponent* playing = add("playing", true);
    const AudioSourceComponent* idle = add("idle", false);

    occlusion.update(kFrame);
    EXPECT_FLOAT_EQ(playing->occlusionFraction, 1.0f)
        << "a sound that starts behind a wall must start muffled";
    rig.audio->update(kFrame);
    for (int i = 0; i < 30; ++i)
    {
        occlusion.update(kFrame);
        rig.audio->update(kFrame);
    }
    EXPECT_FLOAT_EQ(playing->occlusionFraction, 1.0f);
    EXPECT_FLOAT_EQ(idle->occlusionFraction, 0.0f) << "rays were cast for a silent source";

    // EDIT mode silences the scene, so nothing is measured there.
    rig.engine.getEventBus().publish(ScenePlaybackChangedEvent(false));
    for (int i = 0; i < 300; ++i) occlusion.update(kFrame);
    EXPECT_LT(playing->occlusionFraction, 0.01f);
    occlusion.shutdown();
}

// A radio, say: the static box its mesh gets blocked its own sound (3D_E-1469).
TEST(AudioOcclusionVoices, ASoundOnASolidObjectIsNotMuffledByIt)
{
    AudioRig rig;
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    ASSERT_TRUE(rig.engine.getPhysicsWorld().initialize());
    const auto wav = TestAudio::writeTestWav("radio.wav", 2.0f);
    Testing::ScopedTempFiles files({wav.string()});
    AudioOcclusionSystem occlusion;
    occlusion.initialize(rig.engine);

    const glm::vec3 listener = rig.engine.getCamera().getPosition();
    const auto addSolid = [&](const char* name, const glm::vec3& offset)
    {
        Entity* entity = rig.scene->createEntity(name);
        entity->transform.position = listener + offset;
        entity->addComponent<MeshRenderer>()->setBounds(
            AABB::fromCenterSize(glm::vec3(0.0f), glm::vec3(1.0f)));
        return entity;
    };
    auto* radio = addSolid("radio", glm::vec3(6.0f, 0.0f, 0.0f))
        ->addComponent<AudioSourceComponent>();
    auto* behindDoor = rig.scene->createEntity("behind");
    behindDoor->transform.position = listener + glm::vec3(0.0f, 0.0f, 9.0f);
    auto* muffled = behindDoor->addComponent<AudioSourceComponent>();
    addSolid("door", glm::vec3(0.0f, 0.0f, 5.0f));
    for (AudioSourceComponent* source : {radio, muffled})
    {
        source->clipPath = wav.string();
        source->autoPlay = true;
        source->loop = true;
    }
    rig.scene->update(0.0f);

    for (int i = 0; i < 90; ++i)
    {
        rig.engine.syncPhysicsToScene(*rig.scene);  // the boxes come once the scene settles
        occlusion.update(kFrame);
        rig.audio->update(kFrame);
    }
    EXPECT_FLOAT_EQ(radio->occlusionFraction, 0.0f) << "the radio muffles itself";
    EXPECT_GT(muffled->occlusionFraction, 0.9f) << "the door blocks nothing";
    occlusion.shutdown();
}

// --- Ambient zones (3D_E-1295) -----------------------------------------------

TEST(AmbientSystemAllocations, ZoneTextIsNotCopiedEachFrame)
{
    AudioRig rig;
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    AmbientSystem ambient;
    ambient.initialize(rig.engine);
    Entity* entity = rig.scene->createEntity("zone");
    entity->transform.position = glm::vec3(5000.0f, 0.0f, 0.0f);  // out of hearing
    entity->update(0.0f);
    auto* zone = entity->addComponent<AmbientZoneComponent>();

    const auto allocationsWith = [&](const std::string& clip)
    {
        zone->zone.clipPath = clip;
        ambient.update(kFrame);
        ambient.update(kFrame);
        Vestige::Test::AllocationCounter counter;
        ambient.update(kFrame);
        return counter.count();
    };
    const std::size_t shortPath = allocationsWith("a.wav");
    const std::size_t longPath = allocationsWith(std::string(200, 'w') + ".wav");
    EXPECT_EQ(longPath, shortPath) << "a frame copies the clip path";
    ambient.shutdown();
}

#endif  // _WIN32
