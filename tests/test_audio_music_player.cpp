// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_music_player.cpp
/// @brief Phase 10.9 Slice 8 W8 (part 2/2) — streaming-music player tests.
///
/// Runs headless: the AudioEngine is constructed but never `initialize()`d,
/// so `isAvailable()` stays false. stb_vorbis decoding is pure file IO and
/// works without a device, so the decode / loop / back-pressure state machine
/// is fully exercised; the AL queue calls short-circuit. Per the design's
/// reconciliation (`docs/phases/phase_10_audio_music_player_design.md` ##
/// Status, 2026-06-04), headless playback advances the consume counter by
/// `dt × sampleRate`, so the planner progresses deterministically.
///
/// Fixture: tests/fixtures/audio/music_loop_test.ogg — 0.5 s, 48 kHz stereo
/// (24000 frames). Test-row numbers map to the design's §13 test plan.

#include <gtest/gtest.h>

#include "audio/audio_engine.h"
#include "core/logger.h"
#include "audio/audio_music.h"
#include "audio/audio_music_player.h"
#include "systems/music_system.h"
#include "editor/scene_serializer.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"

#include "audio_device_helpers.h"
#include "test_helpers.h"

#include <AL/al.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{
const std::string kFixture =
    std::string(VESTIGE_AUDIO_FIXTURES_DIR) + "/music_loop_test.ogg";

constexpr float kEps = 1e-5f;
// MusicStreamState::minSecondsBuffered default — the planner's keep-ahead.
constexpr float kMinBuffered = 0.30f;
} // namespace

class AudioMusicPlayerTest : public ::testing::Test
{
protected:
    // No initialize() → headless (isAvailable() == false).
    AudioEngine engine;
    AudioMusicPlayer player{engine};
};

// Row 1 — load opens the decoder, seeds the full free-buffer ring, buffers 0 s.
TEST_F(AudioMusicPlayerTest, LoadLayerOpensDecoderAndSeedsRing_Row1)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    EXPECT_TRUE(player.isLayerLoaded(MusicLayer::Ambient));
    EXPECT_FALSE(player.isLayerPlaying(MusicLayer::Ambient));
    EXPECT_FLOAT_EQ(player.getLayerBufferedSeconds(MusicLayer::Ambient), 0.0f);
    EXPECT_EQ(player.getLayerFreeBufferCount(MusicLayer::Ambient),
              kBuffersPerLayer);
}

// Row 2 — after play + a tick, buffered audio reaches the keep-ahead target.
TEST_F(AudioMusicPlayerTest, PlayThenUpdateReachesKeepAhead_Row2)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    EXPECT_TRUE(player.isLayerPlaying(MusicLayer::Ambient));
    player.update(1.0f);
    EXPECT_GE(player.getLayerBufferedSeconds(MusicLayer::Ambient), kMinBuffered);
}

// Row 3 — fade-in: 0 → 1 over exactly 2 s at fadeSpeedPerSecond = 0.5/s.
TEST_F(AudioMusicPlayerTest, FadeInReachesUnity_Row3)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.setLayerTargetGain(MusicLayer::Ambient, 1.0f);
    player.update(2.0f);
    EXPECT_NEAR(player.getLayerGain(MusicLayer::Ambient), 1.0f, kEps);
}

// Row 4 — fade-out: 1 → 0; 2.1 s clears the at-the-boundary timing flake.
TEST_F(AudioMusicPlayerTest, FadeOutReachesZero_Row4)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.setLayerTargetGain(MusicLayer::Ambient, 1.0f);
    player.update(2.0f);
    ASSERT_NEAR(player.getLayerGain(MusicLayer::Ambient), 1.0f, kEps);
    player.setLayerTargetGain(MusicLayer::Ambient, 0.0f);
    player.update(2.1f);
    EXPECT_NEAR(player.getLayerGain(MusicLayer::Ambient), 0.0f, kEps);
}

// Row 5 — looping fixture over 2× track length loops at least once, never ends.
TEST_F(AudioMusicPlayerTest, LoopsOverTwiceTrackLength_Row5)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    for (int i = 0; i < 20; ++i)  // 20 × 0.05 s = 1.0 s = 2× the 0.5 s fixture.
    {
        player.update(0.05f);
    }
    const MusicStreamState& s = player.getLayerStreamState(MusicLayer::Ambient);
    EXPECT_GE(s.loopCount, 1u);
    EXPECT_FALSE(s.finished);
}

// Row 6 — clearAllLayers stops + unloads every layer.
TEST_F(AudioMusicPlayerTest, ClearAllLayersStopsAndUnloads_Row6)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.update(0.1f);
    player.clearAllLayers();
    EXPECT_FALSE(player.isLayerPlaying(MusicLayer::Ambient));
    EXPECT_FALSE(player.isLayerLoaded(MusicLayer::Ambient));
    EXPECT_EQ(player.getActiveLayerCount(), 0u);
}

// Row 7 — an enqueued stinger drains through update() (routed to the one-shot
// path). The concrete AudioEngine isn't a mockable interface, so we observe the
// queue draining rather than spying on playSound2D (design-reconcile note).
TEST_F(AudioMusicPlayerTest, StingerDrainsThroughUpdate_Row7)
{
    MusicStinger stinger;
    stinger.clipPath = kFixture;
    stinger.delaySeconds = 0.5f;
    stinger.volume = 1.0f;
    player.enqueueStinger(stinger);
    EXPECT_EQ(player.getPendingStingerCount(), 1u);
    player.update(0.6f);  // past the 0.5 s delay
    EXPECT_EQ(player.getPendingStingerCount(), 0u);
}

#ifndef _WIN32
// Row 7 on a device — a drained stinger plays, on the Music bus.
TEST(AudioMusicPlayerDevice, StingerPlaysOnTheMusicBus_Row7)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav("vestige_stinger.wav", 2.0f, 1);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    {
        AudioMusicPlayer player{engine};
        MusicStinger stinger;
        stinger.clipPath = wav.string();
        stinger.delaySeconds = 0.5f;
        stinger.volume = 1.0f;
        player.enqueueStinger(stinger);
        const std::size_t music = static_cast<std::size_t>(AudioBus::Music);

        player.update(0.4f);
        EXPECT_FALSE(engine.busesWithLivePlayback(0.01f)[music]) << "played before its delay";
        player.update(0.2f);
        EXPECT_EQ(player.getPendingStingerCount(), 0u);
        EXPECT_TRUE(engine.busesWithLivePlayback(0.01f)[music])
            << "the stinger left the queue without playing";
    }
    engine.shutdown();
}
#endif

// A file whose header names a sample rate outside 8000..192000 is not loaded.
TEST_F(AudioMusicPlayerTest, LoadLayerRefusesOutOfRangeSampleRate)
{
    std::ifstream in(kFixture, std::ios::binary);
    ASSERT_TRUE(in.is_open());
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::size_t at = bytes.find("\x01vorbis");
    ASSERT_NE(at, std::string::npos);
    // Identification header: marker (7), version (4), channels (1), rate (4).
    const std::uint32_t rate = 4000;
    for (int i = 0; i < 4; ++i)
    {
        bytes[at + 12 + static_cast<std::size_t>(i)] = static_cast<char>((rate >> (8 * i)) & 0xFF);
    }
    const std::filesystem::path patched = std::filesystem::temp_directory_path()
        / ("vestige_music_rate_" + Testing::vestigeTestStamp() + ".ogg");
    const Testing::ScopedTempFiles patchedCleanup{{patched.string()}};
    {
        std::ofstream out(patched, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }

    EXPECT_FALSE(player.loadLayer(MusicLayer::Ambient, patched.string()));

}

// Row 9 — a path escaping the sandbox roots is rejected; no decoder opened.
// The clip is a valid Ogg, so only the sandbox can refuse it.
TEST_F(AudioMusicPlayerTest, SandboxRejectReturnsFalse_Row9)
{
    const Testing::ScopedTempDir elsewhere("music_sandbox");
    engine.setSandboxRoots({elsewhere.path()});
    EXPECT_FALSE(player.loadLayer(MusicLayer::Ambient, kFixture));
    EXPECT_FALSE(player.isLayerLoaded(MusicLayer::Ambient));

    // The same clip loads once its folder is a root.
    engine.setSandboxRoots({std::filesystem::path(VESTIGE_AUDIO_FIXTURES_DIR)});
    EXPECT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
}

// Row 11 — update(0.0) is a true no-op (no slew, no buffer change).
TEST_F(AudioMusicPlayerTest, ZeroDtIsNoOp_Row11)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.setLayerTargetGain(MusicLayer::Ambient, 1.0f);
    player.update(0.5f);
    const float gain0 = player.getLayerGain(MusicLayer::Ambient);
    const float buf0 = player.getLayerBufferedSeconds(MusicLayer::Ambient);
    player.update(0.0f);
    EXPECT_FLOAT_EQ(player.getLayerGain(MusicLayer::Ambient), gain0);
    EXPECT_FLOAT_EQ(player.getLayerBufferedSeconds(MusicLayer::Ambient), buf0);
}

// Row 12 — reloading a layer resets the stream + ring and stops playback.
TEST_F(AudioMusicPlayerTest, ReloadResetsStreamAndRing_Row12)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.update(0.3f);
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));  // reload
    EXPECT_TRUE(player.isLayerLoaded(MusicLayer::Ambient));
    EXPECT_FALSE(player.isLayerPlaying(MusicLayer::Ambient));
    EXPECT_FLOAT_EQ(player.getLayerBufferedSeconds(MusicLayer::Ambient), 0.0f);
    EXPECT_EQ(player.getLayerFreeBufferCount(MusicLayer::Ambient),
              kBuffersPerLayer);
}

// Row 13 — loop boundary: crossing EOF rewinds cleanly, clears the transient
// EOF flag, keeps the sticky decoded-once flag, and playback continues.
// (Reworked from the design's per-tick choreography — the per-tick refill
// loop tops the ring up in one update(), so the seam is crossed inside a tick;
// see design-reconcile #2. We pin the observable post-conditions instead.)
TEST_F(AudioMusicPlayerTest, LoopBoundaryRewindsCleanly_Row13)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    for (int i = 0; i < 20; ++i)
    {
        player.update(0.05f);
    }
    const MusicStreamState& s = player.getLayerStreamState(MusicLayer::Ambient);
    EXPECT_GE(s.loopCount, 1u);
    EXPECT_FALSE(s.finished);
    EXPECT_TRUE(s.trackFullyDecodedOnce);
    // The rewind clears the transient flag; it must not be stuck true.
    EXPECT_FALSE(player.getLayerDecoderAtEof(MusicLayer::Ambient));
    EXPECT_GT(player.getLayerBufferedSeconds(MusicLayer::Ambient), 0.0f);
}

// Row 14 — negative dt is a true no-op, same as row 11.
TEST_F(AudioMusicPlayerTest, NegativeDtIsNoOp_Row14)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.setLayerTargetGain(MusicLayer::Ambient, 1.0f);
    player.update(0.5f);
    const float gain0 = player.getLayerGain(MusicLayer::Ambient);
    const float buf0 = player.getLayerBufferedSeconds(MusicLayer::Ambient);
    player.update(-1.0f);
    EXPECT_FLOAT_EQ(player.getLayerGain(MusicLayer::Ambient), gain0);
    EXPECT_FLOAT_EQ(player.getLayerBufferedSeconds(MusicLayer::Ambient), buf0);
}

// Edge — priming stops short of the track length, so no EOF is marked yet.
TEST_F(AudioMusicPlayerTest, PrimingShortOfTrackDoesNotMarkEof_Edge)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);  // primes ~0.34 s < 0.5 s track.
    const MusicStreamState& s = player.getLayerStreamState(MusicLayer::Ambient);
    EXPECT_FALSE(s.trackFullyDecodedOnce);
    EXPECT_EQ(s.loopCount, 0u);
}

// Edge — a non-looping layer (loopAll=false → maxLoops=0) finishes + stops.
TEST_F(AudioMusicPlayerTest, NonLoopingTrackFinishesAndStops_Edge)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.setLayerLooping(MusicLayer::Ambient, false);
    player.playLayer(MusicLayer::Ambient);
    for (int i = 0; i < 40 && player.isLayerPlaying(MusicLayer::Ambient); ++i)
    {
        player.update(0.05f);
    }
    EXPECT_FALSE(player.isLayerPlaying(MusicLayer::Ambient));
    EXPECT_TRUE(player.getLayerStreamState(MusicLayer::Ambient).finished);
}

// A play-once track starts over when it is played again, whether it ran to its
// end or was stopped while its last buffers played.
TEST_F(AudioMusicPlayerTest, APlayedOutTrackPlaysAgainFromTheStart)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.setLayerLooping(MusicLayer::Ambient, false);
    player.playLayer(MusicLayer::Ambient);
    for (int i = 0; i < 40 && player.isLayerPlaying(MusicLayer::Ambient); ++i)
    {
        player.update(0.05f);
    }
    ASSERT_TRUE(player.isLayerFinished(MusicLayer::Ambient));

    player.playLayer(MusicLayer::Ambient);
    EXPECT_TRUE(player.isLayerPlaying(MusicLayer::Ambient));
    EXPECT_GT(player.getLayerBufferedSeconds(MusicLayer::Ambient), 0.0f)
        << "the finished track decoded nothing";

    for (int i = 0; i < 40 && !player.getLayerDecoderAtEof(MusicLayer::Ambient); ++i)
    {
        player.update(0.05f);
    }
    ASSERT_TRUE(player.isLayerPlaying(MusicLayer::Ambient));  // its tail still plays
    player.stopLayer(MusicLayer::Ambient);
    player.playLayer(MusicLayer::Ambient);
    EXPECT_GT(player.getLayerBufferedSeconds(MusicLayer::Ambient), 0.0f)
        << "a track stopped in its tail decoded nothing";
}

// Edge — applyIntensity drives loaded layers' target gains from one signal.
TEST_F(AudioMusicPlayerTest, ApplyIntensitySetsLayerTargets_Edge)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    ASSERT_TRUE(player.loadLayer(MusicLayer::Combat, kFixture));
    player.applyIntensity(0.0f);  // calm → ambient peaks, combat at 0.
    EXPECT_GT(player.getLayerTargetGain(MusicLayer::Ambient),
              player.getLayerTargetGain(MusicLayer::Combat));
    player.applyIntensity(0.75f);  // Combat's triangular peak.
    EXPECT_GT(player.getLayerTargetGain(MusicLayer::Combat),
              player.getLayerTargetGain(MusicLayer::Ambient));
}

// Step 1 — decode-rate smoke + bench. Confirms the fixture decodes and reports
// µs per 4096-frame chunk so the spec §6 budget can be re-pinned. Not a hard
// perf gate (CI hardware varies); the only hard assertion is that decode
// produced audio. The measured number is logged for the design's step-1 check.
// The spectrum tap receives, once per update, exactly the audio that update
// decoded (down-mixed to mono), on the Music bus.
TEST_F(AudioMusicPlayerTest, MixTapReceivesWhatEachUpdateDecodes)
{
    engine.mixMonitor().setActive(true);
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    engine.mixMonitor().flushFrame();

    const auto decodedBefore = player.getLayerStreamState(MusicLayer::Ambient).totalFramesDecoded;
    player.update(0.1f);
    engine.mixMonitor().flushFrame();
    const auto decoded =
        player.getLayerStreamState(MusicLayer::Ambient).totalFramesDecoded - decodedBefore;

    ASSERT_GT(decoded, 0u) << "the update decoded nothing, so the tap is untested";
    EXPECT_TRUE(engine.mixMonitor().hadRecentSignal(AudioBus::Music));
    EXPECT_EQ(engine.mixMonitor().ring(AudioBus::Music).size(), decoded)
        << "the tap must get this update's frames once, not priming's or twice";
}

TEST_F(AudioMusicPlayerTest, MixTapOffReceivesNothing)
{
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.update(0.1f);
    engine.mixMonitor().flushFrame();
    EXPECT_FALSE(engine.mixMonitor().hadRecentSignal(AudioBus::Music));
    EXPECT_TRUE(engine.mixMonitor().ring(AudioBus::Music).empty());
}

TEST(AudioMusicPlayerDecodeBench, ChunkDecodeSmokeAndTiming_Step1)
{
    AudioEngine engine;  // headless
    constexpr int kRuns = 50;
    constexpr int kChunksPerPrime = 4;  // ~0.34 s / 0.085 s-per-chunk.
    std::chrono::steady_clock::duration decodeTime{};
    int totalChunksPrimed = 0;
    for (int run = 0; run < kRuns; ++run)
    {
        AudioMusicPlayer player{engine};
        // loadLayer (file open) is untimed; time only the decode prime.
        ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
        const auto t0 = std::chrono::steady_clock::now();
        player.playLayer(MusicLayer::Ambient);  // primes ~4 chunks of decode.
        decodeTime += std::chrono::steady_clock::now() - t0;
        ASSERT_GT(player.getLayerBufferedSeconds(MusicLayer::Ambient), 0.0f);
        totalChunksPrimed += kChunksPerPrime;
    }
    const double us =
        std::chrono::duration<double, std::micro>(decodeTime).count();
    const double usPerChunk = us / std::max(1, totalChunksPrimed);
    // NB: the default build is ASan+UBSan-instrumented (~3-5× decode
    // inflation), so this records the instrumented figure; divide by the
    // sanitiser overhead for the release estimate. Logged for the spec §6
    // re-pin, not asserted against the budget.
    RecordProperty("us_per_4096_frame_chunk_asan",
                   static_cast<int>(usPerChunk + 0.5));
    // Loose ceiling only — the design re-pins the real number from this log.
    EXPECT_LT(usPerChunk, 50000.0);  // 50 ms/chunk would mean something is wrong.
}

// ---------------------------------------------------------------------------
// Scene-serializer `music` block (rows 8, 10 + the v1→v2 backwards-compat
// load). Round-trips run headless — ResourceManager + an entity-light Scene
// need no GL context (same precedent as test_scene_serializer.cpp).
// ---------------------------------------------------------------------------

namespace fs = std::filesystem;

class MusicSceneSerializerTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_dir = fs::temp_directory_path()
              / ("vestige_test_music_scene_" + Testing::vestigeTestStamp());
        fs::create_directories(m_dir);
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }
    fs::path m_dir;
};

// Row 8 — a scene's music block round-trips: 3 layers + loopAll preserved.
TEST_F(MusicSceneSerializerTest, MusicBlockRoundTrips_Row8)
{
    Scene scene("MusicScene");
    ResourceManager resources;
    MusicSceneSettings musicOut;
    musicOut.loopAll = true;
    musicOut.layers = {{MusicLayer::Ambient, "assets/music/amb.ogg"},
                       {MusicLayer::Tension, "assets/music/tns.ogg"},
                       {MusicLayer::Combat, "assets/music/cbt.ogg"}};

    const fs::path path = m_dir / "music_roundtrip.scene";
    auto saved = SceneSerializer::saveScene(scene, path, resources, nullptr,
                                            nullptr, &musicOut);
    ASSERT_TRUE(saved.success) << saved.errorMessage;

    Scene reloaded("reloaded");
    MusicSceneSettings musicIn;
    auto loaded = SceneSerializer::loadScene(reloaded, path, resources, nullptr,
                                             nullptr, &musicIn);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_TRUE(musicIn.loopAll);
    ASSERT_EQ(musicIn.layers.size(), 3u);
    EXPECT_EQ(musicIn.layers[0].layer, MusicLayer::Ambient);
    EXPECT_EQ(musicIn.layers[0].clipPath, "assets/music/amb.ogg");
    EXPECT_EQ(musicIn.layers[1].layer, MusicLayer::Tension);
    EXPECT_EQ(musicIn.layers[2].layer, MusicLayer::Combat);
}

// Row 10 — an unknown layer label warns + is skipped; valid layers still load.
TEST_F(MusicSceneSerializerTest, UnknownLayerLabelWarnsAndSkips_Row10)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["vestige_scene"]["name"] = "BogusLayerScene";
    j["entities"] = nlohmann::json::array();
    j["music"]["loopAll"] = true;
    j["music"]["layers"] = nlohmann::json::array(
        {{{"layer", "Bogus"}, {"clip", "x.ogg"}},
         {{"layer", "Combat"}, {"clip", "cbt.ogg"}}});

    const fs::path path = m_dir / "bogus_layer.scene";
    std::ofstream(path) << j.dump(4);

    Scene scene("s");
    ResourceManager resources;
    MusicSceneSettings music;
    auto loaded = SceneSerializer::loadScene(scene, path, resources, nullptr,
                                             nullptr, &music);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_GE(loaded.warningCount, 1);
    ASSERT_EQ(music.layers.size(), 1u);  // Bogus skipped, Combat kept.
    EXPECT_EQ(music.layers[0].layer, MusicLayer::Combat);
}

// v1→v2 — a committed pre-v2 scene (no music block) loads green with empty
// MusicSceneSettings (backwards-compatible read).
TEST_F(MusicSceneSerializerTest, PreV2SceneLoadsWithEmptyMusic)
{
    const fs::path path =
        fs::path(VESTIGE_SCENE_FIXTURES_DIR) / "pre_v2_no_music.scene";
    ASSERT_TRUE(fs::exists(path)) << path.string();

    Scene scene("s");
    ResourceManager resources;
    MusicSceneSettings music;
    auto loaded = SceneSerializer::loadScene(scene, path, resources, nullptr,
                                             nullptr, &music);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_TRUE(music.layers.empty());
}

// 3D_E-S0018 — the music system's stinger call reaches the player's queue,
// which is what the PlayMusicStinger script node uses.
TEST_F(AudioMusicPlayerTest, MusicSystemPlayStingerQueuesOnThePlayer)
{
    MusicSystem music(player);
    MusicStinger stinger;
    stinger.clipPath     = "audio/music/hit.ogg";
    stinger.delaySeconds = 0.5f;
    music.playStinger(stinger);
    EXPECT_EQ(player.getPendingStingerCount(), 1u);
}

#ifndef _WIN32
// 3D_E-0874 — with no mixer snapshot published yet, the music gain still
// carries the ducking gain. Opens OpenAL's null device; skips where none
// opens.
TEST(AudioMusicPlayerDevice, DuckingReachesMusicWithNoMixerSnapshot_0874)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    // The pool hands a released source out again, so this is the name the
    // layer will play on; the AL_PLAYING check below confirms it.
    const unsigned int probe = engine.acquireSource(SoundPriority::Normal);
    ASSERT_NE(probe, 0u);
    engine.releaseSource(probe);

    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    ALint state = 0;
    alGetSourcei(probe, AL_SOURCE_STATE, &state);
    ASSERT_EQ(state, AL_PLAYING) << "the layer took a different source; "
                                    "the gain read below would be the wrong one";

    engine.setMixerSnapshot(nullptr);
    engine.setDuckingSnapshot(0.5f);
    player.update(0.1f);

    const float layerGain = player.getLayerGain(MusicLayer::Ambient);
    ASSERT_GT(layerGain, 0.0f);
    ALfloat gain = -1.0f;
    alGetSourcef(probe, AL_GAIN, &gain);
    EXPECT_NEAR(gain, layerGain * 0.5f, kEps) << "the ducking gain was dropped";
}

// A pooled source keeps the looping, listener-relative, position, velocity
// and rolloff state its last owner set; the music layer must reset them, or
// it repeats the audio it primed without refilling, or plays from the old
// sound's place.
TEST(AudioMusicPlayerDevice, PlayLayerResetsStateLeftOnPooledSource)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    // The pool hands a released source out again, so this is the name the
    // layer will play on; the AL_PLAYING check below confirms it.
    const unsigned int probe = engine.acquireSource(SoundPriority::Normal);
    ASSERT_NE(probe, 0u);
    alSourcei(probe, AL_LOOPING, AL_TRUE);
    alSourcei(probe, AL_SOURCE_RELATIVE, AL_FALSE);
    alSource3f(probe, AL_POSITION, 5.0f, 2.0f, -3.0f);
    alSource3f(probe, AL_VELOCITY, 1.0f, 0.0f, 4.0f);
    alSourcef(probe, AL_ROLLOFF_FACTOR, 2.0f);
    alSourcef(probe, AL_GAIN, 0.9f);
    engine.releaseSource(probe);

    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    ALint state = 0;
    alGetSourcei(probe, AL_SOURCE_STATE, &state);
    ASSERT_EQ(state, AL_PLAYING) << "the layer took a different source";

    ALint looping = -1;
    alGetSourcei(probe, AL_LOOPING, &looping);
    EXPECT_EQ(looping, AL_FALSE);
    ALint relative = -1;
    alGetSourcei(probe, AL_SOURCE_RELATIVE, &relative);
    EXPECT_EQ(relative, AL_TRUE);  // the fixture is stereo, not ambisonic
    ALfloat pos[3] = {-1.0f, -1.0f, -1.0f};
    alGetSourcefv(probe, AL_POSITION, pos);
    EXPECT_FLOAT_EQ(pos[0], 0.0f);
    EXPECT_FLOAT_EQ(pos[1], 0.0f);
    EXPECT_FLOAT_EQ(pos[2], 0.0f);
    ALfloat vel[3] = {-1.0f, -1.0f, -1.0f};
    alGetSourcefv(probe, AL_VELOCITY, vel);
    EXPECT_FLOAT_EQ(vel[0], 0.0f);
    EXPECT_FLOAT_EQ(vel[1], 0.0f);
    EXPECT_FLOAT_EQ(vel[2], 0.0f);
    ALfloat rolloff = -1.0f;
    alGetSourcef(probe, AL_ROLLOFF_FACTOR, &rolloff);
    EXPECT_FLOAT_EQ(rolloff, 0.0f);
    ALfloat gain = -1.0f;
    alGetSourcef(probe, AL_GAIN, &gain);
    EXPECT_FLOAT_EQ(gain, 0.0f) << "plays at the last owner's volume until update()";
}

// With every channel taken when the layer starts, it decodes nothing while it
// waits, and starts playing once a channel frees.
TEST(AudioMusicPlayerDevice, LayerWithNoSourceWaitsThenStartsWhenOneFrees)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    // Hold every pooled source. Held sources are not playbacks, so the
    // music layer's request can evict none of them.
    std::vector<unsigned int> held;
    for (int i = 0; i < 4096; ++i)
    {
        const unsigned int source = engine.acquireSource(SoundPriority::Normal);
        if (source == 0)
        {
            break;
        }
        held.push_back(source);
    }
    ASSERT_FALSE(held.empty());

    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    const float gainAtStart = player.getLayerGain(MusicLayer::Ambient);
    ASSERT_LT(gainAtStart, 1.0f);
    player.update(0.1f);
    EXPECT_EQ(player.getActiveLayerCount(), 0u);
    // A long wait must not use up the fade-in before the music is heard.
    for (int i = 0; i < 40; ++i)
    {
        player.update(0.1f);
    }
    EXPECT_FLOAT_EQ(player.getLayerGain(MusicLayer::Ambient), gainAtStart)
        << "the fade-in ran while no source was held";
    EXPECT_EQ(player.getLayerStreamState(MusicLayer::Ambient).totalFramesDecoded, 0u)
        << "decoded audio with no source to play it on";

    const unsigned int freed = held.back();
    held.pop_back();
    engine.releaseSource(freed);
    for (int i = 0; i < 10 && player.getActiveLayerCount() == 0; ++i)
    {
        player.update(0.1f);
    }
    EXPECT_EQ(player.getActiveLayerCount(), 1u) << "never retried for a source";
    ALint state = 0;
    alGetSourcei(freed, AL_SOURCE_STATE, &state);
    EXPECT_EQ(state, AL_PLAYING);
    ALint queued = 0;
    alGetSourcei(freed, AL_BUFFERS_QUEUED, &queued);
    EXPECT_GT(queued, 0);

    for (const unsigned int source : held)
    {
        engine.releaseSource(source);
    }
}

// A track loaded and started while there is no device plays once there is one.
TEST(AudioMusicPlayerDevice, MusicLoadedWithNoDevicePlaysOnceItReturns)
{
    AudioEngine engine;
    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.update(0.05f);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }

    player.update(0.05f);
    EXPECT_EQ(player.getActiveLayerCount(), 1u);
    EXPECT_LT(player.getLayerFreeBufferCount(MusicLayer::Ambient), kBuffersPerLayer)
        << "nothing was queued on the returned device";
}

// Stopping a layer and starting it again without a reload plays audio: the
// stop hands every buffer back and counts the dropped audio as played.
TEST(AudioMusicPlayerDevice, StopThenPlayAgainQueuesAudio)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const unsigned int probe = engine.acquireSource(SoundPriority::Normal);
    ASSERT_NE(probe, 0u);
    engine.releaseSource(probe);

    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    player.update(0.05f);
    ASSERT_LT(player.getLayerFreeBufferCount(MusicLayer::Ambient), kBuffersPerLayer);

    player.stopLayer(MusicLayer::Ambient);
    EXPECT_EQ(player.getLayerFreeBufferCount(MusicLayer::Ambient), kBuffersPerLayer);

    player.playLayer(MusicLayer::Ambient);
    ALint state = 0;
    alGetSourcei(probe, AL_SOURCE_STATE, &state);
    ASSERT_EQ(state, AL_PLAYING) << "the layer took a different source";
    ALint queued = 0;
    alGetSourcei(probe, AL_BUFFERS_QUEUED, &queued);
    EXPECT_GT(queued, 0) << "restarted layer queued no audio";
}

// A chunk OpenAL will not queue is skipped: its buffer stays free, its audio
// counts as played so the keep-ahead plan matches what is queued, and the
// layer waits before decoding again instead of racing through the track. A
// source holding a static buffer refuses a queue.
TEST(AudioMusicPlayerDevice, ChunkThatCannotBeQueuedKeepsItsBufferAndBacksOff)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const unsigned int probe = engine.acquireSource(SoundPriority::Normal);
    ASSERT_NE(probe, 0u);
    engine.releaseSource(probe);
    ALuint staticBuffer = 0;
    alGenBuffers(1, &staticBuffer);
    // Freed however the test ends: detached from the source first, since
    // OpenAL will not delete a buffer a source still holds. Declared before
    // the player, so it runs after the player has let go of the source.
    struct StaticBufferGuard
    {
        ALuint source;
        ALuint buffer;
        ~StaticBufferGuard()
        {
            alSourceStop(source);
            alSourcei(source, AL_BUFFER, 0);
            alDeleteBuffers(1, &buffer);
        }
    } guard{probe, staticBuffer};
    const short silence[64] = {};
    alBufferData(staticBuffer, AL_FORMAT_MONO16, silence, sizeof(silence), 22050);
    alSourcei(probe, AL_BUFFER, static_cast<ALint>(staticBuffer));
    ASSERT_EQ(alGetError(), AL_NO_ERROR);
    Logger::clearEntries();

    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    player.playLayer(MusicLayer::Ambient);
    ASSERT_EQ(player.getActiveLayerCount(), 1u);

    EXPECT_EQ(player.getLayerFreeBufferCount(MusicLayer::Ambient), kBuffersPerLayer)
        << "a buffer that was never queued left the ring";
    const MusicStreamState& stream = player.getLayerStreamState(MusicLayer::Ambient);
    const std::uint64_t chunk = stream.framesPerChunk;
    EXPECT_EQ(stream.totalFramesDecoded, chunk) << "kept decoding after a refused chunk";
    EXPECT_EQ(stream.totalFramesConsumed, stream.totalFramesDecoded)
        << "skipped audio still counts as buffered";

    player.update(0.1f);  // inside the first wait
    EXPECT_EQ(stream.totalFramesDecoded, chunk);
    player.update(0.1f);
    player.update(0.1f);  // past it: one more try, refused again
    EXPECT_EQ(stream.totalFramesDecoded, 2 * chunk);
    for (int i = 0; i < 4; ++i)
    {
        player.update(0.1f);  // the second wait is twice as long
    }
    EXPECT_EQ(stream.totalFramesDecoded, 2 * chunk);

    std::size_t warnings = 0;
    for (const auto& entry : Logger::getEntries())
    {
        if (entry.message.find("could not be uploaded or queued") != std::string::npos)
        {
            ++warnings;
        }
    }
    EXPECT_EQ(warnings, 1u);

    player.unloadLayer(MusicLayer::Ambient);
}

// An AL error left by unrelated code is not blamed on the next chunk.
TEST(AudioMusicPlayerDevice, StaleAlErrorDoesNotSkipAChunk)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    AudioMusicPlayer player{engine};
    ASSERT_TRUE(player.loadLayer(MusicLayer::Ambient, kFixture));
    ALint ignored = 0;
    alGetSourcei(0x7FFFFFFF, AL_SOURCE_STATE, &ignored);  // leaves AL_INVALID_NAME

    player.playLayer(MusicLayer::Ambient);
    EXPECT_EQ(player.getLayerStreamState(MusicLayer::Ambient).totalFramesConsumed, 0u)
        << "the first chunk was skipped for an earlier error";
    EXPECT_LT(player.getLayerFreeBufferCount(MusicLayer::Ambient), kBuffersPerLayer);
}
#endif
