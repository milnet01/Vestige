// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_reverb_system.cpp
/// @brief ReverbSystem pools a scene's authored zone IRs before the listener
///        reaches a zone, and makes every kind of zone heard, in a bare engine
///        on OpenAL's null device. POSIX only, as the device helper is.
#include "audio/acoustic_baker.h"
#include "audio/audio_engine.h"
#include "audio/pcm_resample.h"
#include "audio/reverb_ir_file.h"
#include "audio/reverb_zone_component.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/job_system.h"
#include "core/system_registry.h"
#include "editor/panels/audio_panel.h"
#include "imgui_panel_helpers.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/audio_system.h"
#include "systems/reverb_system.h"
#include "test_helpers.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// --- Sample-rate conversion of an IR (3D_E-1464) -----------------------------

namespace
{
/// `frames` of a tone at `hz`, sampled at `rate`, the same in each channel.
std::vector<std::int16_t> tone(double hz, std::uint32_t rate, std::size_t frames,
                               std::uint32_t channels)
{
    std::vector<std::int16_t> out;
    for (std::size_t i = 0; i < frames; ++i)
    {
        const double phase = 6.283185307179586 * hz * static_cast<double>(i) / rate;
        out.insert(out.end(), channels, static_cast<std::int16_t>(10000.0 * std::sin(phase)));
    }
    return out;
}
}  // namespace

TEST(PcmResample, AToneKeepsItsPitchLevelAndLength)
{
    for (const std::uint32_t to : {48000u, 22050u, 44101u})
    {
        const auto out = Vestige::resamplePcm16(tone(440.0, 44100, 44100, 2), 2, 44100, to);
        ASSERT_EQ(out.size(), 2u * to) << to;
        const auto expected = tone(440.0, to, to, 2);
        // The ends, where the filter runs off the sound, are left out.
        for (std::size_t i = 200; i < out.size() - 200; ++i)
        {
            ASSERT_NEAR(out[i], expected[i], 120) << to << " Hz, sample " << i;
        }
    }
}

TEST(PcmResample, GoingDownDropsWhatTheNewRateCannotHold)
{
    const auto out = Vestige::resamplePcm16(tone(15000.0, 48000, 4800, 1), 1, 48000, 16000);
    ASSERT_EQ(out.size(), 1600u);
    for (std::size_t i = 50; i < out.size() - 50; ++i)
    {
        ASSERT_LT(std::abs(out[i]), 100) << "15 kHz came back as another tone at sample " << i;
    }
}

// --- A read on a worker (3D_E-1794) -------------------------------------------

TEST(ReverbIrRead, AReadThatThrowsIsDoneWithNothingRead)
{
    Vestige::ReverbIrRead good;
    EXPECT_FALSE(good.isDone());
    good.run([] { return std::optional<Vestige::ReverbIrSamples>(Vestige::ReverbIrSamples{}); });
    EXPECT_TRUE(good.isDone());
    EXPECT_TRUE(good.answer().has_value());

    // Left undone, its room would wait for it in silence for ever.
    Vestige::ReverbIrRead bad;
    EXPECT_NO_THROW(bad.run([]() -> std::optional<Vestige::ReverbIrSamples> { throw std::bad_alloc(); }));
    EXPECT_TRUE(bad.isDone());
    EXPECT_FALSE(bad.answer().has_value());
}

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

/// Gives the rig's scene a bake in @a dir: one probe of 5 m reach, `distance`
/// metres from the listener, that names `probe.wav` beside the index. Writes
/// that file too when @a withFile. Set up before the first frame.
void addBake(AudioRig& rig, const std::filesystem::path& dir, float distance, bool withFile)
{
    const std::string scenePath = (dir / "room.json").string();
    rig.scene->setSourcePath(scenePath);
    const std::filesystem::path sidecar = acousticsSidecarDir(scenePath);
    std::filesystem::create_directories(sidecar);
    const glm::vec3 at = rig.engine.getCamera().getPosition() + glm::vec3(distance, 0.0f, 0.0f);
    std::ofstream(sidecar / "acoustics_index.json")
        << R"({"version":)" << kAcousticsIndexVersion << R"(,"probes":[{"id":1,"position":[)"
        << at.x << ',' << at.y << ',' << at.z
        << R"(],"influenceRadius":5.0,"wetGain":0.4,"ir":"probe.wav"}]})";
    if (withFile)
    {
        TestAudio::writeTestWavAt(sidecar / "probe.wav", 0.2f);
    }
}

/// One frame of @a reverb. Then waits for the files it asked the workers for,
/// so the next frame finds them read, whatever the machine is doing.
void frame(AudioRig& rig, ReverbSystem& reverb)
{
    rig.engine.getJobSystem().drainMainThreadQueue();
    reverb.update(kFrame);
    for (int ms = 0; ms < 5000 && !rig.device().reverbIrReadsDone(); ++ms)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        rig.engine.getJobSystem().drainMainThreadQueue();
    }
}

/// Keeps every background worker busy, as a long bake does, until released.
class HeldWorkers
{
public:
    explicit HeldWorkers(JobSystem& jobs)
    {
        for (int i = 0; i < jobs.maxBackgroundInFlight(); ++i)
        {
            jobs.submitBackground([held = m_held]
            {
                while (held->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            });
        }
    }
    ~HeldWorkers() { release(); }
    HeldWorkers(const HeldWorkers&) = delete;
    HeldWorkers& operator=(const HeldWorkers&) = delete;

    void release() { m_held->store(false); }

private:
    std::shared_ptr<std::atomic<bool>> m_held = std::make_shared<std::atomic<bool>>(true);
};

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
    std::size_t pooled = 0;
    for (int i = 0; i < 10; ++i)
    {
        frame(rig, reverb);
        const std::size_t now = rig.device().reverbIrCount();
        EXPECT_LE(now, pooled + 1) << "frame " << i;
        pooled = now;
    }
    EXPECT_EQ(pooled, 2u);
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
    for (int i = 0; i < 5; ++i) frame(rig, reverb);
    ASSERT_EQ(rig.device().reverbIrCount(), 1u);

    addZone(rig, b.string(), 500.0f);
    reverb.onSceneLoad(*rig.scene);
    for (int i = 0; i < 5; ++i) frame(rig, reverb);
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
    frame(rig, reverb);
    EXPECT_FLOAT_EQ(reverb.currentWetGain(), 0.0f) << "the swap frame must be dry";
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    reverb.shutdown();
}

// --- Baked probes ------------------------------------------------------------

TEST(ReverbSystemProbes, ASceneOutsideTheSandboxPlaysItsOwnBake)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const Testing::ScopedTempDir assets("reverb_assets");
    const Testing::ScopedTempDir elsewhere("reverb_elsewhere");
    rig.device().setSandboxRoots({assets.path()});
    addBake(rig, elsewhere.path(), 0.0f, true);

    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_GT(reverb.currentWetGain(), 0.1f) << "the scene's bake was refused";
    // Only that folder is let in, not the rest of the scene's.
    const auto beside = TestAudio::writeTestWavAt(elsewhere.path() / "beside.wav", 0.2f);
    EXPECT_EQ(rig.device().loadReverbIr(beside.string()), 0u);
    const auto below = elsewhere.path() / "room_acoustics" / "below";
    std::filesystem::create_directories(below);
    TestAudio::writeTestWavAt(below / "deep.wav", 0.2f);
    EXPECT_EQ(rig.device().loadReverbIr((below / "deep.wav").string()), 0u);
    reverb.shutdown();
}

// A scene pack could ship its bake folder as a link to any folder of the user's.
TEST(ReverbSystemProbes, ABakeFolderThatIsALinkIsRefused)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const Testing::ScopedTempDir assets("reverb_link_assets");
    const Testing::ScopedTempDir target("reverb_link_private");
    const Testing::ScopedTempDir pack("reverb_link_pack");
    rig.device().setSandboxRoots({assets.path()});
    addBake(rig, target.path(), 0.0f, true);
    std::error_code noLink;
    std::filesystem::create_directory_symlink(target.path() / "room_acoustics",
                                              pack.path() / "room_acoustics", noLink);
    if (noLink) GTEST_SKIP() << "cannot make a link here: " << noLink.message();
    rig.scene->setSourcePath((pack.path() / "room.json").string());

    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 60; ++i) frame(rig, reverb);
    EXPECT_EQ(rig.device().reverbIrCount(), 0u) << "a file behind the link was read";
    EXPECT_FLOAT_EQ(reverb.currentWetGain(), 0.0f);
    reverb.shutdown();
}

TEST(ReverbSystemProbes, AProbeWhoseFileIsMissingLeavesTheZone)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const Testing::ScopedTempDir dir("reverb_missing_ir");
    addBake(rig, dir.path(), 0.0f, false);
    addZone(rig, "", 0.0f);

    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_GT(reverb.currentWetGain(), 0.1f) << "no echo at all";
    EXPECT_EQ(reverb.currentSlot(), kPresetReverbSlot);
    reverb.shutdown();
}

TEST(ReverbSystemProbes, WhereProbesOverlapOneThatLoadsPlaysForANearerOneThatDoesNot)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const Testing::ScopedTempDir dir("reverb_overlap");
    addBake(rig, dir.path(), 2.0f, true);
    const std::filesystem::path indexPath =
        std::filesystem::path(acousticsSidecarDir(rig.scene->getSourcePath()))
        / "acoustics_index.json";
    nlohmann::json index = nlohmann::json::parse(std::ifstream(indexPath));
    nlohmann::json nearer = index["probes"][0];
    const glm::vec3 listener = rig.engine.getCamera().getPosition();
    nearer["position"] = {listener.x, listener.y, listener.z};
    nearer["ir"] = "missing.wav";
    index["probes"].push_back(nearer);
    std::ofstream(indexPath) << index;

    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_GT(reverb.currentWetGain(), 0.1f) << "the probe that loads was passed over";
    reverb.shutdown();
}

TEST(ReverbSystemProbes, AZonePlaysWhereNoProbeReachesTheListener)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const Testing::ScopedTempDir dir("reverb_far_probe");
    addBake(rig, dir.path(), 500.0f, true);
    addZone(rig, "", 0.0f);

    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_GT(reverb.currentWetGain(), 0.1f) << "a far probe silenced the zone";
    EXPECT_EQ(reverb.currentSlot(), kPresetReverbSlot);
    EXPECT_EQ(rig.device().reverbIrCount(), 1u) << "the probe's IR was not pooled ahead";
    reverb.shutdown();
}

// --- What the slot plays in each kind of zone (3D_E-1464) --------------------

using SlotEffect = AudioEngine::ReverbSlotEffect;

TEST(ReverbSystemProbes, TheAudioPanelNamesTheBakeOfAProbe_1832)
{
    AudioRig rig;
    const Testing::ScopedTempDir dir("reverb_panel");
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    AudioPanel panel;
    panel.wireReverbSystem(&reverb);
    panel.setOpen(true);
    Entity* probe = panel.createAcousticProbe(*rig.scene);
    ASSERT_NE(probe, nullptr);
    const glm::vec3 camera = rig.engine.getCamera().getPosition();
    probe->transform.position = camera + glm::vec3(3.0f, 0.0f, 0.0f);
    probe->update(0.0f);

    bool isLogged = false;
    Vestige::Test::PanelDriver driver([&]
    {
        if (isLogged) ImGui::LogToClipboard();
        panel.draw(nullptr, rig.scene);
        if (isLogged) ImGui::LogFinish();
    });
    static std::string s_copied;
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn =
        [](ImGuiContext*, const char* text) { s_copied = text; };
    driver.frames(2);
    ImGuiTabBar* bar =
        GImGui->TabBars.GetByKey(ImGui::FindWindowByName("Audio")->GetID("AudioTabs"));
    ASSERT_NE(bar, nullptr);
    for (ImGuiTabItem& tab : bar->Tabs)
    {
        if (std::strcmp(ImGui::TabBarGetTabName(bar, &tab), "Zones") == 0) bar->NextSelectedTabId = tab.ID;
    }
    driver.frames(3);
    isLogged = true;

    frame(rig, reverb);
    driver.frames(1);
    EXPECT_NE(s_copied.find("(not baked)"), std::string::npos) << s_copied;

    addBake(rig, dir.path(), 3.0f, true);
    reverb.invalidateBakedProbes();  // as the end of a bake does
    frame(rig, reverb);
    driver.frames(1);
    EXPECT_NE(s_copied.find("Baked IR: probe.wav"), std::string::npos) << s_copied;

    // The bake was made at another place than this.
    probe->transform.position = camera;
    probe->update(0.0f);
    driver.frames(1);
    EXPECT_NE(s_copied.find("(not baked)"), std::string::npos) << s_copied;
    reverb.shutdown();
}

TEST(ReverbSystemZones, AZoneWithoutAnIrPlaysItsPreset)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    addZone(rig, "", 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    ASSERT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::None);
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::Preset)
        << "the zone's reverb is turned up but nothing plays it";
    reverb.shutdown();
}

TEST(ReverbSystemZones, AZoneWithAnIrPlaysIt)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("played_hall.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string()});
    addZone(rig, a.string(), 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 10; ++i) frame(rig, reverb);
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::ImpulseResponse)
        << "the IR is loaded but nothing plays it";
    reverb.shutdown();
}

// A main thread that read the file itself had it by the end of the first frame,
// and missed the frame.
TEST(ReverbSystemZones, ARoomIsSilentWhileAWorkerReadsItsIr)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("read_hall.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string()});
    addZone(rig, a.string(), 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    HeldWorkers bake(rig.engine.getJobSystem());  // a quick worker is done within the frame
    reverb.update(kFrame);
    EXPECT_TRUE(rig.device().isReadingReverbIr(a.string()));
    EXPECT_EQ(rig.device().reverbIrCount(), 0u) << "the frame read the file itself";
    bake.release();
    for (int i = 0; i < 60; ++i)
    {
        EXPECT_NE(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::Preset)
            << "the room starts with a sound that is not its own";
        frame(rig, reverb);
    }
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    reverb.shutdown();
}

// On a machine with few cores a long bake can hold the workers for seconds.
TEST(ReverbSystemZones, ThePresetPlaysWhenTheReadIsHeldUpAndTheRoomsOwnEchoFollows)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("held_hall.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string()});
    addZone(rig, a.string(), 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    HeldWorkers bake(rig.engine.getJobSystem());
    const auto play = [&](int frames) { for (int i = 0; i < frames; ++i) reverb.update(kFrame); };
    play(20);
    EXPECT_FLOAT_EQ(reverb.currentWetGain(), 0.0f) << "a short wait is silent";
    play(60);
    EXPECT_TRUE(rig.device().isReadingReverbIr(a.string()));
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::Preset)
        << "the room is dry for as long as the bake runs";
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    bake.release();
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::ImpulseResponse);
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    reverb.shutdown();
}

// Three rooms still fading out hold all the slots; the fourth room's preset
// played until one was free, and then its own echo replaced it.
TEST(ReverbSystemZones, ARoomWaitingForASlotDoesNotStartWithItsPreset)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    std::vector<std::string> paths;
    const glm::vec3 first = rig.engine.getCamera().getPosition();
    for (int i = 0; i < 4; ++i)
    {
        paths.push_back(TestAudio::writeTestWav("slot_" + std::to_string(i) + ".wav", 0.2f).string());
        addZone(rig, paths.back(), 100.0f * static_cast<float>(i));
    }
    Testing::ScopedTempFiles files({paths[0], paths[1], paths[2], paths[3]});
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    const auto standIn = [&](int room, int frames)
    {
        rig.engine.getCamera().setPosition(first + glm::vec3(100.0f * static_cast<float>(room), 0.0f, 0.0f));
        for (int i = 0; i < frames; ++i)
        {
            frame(rig, reverb);
            EXPECT_NE(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::Preset)
                << "room " << room << ", frame " << i;
        }
    };
    standIn(0, 60);
    standIn(1, 10);
    standIn(2, 10);
    const int thirdSlot = reverb.currentSlot();
    rig.engine.getCamera().setPosition(first + glm::vec3(300.0f, 0.0f, 0.0f));
    frame(rig, reverb);
    EXPECT_EQ(reverb.currentSlot(), thirdSlot) << "it plays something before it has a slot";
    standIn(3, 180);
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::ImpulseResponse);
    reverb.shutdown();
}

TEST(ReverbSystemZones, AnIrThatDoesNotLoadLeavesThePreset)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    addZone(rig, "/nonexistent/hall.wav", 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 120; ++i) frame(rig, reverb);
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::Preset);
    EXPECT_GT(reverb.currentWetGain(), 0.1f);
    reverb.shutdown();
}

TEST(ReverbSystemZones, WalkingBetweenRoomsTurnsToTheirReverbFromSilence)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("swap_hall.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string()});
    addZone(rig, a.string(), 0.0f);
    addZone(rig, "", 100.0f);
    const glm::vec3 hall = rig.engine.getCamera().getPosition();
    const glm::vec3 chamber = hall + glm::vec3(100.0f, 0.0f, 0.0f);
    ReverbSystem reverb;
    reverb.initialize(rig.engine);

    const auto walkInto = [&](const glm::vec3& room, SlotEffect expected)
    {
        rig.engine.getCamera().setPosition(room);
        frame(rig, reverb);
        EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), expected);
        EXPECT_FLOAT_EQ(reverb.currentWetGain(), 0.0f) << "it must fade in";
        for (int i = 0; i < 120; ++i) frame(rig, reverb);
        EXPECT_GT(reverb.currentWetGain(), 0.1f);
        EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), expected);
    };
    rig.engine.getCamera().setPosition(hall + glm::vec3(0.0f, 0.0f, 500.0f));
    for (int i = 0; i < 5; ++i) frame(rig, reverb);
    walkInto(hall, SlotEffect::ImpulseResponse);
    walkInto(chamber, SlotEffect::Preset);
    walkInto(hall, SlotEffect::ImpulseResponse);
    walkInto(chamber, SlotEffect::Preset);

    // Out of both rooms the last one fades away as it was.
    rig.engine.getCamera().setPosition(hall + glm::vec3(0.0f, 0.0f, 500.0f));
    for (int i = 0; i < 240; ++i) frame(rig, reverb);
    EXPECT_LT(reverb.currentWetGain(), 0.001f);
    EXPECT_EQ(rig.device().reverbSlotEffect(reverb.currentSlot()), SlotEffect::Preset);
    reverb.shutdown();
}

// --- 3D_E-1794: no room is prepared on the way through its door -------------

TEST(ReverbSystemRooms, WalkingBetweenTwoRoomsPreparesNothing)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    const auto a = TestAudio::writeTestWav("walk_a.wav", 0.2f);
    const auto b = TestAudio::writeTestWav("walk_b.wav", 0.2f);
    Testing::ScopedTempFiles files({a.string(), b.string()});
    addZone(rig, a.string(), 0.0f);
    addZone(rig, b.string(), 12.0f);
    const glm::vec3 start = rig.engine.getCamera().getPosition();
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    for (int i = 0; i < 60; ++i) frame(rig, reverb);

    const int first = reverb.currentSlot();
    EXPECT_EQ(rig.device().reverbIrAttachCount(), 2u) << "both rooms are ready before the walk";
    float quietest = 1.0f;
    for (int i = 0; i <= 240; ++i)
    {
        const float x = 12.0f * static_cast<float>(i) / 240.0f;
        rig.engine.getCamera().setPosition(start + glm::vec3(x, 0.0f, 0.0f));
        frame(rig, reverb);
        float loudest = 0.0f;
        for (int slot = 0; slot < kReverbSlots; ++slot)
        {
            loudest = std::max(loudest, rig.device().reverbWetGain(slot));
        }
        quietest = std::min(quietest, loudest);
    }
    EXPECT_NE(reverb.currentSlot(), first);
    EXPECT_EQ(rig.device().reverbIrAttachCount(), 2u) << "the walk stopped to prepare a room";
    EXPECT_GT(quietest, 0.05f) << "the reverb went away in the doorway";
    reverb.shutdown();
}

TEST(ReverbSystemRooms, OnlyTheNearestRoomsAreHeldAndTheirSlotsAreGivenBack)
{
    AudioRig rig;
    if (!hasConvolution(rig)) GTEST_SKIP() << "no device with convolution reverb";
    std::vector<std::string> paths;
    for (int i = 0; i < 5; ++i)
    {
        paths.push_back(TestAudio::writeTestWav("row_" + std::to_string(i) + ".wav", 0.1f).string());
        addZone(rig, paths.back(), 20.0f * static_cast<float>(i));
    }
    Testing::ScopedTempFiles files({paths[0], paths[1], paths[2], paths[3], paths[4]});
    const glm::vec3 start = rig.engine.getCamera().getPosition();
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    const auto held = [&](const std::string& path)
    {
        const unsigned int buffer = rig.device().loadReverbIr(path);
        for (int slot = 0; slot < kReverbSlots; ++slot)
        {
            if (buffer != 0 && rig.device().attachedReverbIr(slot) == buffer) return true;
        }
        return false;
    };
    const auto stay = [&] { for (int i = 0; i < 180; ++i) frame(rig, reverb); };
    stay();
    EXPECT_TRUE(held(paths[0]) && held(paths[1]) && held(paths[2]));
    EXPECT_FALSE(held(paths[3]) || held(paths[4]));
    rig.engine.getCamera().setPosition(start + glm::vec3(80.0f, 0.0f, 0.0f));
    stay();
    EXPECT_TRUE(held(paths[4]) && held(paths[3]) && held(paths[2]));
    EXPECT_FALSE(held(paths[0]) || held(paths[1]));
    EXPECT_GT(reverb.currentWetGain(), 0.1f);

    rig.device().setReverbEnabled(false);
    stay();
    for (const std::string& path : paths) EXPECT_FALSE(held(path)) << "reverb is off";
    reverb.shutdown();
}

// --- 3D_E-1792: synthesised sounds ring in a room ----------------------------

TEST(ReverbSystemRooms, AStepInsideAZoneIsGivenReverbAndOneOutsideIsNot)
{
    AudioRig rig;
    if (!rig.ready || !rig.device().isReverbAvailable()) GTEST_SKIP() << "no device with reverb";
    addZone(rig, "", 0.0f);  // 5 m core and 2 m band
    const glm::vec3 here = rig.engine.getCamera().getPosition();
    ReverbSystem reverb;
    reverb.initialize(rig.engine);
    frame(rig, reverb);

    AudioEngine& device = rig.device();
    const unsigned int inside = device.playSynth(SurfaceMaterial::Stone, 3.0f, here);
    const unsigned int outside =
        device.playSynth(SurfaceMaterial::Stone, 3.0f, here + glm::vec3(9.0f, 0.0f, 0.0f));
    ASSERT_NE(inside, 0u);
    ASSERT_NE(outside, 0u);
    EXPECT_TRUE(device.isSourceInReverb(inside)) << "a step in the hall is dry";
    EXPECT_FALSE(device.isSourceInReverb(outside));

    device.setReverbEnabled(false);
    frame(rig, reverb);
    device.updateGains();
    EXPECT_FALSE(device.isSourceInReverb(inside));
    reverb.shutdown();
}

#endif  // _WIN32
