// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_playback_edit_silence.cpp
/// @brief The scene is silent while the editor is in EDIT mode: scene sound
///        runs only in PLAY, and leaving PLAY stops it.
///
/// The audio-source tests open OpenAL's null device; they skip where none
/// opens, and are POSIX only like the device helper.

#include "audio/audio_engine.h"
#include "audio/audio_music.h"
#include "audio/audio_music_player.h"
#include "audio/audio_source_component.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "core/system_registry.h"
#include "editor/editor.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/ambient_system.h"
#include "systems/audio_system.h"
#include "systems/music_system.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

void announce(Engine& engine, bool playing)
{
    engine.getEventBus().publish(ScenePlaybackChangedEvent(playing));
}

}  // namespace

#ifndef _WIN32

namespace
{

/// A bare engine, an AudioSystem on the null device, and a scene holding one
/// looping autoPlay source.
struct AutoPlayRig
{
    Engine engine;
    AudioSystem audio;
    std::filesystem::path wav;
    std::uint32_t entityId = 0;
    bool ready = false;

    AutoPlayRig()
    {
        const bool available = TestAudio::withNullAudioDriver([this]
        {
            audio.initialize(engine);
            return audio.isAvailable();
        });
        if (!available)
        {
            return;
        }
        wav = TestAudio::writeTestWav("vestige_edit_silence.wav", 2.0f);
        engine.getSceneManager().createScene("edit_silence");
        engine.getSceneManager().setActiveScene("edit_silence");
        Entity* entity =
            engine.getSceneManager().getActiveScene()->createEntity("source");
        auto* comp = entity->addComponent<AudioSourceComponent>();
        comp->clipPath = wav.string();
        comp->autoPlay = true;
        comp->loop = true;
        comp->spatial = false;
        entityId = entity->getId();
        ready = true;
    }

    ~AutoPlayRig()
    {
        audio.shutdown();
        if (!wav.empty())
        {
            std::filesystem::remove(wav);
        }
    }

    bool tracked() const { return audio.activeSources().count(entityId) == 1; }

    bool playing() const
    {
        const auto it = audio.activeSources().find(entityId);
        return it != audio.activeSources().end()
            && audio.getAudioEngine().isSourcePlaying(it->second.source);
    }
};

}  // namespace

TEST(ScenePlayback, AutoPlayWaitsForPlay_EditSilence)
{
    AutoPlayRig rig;
    if (!rig.ready)
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }

    announce(rig.engine, false);
    for (int frame = 0; frame < 3; ++frame)
    {
        rig.audio.update(1.0f / 60.0f);
    }
    EXPECT_FALSE(rig.audio.isScenePlaying());
    EXPECT_FALSE(rig.tracked()) << "an autoPlay source started in EDIT mode";

    announce(rig.engine, true);
    rig.audio.update(1.0f / 60.0f);
    EXPECT_TRUE(rig.tracked());
    EXPECT_TRUE(rig.playing());
}

TEST(ScenePlayback, LeavingPlayStopsSoundsAndRearmsAutoPlay_EditSilence)
{
    AutoPlayRig rig;
    if (!rig.ready)
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }

    rig.audio.update(1.0f / 60.0f);
    ASSERT_TRUE(rig.playing());

    // The sources themselves: the tracker forgets the first and never knew the
    // second. It loops so that it cannot end by itself during the test.
    AudioEngine& audio = rig.audio.getAudioEngine();
    const unsigned int autoPlayed = rig.audio.activeSources().at(rig.entityId).source;
    const unsigned int untracked = audio.playSound2D(
        rig.wav.string(), 1.0f, AudioBus::Sfx, SoundPriority::Normal, /*loop*/ true);
    ASSERT_TRUE(audio.isSourcePlaying(untracked));

    announce(rig.engine, false);
    EXPECT_FALSE(rig.tracked()) << "the start tracker kept the stopped source";
    EXPECT_FALSE(audio.isSourcePlaying(autoPlayed));
    EXPECT_FALSE(audio.isSourcePlaying(untracked)) << "a sound no entity owns played on";
    rig.audio.update(1.0f / 60.0f);
    EXPECT_FALSE(rig.tracked());

    announce(rig.engine, true);
    rig.audio.update(1.0f / 60.0f);
    EXPECT_TRUE(rig.tracked()) << "the second PLAY did not restart autoPlay";
    EXPECT_TRUE(rig.playing());
}

#endif

TEST(ScenePlayback, AmbientClockHoldsWhileEditing_EditSilence)
{
    Engine engine;
    engine.getSystemRegistry().registerSystem<AudioSystem>();  // AmbientSystem borrows its engine
    AmbientSystem ambient;
    ASSERT_TRUE(ambient.initialize(engine));
    ambient.setHourOfDay(12.0f);
    ambient.setHoursPerMinute(60.0f);  // one in-game hour per second

    announce(engine, false);
    ambient.update(1.0f);
    EXPECT_FLOAT_EQ(ambient.hourOfDay(), 12.0f);

    announce(engine, true);
    ambient.update(1.0f);
    EXPECT_FLOAT_EQ(ambient.hourOfDay(), 13.0f);
    ambient.shutdown();
}

TEST(ScenePlayback, EditorPublishesModeChanges_EditSilence)
{
    EventBus bus;
    std::vector<bool> seen;
    bus.subscribe<ScenePlaybackChangedEvent>(
        [&seen](const ScenePlaybackChangedEvent& e) { seen.push_back(e.playing); });

    Editor editor;
    editor.setMode(EditorMode::PLAY);  // no bus yet: nothing is announced
    EXPECT_TRUE(seen.empty());

    editor.setEventBus(&bus);          // announces the current mode
    ASSERT_EQ(seen.size(), 1u);
    EXPECT_TRUE(seen[0]);

    editor.setMode(EditorMode::EDIT);
    ASSERT_EQ(seen.size(), 2u);
    EXPECT_FALSE(seen[1]);

    editor.toggleMode();
    ASSERT_EQ(seen.size(), 3u);
    EXPECT_TRUE(seen[2]);
}

namespace
{

/// A headless music player (no device: the play state still advances) and a
/// MusicSystem following the engine's bus.
struct MusicRig
{
    Engine engine;
    AudioEngine audioEngine;
    AudioMusicPlayer player{audioEngine};
    MusicSystem music{player};
    bool ready = false;

    MusicRig()
    {
        const std::string clip =
            std::string(VESTIGE_AUDIO_FIXTURES_DIR) + "/music_loop_test.ogg";
        ready = player.loadLayer(MusicLayer::Ambient, clip)
             && player.loadLayer(MusicLayer::Tension, clip)
             && music.initialize(engine);
    }

    ~MusicRig() { music.shutdown(); }
};

}  // namespace

TEST(ScenePlayback, EditStopsMusicAndPlayResumesTheSameLayers_EditSilence)
{
    MusicRig rig;
    ASSERT_TRUE(rig.ready);
    rig.player.playLayer(MusicLayer::Ambient);  // Tension loaded, not playing

    announce(rig.engine, false);
    EXPECT_FALSE(rig.player.isLayerPlaying(MusicLayer::Ambient));

    announce(rig.engine, true);
    EXPECT_TRUE(rig.player.isLayerPlaying(MusicLayer::Ambient))
        << "PLAY did not resume the layer EDIT stopped";
    EXPECT_FALSE(rig.player.isLayerPlaying(MusicLayer::Tension))
        << "PLAY started a layer that was not playing before";
}

TEST(ScenePlayback, MusicMixAndStingersDoNotOutliveTheirSceneOrPlay)
{
    MusicRig rig;
    ASSERT_TRUE(rig.ready);
    const auto script = [&rig]
    {
        rig.music.setIntensity(0.8f);
        rig.music.setSilence(1.0f);
        MusicStinger stinger;
        stinger.clipPath = "audio/music/hit.ogg";
        stinger.delaySeconds = 5.0f;
        rig.music.playStinger(stinger);
    };

    script();
    announce(rig.engine, false);
    EXPECT_FLOAT_EQ(rig.music.getIntensity(), 0.0f) << "after Stop";
    EXPECT_FLOAT_EQ(rig.music.getSilence(), 0.0f) << "after Stop";
    EXPECT_EQ(rig.player.getPendingStingerCount(), 0u) << "after Stop";

    announce(rig.engine, true);
    script();
    Scene next("next");
    rig.music.onSceneLoad(next);
    rig.player.clearAllLayers();  // as every scene load does
    EXPECT_FLOAT_EQ(rig.music.getIntensity(), 0.0f) << "after a scene load";
    EXPECT_FLOAT_EQ(rig.music.getSilence(), 0.0f) << "after a scene load";
    EXPECT_EQ(rig.player.getPendingStingerCount(), 0u) << "after a scene load";
}

TEST(ScenePlayback, PlayRestartsMusicThatHadPlayedToItsEnd)
{
    MusicRig rig;
    ASSERT_TRUE(rig.ready);
    rig.player.setLayerLooping(MusicLayer::Ambient, false);
    rig.player.playLayer(MusicLayer::Ambient);
    for (int i = 0; i < 40 && rig.player.isLayerPlaying(MusicLayer::Ambient); ++i)
    {
        rig.music.update(0.05f);
    }
    ASSERT_TRUE(rig.player.isLayerFinished(MusicLayer::Ambient));

    announce(rig.engine, false);
    announce(rig.engine, true);
    EXPECT_TRUE(rig.player.isLayerPlaying(MusicLayer::Ambient));
}

TEST(ScenePlayback, MusicStartedWhileEditingWaitsForPlay_EditSilence)
{
    MusicRig rig;
    ASSERT_TRUE(rig.ready);
    announce(rig.engine, false);

    rig.player.playLayer(MusicLayer::Ambient);  // a scene loaded in EDIT mode
    rig.music.update(1.0f / 60.0f);
    EXPECT_FALSE(rig.player.isLayerPlaying(MusicLayer::Ambient));

    announce(rig.engine, true);
    EXPECT_TRUE(rig.player.isLayerPlaying(MusicLayer::Ambient));
}
