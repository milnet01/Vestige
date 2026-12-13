// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_panel.cpp
/// @brief Non-GL tests for the editor AudioPanel — open/close
///        toggle, zone add/select/remove, mute/solo sets, and the
///        effective-gain router for the AudioSystem integration
///        point.

#include <gtest/gtest.h>

#include "audio/acoustic_probe_component.h"
#include "audio/audio_engine.h"
#include "audio/audio_source_component.h"
#include "audio/ambient_zone_component.h"
#include "audio/reverb_zone_component.h"
#include "core/settings.h"
#include "core/settings_editor.h"
#include "editor/panels/audio_panel.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "systems/audio_system.h"
#include "audio_device_helpers.h"

using namespace Vestige;

namespace
{
constexpr float kEps = 1e-4f;
}

// -- Defaults + open/close ----------------------------------------

TEST(AudioPanel, DefaultsAreClosed)
{
    AudioPanel p;
    EXPECT_FALSE(p.isOpen());
    EXPECT_FALSE(p.isZoneOverlayEnabled());
    EXPECT_EQ(p.selectedReverbZone(),  0u);   // 0 = no entity selected.
    EXPECT_EQ(p.selectedAmbientZone(), 0u);  // 0 = no entity selected.
    EXPECT_FALSE(p.hasAnySoloedSource());
}

TEST(AudioPanel, SetOpenToggles)
{
    AudioPanel p;
    p.setOpen(true);
    EXPECT_TRUE(p.isOpen());
    p.toggleOpen();
    EXPECT_FALSE(p.isOpen());
    p.toggleOpen();
    EXPECT_TRUE(p.isOpen());
}

// -- Mixer + ducking defaults -------------------------------------

TEST(AudioPanel, MixerDefaultsToUnityGains)
{
    AudioPanel p;
    for (auto bus : {AudioBus::Master, AudioBus::Music, AudioBus::Voice,
                      AudioBus::Sfx, AudioBus::Ambient, AudioBus::Ui})
    {
        EXPECT_NEAR(effectiveBusGain(p.mixer(), bus), 1.0f, kEps);
    }
}

TEST(AudioPanel, DuckingStartsUntriggeredAtUnity)
{
    AudioPanel p;
    EXPECT_FALSE(p.duckingState().triggered);
    EXPECT_NEAR(p.duckingState().currentGain, 1.0f, kEps);
}

// -- Reverb zone management (scene-backed ReverbZoneComponent) -----

namespace
{
int countReverbZones(Scene& scene)
{
    int n = 0;
    scene.forEachEntity([&](Entity& e)
    {
        if (e.getComponent<ReverbZoneComponent>() != nullptr) ++n;
    });
    return n;
}
}

TEST(AudioPanel, CreateReverbZoneAddsComponentEntityAndSelectsIt)
{
    AudioPanel p;
    Scene scene("test");

    Entity* e = p.createReverbZone(scene);
    ASSERT_NE(e, nullptr);
    EXPECT_NE(e->getComponent<ReverbZoneComponent>(), nullptr);
    EXPECT_EQ(p.selectedReverbZone(), e->getId());
    EXPECT_EQ(countReverbZones(scene), 1);

    // A second create is an independent entity and becomes the selection.
    Entity* e2 = p.createReverbZone(scene);
    ASSERT_NE(e2, nullptr);
    EXPECT_NE(e2->getId(), e->getId());
    EXPECT_EQ(p.selectedReverbZone(), e2->getId());
    EXPECT_EQ(countReverbZones(scene), 2);
}

TEST(AudioPanel, RemoveSelectedReverbZoneClearsSelection)
{
    AudioPanel p;
    Scene scene("test");

    Entity* e = p.createReverbZone(scene);
    const std::uint32_t id = e->getId();
    EXPECT_TRUE(p.removeReverbZone(scene, id));
    EXPECT_EQ(p.selectedReverbZone(), 0u);
    EXPECT_EQ(countReverbZones(scene), 0);
}

TEST(AudioPanel, RemoveNonSelectedReverbZoneKeepsSelection)
{
    AudioPanel p;
    Scene scene("test");

    Entity* first  = p.createReverbZone(scene);
    Entity* second = p.createReverbZone(scene);  // now selected
    const std::uint32_t firstId  = first->getId();
    const std::uint32_t secondId = second->getId();

    EXPECT_TRUE(p.removeReverbZone(scene, firstId));
    EXPECT_EQ(p.selectedReverbZone(), secondId);  // untouched
    EXPECT_EQ(countReverbZones(scene), 1);
}

TEST(AudioPanel, RemoveUnknownReverbZoneIsNoOp)
{
    AudioPanel p;
    Scene scene("test");

    p.createReverbZone(scene);
    EXPECT_FALSE(p.removeReverbZone(scene, 999999u));
    EXPECT_EQ(countReverbZones(scene), 1);
}

// -- Acoustic probe management (scene-backed AcousticProbeComponent, B5) --

namespace
{
int countAcousticProbes(Scene& scene)
{
    int n = 0;
    scene.forEachEntity([&](Entity& e)
    {
        if (e.getComponent<AcousticProbeComponent>() != nullptr) ++n;
    });
    return n;
}
}

TEST(AudioPanel, CreateAcousticProbeAddsComponentEntityAndSelectsIt)
{
    AudioPanel p;
    Scene scene("test");

    Entity* e = p.createAcousticProbe(scene);
    ASSERT_NE(e, nullptr);
    EXPECT_NE(e->getComponent<AcousticProbeComponent>(), nullptr);
    EXPECT_EQ(p.selectedAcousticProbe(), e->getId());
    EXPECT_EQ(countAcousticProbes(scene), 1);

    Entity* e2 = p.createAcousticProbe(scene);
    ASSERT_NE(e2, nullptr);
    EXPECT_NE(e2->getId(), e->getId());
    EXPECT_EQ(p.selectedAcousticProbe(), e2->getId());  // newest is selected
    EXPECT_EQ(countAcousticProbes(scene), 2);
}

TEST(AudioPanel, RemoveSelectedAcousticProbeClearsSelection)
{
    AudioPanel p;
    Scene scene("test");

    Entity* e = p.createAcousticProbe(scene);
    const std::uint32_t id = e->getId();
    EXPECT_TRUE(p.removeAcousticProbe(scene, id));
    EXPECT_EQ(p.selectedAcousticProbe(), 0u);
    EXPECT_EQ(countAcousticProbes(scene), 0);
}

TEST(AudioPanel, RemoveNonSelectedAcousticProbeKeepsSelection)
{
    AudioPanel p;
    Scene scene("test");

    Entity* first  = p.createAcousticProbe(scene);
    Entity* second = p.createAcousticProbe(scene);  // now selected
    const std::uint32_t firstId  = first->getId();
    const std::uint32_t secondId = second->getId();

    EXPECT_TRUE(p.removeAcousticProbe(scene, firstId));
    EXPECT_EQ(p.selectedAcousticProbe(), secondId);  // untouched
    EXPECT_EQ(countAcousticProbes(scene), 1);
}

TEST(AudioPanel, ReverbZoneAndAcousticProbeSelectionsAreIndependent)
{
    AudioPanel p;
    Scene scene("test");

    Entity* zone  = p.createReverbZone(scene);
    Entity* probe = p.createAcousticProbe(scene);
    EXPECT_EQ(p.selectedReverbZone(),   zone->getId());
    EXPECT_EQ(p.selectedAcousticProbe(), probe->getId());

    // Removing the probe leaves the zone selection intact and vice versa.
    EXPECT_TRUE(p.removeAcousticProbe(scene, probe->getId()));
    EXPECT_EQ(p.selectedReverbZone(), zone->getId());
    EXPECT_EQ(p.selectedAcousticProbe(), 0u);
}

// -- Ambient zone management --------------------------------------

namespace
{

int countAmbientZones(Scene& scene)
{
    int n = 0;
    scene.forEachEntity([&n](Entity& e)
    {
        if (e.getComponent<AmbientZoneComponent>() != nullptr)
        {
            ++n;
        }
    });
    return n;
}

}  // namespace

TEST(AudioPanel, CreateAmbientZoneAddsASelectedEntity)  // 3D_E-S0016 INV-7
{
    AudioPanel p;
    Scene scene("test");

    Entity* e = p.createAmbientZone(scene);
    ASSERT_NE(e, nullptr);
    EXPECT_NE(e->getComponent<AmbientZoneComponent>(), nullptr);
    EXPECT_EQ(p.selectedAmbientZone(), e->getId());
    EXPECT_EQ(countAmbientZones(scene), 1);
}

TEST(AudioPanel, RemoveSelectedAmbientZoneClearsSelection)
{
    AudioPanel p;
    Scene scene("test");

    const std::uint32_t id = p.createAmbientZone(scene)->getId();
    EXPECT_TRUE(p.removeAmbientZone(scene, id));
    EXPECT_EQ(p.selectedAmbientZone(), 0u);
    EXPECT_EQ(countAmbientZones(scene), 0);
}

TEST(AudioPanel, RemoveNonSelectedAmbientZoneKeepsSelection)
{
    AudioPanel p;
    Scene scene("test");

    const std::uint32_t firstId  = p.createAmbientZone(scene)->getId();
    const std::uint32_t secondId = p.createAmbientZone(scene)->getId();  // selected

    EXPECT_TRUE(p.removeAmbientZone(scene, firstId));
    EXPECT_EQ(p.selectedAmbientZone(), secondId);
    EXPECT_EQ(countAmbientZones(scene), 1);
}

// -- Sound emitters + preview (3D_E-S0022) -----------------------

TEST(AudioPanel, CreateSoundEmitterAddsAnAudioSource)
{
    AudioPanel p;
    Scene scene("test");
    Entity* e = p.createSoundEmitter(scene);
    ASSERT_NE(e, nullptr);
    EXPECT_NE(e->getComponent<AudioSourceComponent>(), nullptr);
    EXPECT_EQ(e->getName(), "Sound Emitter");
}

TEST(AudioPanel, PreviewWithoutAClipStartsNothing)
{
    // Every play attempt fires the caption announcer before the device
    // check, so it shows whether startPreview asked the engine to play at
    // all. Without a device the play itself fails either way.
    AudioPanel p;
    AudioEngine engine;  // no device
    int announced = 0;
    engine.setCaptionAnnouncer([&announced](const std::string&) { ++announced; });
    AudioSourceComponent source;
    EXPECT_FALSE(p.startPreview(engine, source));
    EXPECT_FALSE(p.isPreviewing(engine));
    EXPECT_EQ(announced, 0) << "an empty clip path was sent to the engine";

    source.clipPath = "some_clip.wav";  // the announcer does see a real attempt
    EXPECT_FALSE(p.startPreview(engine, source));
    EXPECT_EQ(announced, 1);
}

#ifndef _WIN32

TEST(AudioPanel, PreviewPlaysAndStops)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav("vestige_preview.wav", 2.0f);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    AudioPanel p;
    AudioSourceComponent source;
    source.clipPath = wav.string();

    ASSERT_TRUE(p.startPreview(engine, source));
    EXPECT_TRUE(p.isPreviewing(engine));
    const unsigned int played = p.previewSource();
    p.stopPreview(engine);
    EXPECT_FALSE(p.isPreviewing(engine));
    EXPECT_EQ(engine.playbackTicket(played), 0u) << "the preview was not stopped";

    engine.shutdown();
}

TEST(AudioPanel, StopPreviewSparesASoundThatTookItsSource)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav("vestige_preview_taken.wav", 2.0f);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    AudioPanel p;
    AudioSourceComponent source;
    source.clipPath = wav.string();
    ASSERT_TRUE(p.startPreview(engine, source));
    const unsigned int held = p.previewSource();

    // Evicted: the source goes back to the pool and another sound takes it.
    engine.releaseSource(held);
    const unsigned int other = engine.acquireSource(SoundPriority::Normal);
    ASSERT_EQ(other, held);
    const std::uint64_t otherTicket = engine.playbackTicket(other);

    p.stopPreview(engine);
    EXPECT_EQ(engine.playbackTicket(other), otherTicket)
        << "stopping the preview released a source another sound now holds";

    engine.shutdown();
}

#endif

// -- Mute / solo --------------------------------------------------

TEST(AudioPanel, MuteTogglesSourceState)
{
    AudioPanel p;
    EXPECT_FALSE(p.isSourceMuted(42));
    p.setSourceMuted(42, true);
    EXPECT_TRUE(p.isSourceMuted(42));
    p.setSourceMuted(42, false);
    EXPECT_FALSE(p.isSourceMuted(42));
}

TEST(AudioPanel, SoloTogglesSourceState)
{
    AudioPanel p;
    EXPECT_FALSE(p.hasAnySoloedSource());
    p.setSourceSoloed(7, true);
    EXPECT_TRUE(p.isSourceSoloed(7));
    EXPECT_TRUE(p.hasAnySoloedSource());
    p.setSourceSoloed(7, false);
    EXPECT_FALSE(p.hasAnySoloedSource());
}

// -- Effective gain routing ---------------------------------------

TEST(AudioPanel, MutedSourceEffectiveGainIsZero)
{
    AudioPanel p;
    p.setSourceMuted(42, true);
    EXPECT_NEAR(p.computeEffectiveSourceGain(42, AudioBus::Sfx), 0.0f, kEps);
}

TEST(AudioPanel, SoloedSourcesOnlyPlay)
{
    AudioPanel p;
    p.setSourceSoloed(7, true);

    // 7 is soloed → audible.
    EXPECT_NEAR(p.computeEffectiveSourceGain(7, AudioBus::Music), 1.0f, kEps);
    // 8 is not soloed and at least one source is → silent.
    EXPECT_NEAR(p.computeEffectiveSourceGain(8, AudioBus::Music), 0.0f, kEps);
}

// 3D_E-0874 lane-15: Mute and Solo used to change panel state only, so
// ticking them changed nothing anyone heard. Wired, they write the state
// AudioSystem multiplies into each source's AL_GAIN.
TEST(AudioPanel, MuteAndSoloReachTheAudioSystem)
{
    AudioSystem system;
    AudioPanel p;
    p.wireSourceMuteSolo(&system.sourceMuteSolo());

    p.setSourceMuted(42, true);
    p.setSourceSoloed(7, true);

    const AudioSourceMuteSolo& played = system.sourceMuteSolo();
    EXPECT_EQ(played.gainMultiplier(42), 0.0f);
    EXPECT_EQ(played.gainMultiplier(7), 1.0f);
    EXPECT_EQ(played.gainMultiplier(8), 0.0f) << "a source left out of a solo is silent";
    EXPECT_TRUE(p.isSourceSoloed(7));

    p.setSourceSoloed(7, false);
    EXPECT_EQ(played.gainMultiplier(8), 1.0f);
}

TEST(AudioPanel, MutedBeatsSolo)
{
    // If a source is both muted and soloed, mute wins (convention
    // matches every DAW — mute is the harder kill switch).
    AudioPanel p;
    p.setSourceSoloed(7, true);
    p.setSourceMuted(7, true);
    EXPECT_NEAR(p.computeEffectiveSourceGain(7, AudioBus::Music), 0.0f, kEps);
}

TEST(AudioPanel, EffectiveGainAppliesBusAndDucking)
{
    AudioPanel p;
    p.mixer().busGain[static_cast<std::size_t>(AudioBus::Master)] = 0.5f;
    p.mixer().busGain[static_cast<std::size_t>(AudioBus::Music)]  = 0.4f;
    p.duckingState().currentGain = 0.5f;
    // Master*Music*Duck = 0.5 * 0.4 * 0.5 = 0.1
    EXPECT_NEAR(p.computeEffectiveSourceGain(1, AudioBus::Music), 0.1f, kEps);
}

TEST(AudioPanel, EffectiveGainClampedToUnitRange)
{
    AudioPanel p;
    p.mixer().busGain[static_cast<std::size_t>(AudioBus::Master)] = 2.0f;
    p.mixer().busGain[static_cast<std::size_t>(AudioBus::Music)]  = 2.0f;
    p.duckingState().currentGain = 2.0f;
    EXPECT_NEAR(p.computeEffectiveSourceGain(1, AudioBus::Music), 1.0f, kEps);
}

// -- Debug overlay toggle -----------------------------------------

TEST(AudioPanel, ZoneOverlayToggle)
{
    AudioPanel p;
    EXPECT_FALSE(p.isZoneOverlayEnabled());
    p.setZoneOverlayEnabled(true);
    EXPECT_TRUE(p.isZoneOverlayEnabled());
}

// -- Phase 10.7 slice A3: engine-mixer wire-up --------------------

TEST(AudioPanelWire, UnwiredPanelUsesLocalMixer)
{
    AudioPanel p;
    // The default panel has no engine mixer; mixer() returns the
    // internal fallback and edits stay local.
    p.mixer().setBusGain(AudioBus::Music, 0.25f);
    EXPECT_NEAR(p.mixer().getBusGain(AudioBus::Music), 0.25f, kEps);
}

TEST(AudioPanelWire, WiringEngineMixerRedirectsReads)
{
    AudioPanel p;
    AudioMixer engineMixer;
    engineMixer.setBusGain(AudioBus::Music, 0.33f);
    p.wireEngineMixer(&engineMixer, nullptr);
    // Reading through mixer() now shows the engine mixer's value,
    // not whatever the panel's local fallback last held.
    EXPECT_NEAR(p.mixer().getBusGain(AudioBus::Music), 0.33f, kEps);
}

TEST(AudioPanelWire, WiringWithNullEngineMixerFallsBackToLocal)
{
    AudioPanel p;
    p.mixer().setBusGain(AudioBus::Sfx, 0.6f);
    // Null engine mixer → local fallback still authoritative.
    p.wireEngineMixer(nullptr, nullptr);
    EXPECT_NEAR(p.mixer().getBusGain(AudioBus::Sfx), 0.6f, kEps);
}

TEST(AudioPanelWire, EffectiveGainFollowsEngineMixerWhenWired)
{
    AudioPanel p;
    AudioMixer engineMixer;
    engineMixer.setBusGain(AudioBus::Master, 0.5f);
    engineMixer.setBusGain(AudioBus::Music,  0.8f);
    p.wireEngineMixer(&engineMixer, nullptr);

    // computeEffectiveSourceGain reads through the engine mixer:
    // master × music = 0.5 × 0.8 = 0.40.
    EXPECT_NEAR(p.computeEffectiveSourceGain(1, AudioBus::Music),
                0.5f * 0.8f, kEps);

    // Mutating the engine mixer externally — e.g. through the
    // AudioMixerApplySink wired to SettingsEditor — is visible to
    // the panel on the very next read.
    engineMixer.setBusGain(AudioBus::Music, 0.2f);
    EXPECT_NEAR(p.computeEffectiveSourceGain(1, AudioBus::Music),
                0.5f * 0.2f, kEps);
}

TEST(AudioPanelWire, SettingsEditorWithoutMixerKeepsLocalMixer)
{
    // Wiring a SettingsEditor without a mixer is tolerated: the panel
    // stays on its own mixer, which still takes edits. (Only the ImGui
    // slider path reads the editor, so it is not observed here.)
    AudioPanel p;
    const AudioMixer* local = &p.mixer();
    Settings s;
    SettingsEditor::ApplyTargets targets; // all null sinks
    SettingsEditor editor(s, targets);
    p.wireEngineMixer(nullptr, &editor);
    EXPECT_EQ(&p.mixer(), local);
    p.mixer().setBusGain(AudioBus::Voice, 0.4f);
    EXPECT_NEAR(p.mixer().getBusGain(AudioBus::Voice), 0.4f, kEps);
}

// ---- Phase 10.9 P3 — engine ducking wire ---------------------------

TEST(AudioPanelWire, DuckingStateReadsThroughEnginePointer_P3)
{
    // Wiring a non-null DuckingState pointer makes the panel read
    // and write through the engine-owned authoritative state so the
    // Debug-tab preview matches what AudioSystem actually publishes
    // to AL_GAIN.
    AudioPanel p;
    DuckingState  engineState;
    DuckingParams engineParams;
    p.wireEngineDucking(&engineState, &engineParams);

    // Mutating through the panel accessor must reach the engine state.
    p.duckingState().triggered = true;
    EXPECT_TRUE(engineState.triggered);

    // Mutating the engine state directly must be visible through the panel.
    engineState.currentGain = 0.42f;
    EXPECT_NEAR(p.duckingState().currentGain, 0.42f, kEps);
}

TEST(AudioPanelWire, EffectiveGainUsesEngineDuckingWhenWired_P3)
{
    // computeEffectiveSourceGain pulls the duck from duckingState(),
    // which now prefers the engine pointer when wired. Setting the
    // engine state to 0.5 must dim the effective gain by 0.5.
    AudioPanel p;
    AudioMixer engineMixer;  // all-1 defaults
    DuckingState engineState;
    DuckingParams engineParams;
    Settings s;
    SettingsEditor::ApplyTargets targets;
    SettingsEditor editor(s, targets);
    p.wireEngineMixer(&engineMixer, &editor);
    p.wireEngineDucking(&engineState, &engineParams);

    engineState.currentGain = 0.5f;
    EXPECT_NEAR(p.computeEffectiveSourceGain(1, AudioBus::Music),
                0.5f, kEps);
}

TEST(AudioPanelWire, NullDuckingWireKeepsLocalFallback_P3)
{
    // Passing nullptrs keeps the panel on its local DuckingState —
    // standalone editor / test usage path.
    AudioPanel p;
    p.wireEngineDucking(nullptr, nullptr);
    p.duckingState().currentGain = 0.7f;
    EXPECT_NEAR(p.duckingState().currentGain, 0.7f, kEps);
}
