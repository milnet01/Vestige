// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_clip_prefetch.cpp
/// @brief A clip prefetched at scene load is decoded and measured as
///        background work, so its first play only uploads it to OpenAL.
///
/// To show that a load used the prefetched decode, a test overwrites the file
/// with zeros of the same size and puts its modification time back: a load
/// that still succeeds did not read the file. Opens OpenAL's null device;
/// skips where none opens. POSIX only, like the device helper.

#include "audio/ambient_zone_component.h"
#include "audio/audio_clip.h"
#include "audio/audio_engine.h"
#include "audio/audio_source_component.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/job_system.h"
#include "core/system_registry.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/ambient_system.h"
#include "systems/audio_system.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace Vestige::AudioClipPrefetch::Test
{

#ifndef _WIN32
namespace
{
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Vestige::Testing::vestigeTestStamp;

/// A test WAV whose name is unique to this process and test.
fs::path uniqueWav(const std::string& name, float seconds, std::uint16_t channels = 1)
{
    return TestAudio::writeTestWav(
        "vestige_prefetch_" + name + "_" + vestigeTestStamp() + ".wav", seconds, channels);
}

/// Overwrites `path` with zeros (no longer a WAV) of the same size and sets
/// its modification time to `writeTime`.
void zeroFile(const fs::path& path, fs::file_time_type writeTime)
{
    const auto bytes = fs::file_size(path);
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        const std::vector<char> zeros(static_cast<std::size_t>(bytes), '\0');
        out.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
    }
    fs::last_write_time(path, writeTime);
}

/// Removes the listed files when the test ends, however it ends.
struct Cleanup
{
    std::vector<fs::path> paths;
    ~Cleanup()
    {
        for (const fs::path& p : paths)
        {
            std::error_code ec;
            fs::remove(p, ec);
        }
    }
};
}  // namespace

TEST(AudioClipPrefetch, LoadUsesThePrefetchedDecode)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{0});  // decodes inside prefetchClip
    const auto wav = uniqueWav("used", 0.5f, 2);
    Cleanup cleanup{{wav}};

    engine.prefetchClip(wav.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 1u);
    zeroFile(wav, fs::last_write_time(wav));

    EXPECT_NE(engine.loadBuffer(wav.string()), 0u)
        << "the first load read the file instead of using the prefetched clip";
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u);
    EXPECT_EQ(engine.getBufferCacheSize(), 1u);
}

// A file changed after the prefetch is read again at the first play.
TEST(AudioClipPrefetch, ChangedFileIsReadAgain)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{0});
    const auto wav = uniqueWav("changed", 0.5f, 1);
    Cleanup cleanup{{wav}};

    engine.prefetchClip(wav.string(), jobs);
    zeroFile(wav, fs::last_write_time(wav) + 2s);

    EXPECT_EQ(engine.loadBuffer(wav.string()), 0u)
        << "played the audio the file held before it changed";
}

// A file missing at prefetch time is not remembered as failed: it plays once
// it is there.
TEST(AudioClipPrefetch, MissingFileIsNotRememberedAsFailed)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{0});
    const fs::path wav = fs::temp_directory_path()
        / ("vestige_prefetch_late_" + vestigeTestStamp() + ".wav");
    Cleanup cleanup{{wav}};
    fs::remove(wav);

    engine.prefetchClip(wav.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u);
    ASSERT_EQ(TestAudio::writeTestWavAt(wav, 0.5f, 1), wav);
    EXPECT_NE(engine.loadBuffer(wav.string()), 0u);
}

// A load whose decode has not finished reads the file itself rather than
// wait. The only background slot is held, so the prefetch never starts.
TEST(AudioClipPrefetch, LoadDoesNotWaitForAnUnfinishedDecode)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = uniqueWav("unfinished", 0.5f, 2);
    Cleanup cleanup{{wav}};
    std::atomic<bool> release{false};
    {
        JobSystem jobs(JobSystemConfig{1});
        ASSERT_EQ(jobs.maxBackgroundInFlight(), 1);
        jobs.submitBackground([&release]
        {
            while (!release.load())
            {
                std::this_thread::sleep_for(1ms);
            }
        });
        engine.prefetchClip(wav.string(), jobs);
        EXPECT_EQ(engine.getPrefetchedClipCount(), 1u);

        const auto start = std::chrono::steady_clock::now();
        EXPECT_NE(engine.loadBuffer(wav.string()), 0u);
        EXPECT_LT(std::chrono::steady_clock::now() - start, 1s)
            << "the load waited for the prefetch";
        EXPECT_EQ(engine.getPrefetchedClipCount(), 0u);
        release.store(true);
    }
}

// A prefetch whose job never ran (its JobSystem went away first) is not
// waited for either.
TEST(AudioClipPrefetch, PrefetchThatNeverRanFallsBackToALoad)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = uniqueWav("never_ran", 0.5f, 1);
    Cleanup cleanup{{wav}};
    {
        JobSystem jobs(JobSystemConfig{1});
        std::atomic<bool> release{false};
        jobs.submitBackground([&release]
        {
            while (!release.load())
            {
                std::this_thread::sleep_for(1ms);
            }
        });
        engine.prefetchClip(wav.string(), jobs);  // queued behind the slot holder
        ASSERT_EQ(engine.getPrefetchedClipCount(), 1u);
        EXPECT_FALSE(engine.isPrefetchDone(wav.string()));
        // Only a main-thread submit or frame starts a queued background job,
        // so releasing the holder here does not start the prefetch.
        release.store(true);
    }  // the queued prefetch is dropped unstarted
    ASSERT_EQ(engine.getPrefetchedClipCount(), 1u);
    ASSERT_FALSE(engine.isPrefetchDone(wav.string())) << "the prefetch ran after all";

    const auto start = std::chrono::steady_clock::now();
    EXPECT_NE(engine.loadBuffer(wav.string()), 0u);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 1s)
        << "the load waited for a prefetch that will never run";
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u);
}

// The worker's loudness measurement is the one a direct load makes.
TEST(AudioClipPrefetch, PrefetchedClipHasTheDirectLoadsLoudness)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{1});
    const auto direct = uniqueWav("direct", 1.0f, 1);
    const auto fetched = uniqueWav("fetched", 1.0f, 1);
    Cleanup cleanup{{direct, fetched}};

    engine.prefetchClip(fetched.string(), jobs);
    for (int i = 0; i < 10000 && !engine.isPrefetchDone(fetched.string()); ++i)
    {
        std::this_thread::sleep_for(1ms);
    }
    ASSERT_TRUE(engine.isPrefetchDone(fetched.string())) << "the worker never finished";
    zeroFile(fetched, fs::last_write_time(fetched));  // must come from the worker
    ASSERT_NE(engine.loadBuffer(direct.string()), 0u);
    ASSERT_NE(engine.loadBuffer(fetched.string()), 0u);

    const float directMakeup = engine.loudnessMakeupForPath(direct.string());
    EXPECT_NE(directMakeup, 1.0f) << "the clip was not measured";
    EXPECT_EQ(engine.loudnessMakeupForPath(fetched.string()), directMakeup);
}

// Every way of making cached decodes stale drops the prefetched clips.
TEST(AudioClipPrefetch, FlushShutdownAndNewRootsDropPrefetchedClips)
{
    const auto wav = uniqueWav("drop", 0.5f, 1);
    Cleanup cleanup{{wav}};
    JobSystem jobs(JobSystemConfig{0});
    const std::vector<std::pair<const char*, void (*)(AudioEngine&)>> drops = {
        {"flushBufferCache", [](AudioEngine& e) { e.flushBufferCache(); }},
        {"shutdown", [](AudioEngine& e) { e.shutdown(); }},
        {"setAssetRoot", [](AudioEngine& e) { e.setAssetRoot(fs::temp_directory_path()); }},
        {"setSandboxRoots", [](AudioEngine& e) { e.setSandboxRoots({fs::temp_directory_path()}); }},
    };
    for (const auto& [name, drop] : drops)
    {
        AudioEngine engine;
        if (!TestAudio::openNullAudioDevice(engine))
        {
            GTEST_SKIP() << "no OpenAL device could be opened";
        }
        engine.prefetchClip(wav.string(), jobs);
        ASSERT_EQ(engine.getPrefetchedClipCount(), 1u) << name;
        drop(engine);
        EXPECT_EQ(engine.getPrefetchedClipCount(), 0u) << name;
    }
}

TEST(AudioClipPrefetch, SkipsCachedFailedAndDevicelessClips)
{
    JobSystem jobs(JobSystemConfig{0});
    const auto wav = uniqueWav("skip", 0.5f, 1);
    const fs::path missing = fs::temp_directory_path()
        / ("vestige_prefetch_missing_" + vestigeTestStamp() + ".wav");
    Cleanup cleanup{{wav, missing}};

    AudioEngine headless;
    headless.prefetchClip(wav.string(), jobs);
    EXPECT_EQ(headless.getPrefetchedClipCount(), 0u) << "decoded with no device";

    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    ASSERT_NE(engine.loadBuffer(wav.string()), 0u);
    engine.prefetchClip(wav.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u) << "decoded a cached clip again";

    fs::remove(missing);
    ASSERT_EQ(engine.loadBuffer(missing.string()), 0u);  // remembered as failed
    ASSERT_EQ(TestAudio::writeTestWavAt(missing, 0.5f, 1), missing);
    engine.prefetchClip(missing.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u) << "prefetched a remembered failure";
}

TEST(AudioClipPrefetch, EntryAndByteLimitsStopPrefetching)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{0});
    const auto a = uniqueWav("limit_a", 0.5f, 1);
    const auto b = uniqueWav("limit_b", 0.5f, 1);
    const auto c = uniqueWav("limit_c", 0.5f, 1);
    Cleanup cleanup{{a, b, c}};

    engine.setBufferCacheLimit(2);
    engine.prefetchClip(a.string(), jobs);
    engine.prefetchClip(b.string(), jobs);
    engine.prefetchClip(c.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 2u) << "passed the entry limit";

    engine.flushBufferCache();
    engine.setBufferCacheLimit(AudioEngine::kDefaultBufferCacheLimit);
    // Room for one clip's decoded bytes and its file, not two clips.
    engine.setPrefetchByteBudget(static_cast<size_t>(fs::file_size(a)) * 3 / 2);
    engine.prefetchClip(a.string(), jobs);
    engine.prefetchClip(b.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 1u) << "passed the byte budget";
}

// A compressed clip counts at its decoded size, not at its file's.
TEST(AudioClipPrefetch, ASmallFileThatDecodesLargeIsHeldToTheBudget)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{0});  // decodes inside prefetchClip
    const std::string fixtures = VESTIGE_AUDIO_FIXTURES_DIR;
    const std::string ogg = fixtures + "/music_loop_test.ogg";
    const auto clip = AudioClip::loadFromFile(ogg);
    ASSERT_TRUE(clip.has_value());
    const size_t decoded = clip->getDataSizeBytes();
    ASSERT_GT(decoded, 4 * fs::file_size(ogg));

    engine.setPrefetchByteBudget(decoded / 2);
    engine.prefetchClip(ogg, jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u) << "counted at its compressed size";

    // One that no longer fits when its decode is counted is dropped.
    engine.setPrefetchByteBudget(decoded * 2);
    engine.prefetchClip(ogg, jobs);
    ASSERT_EQ(engine.getPrefetchedClipCount(), 1u);
    engine.setPrefetchByteBudget(decoded / 2);
    engine.updateGains();
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u) << "kept a decode that does not fit";
}

// An MP3 need not state its length; its file's size is a small part of what it
// decodes to.
TEST(AudioClipPrefetch, AnMp3IsCountedALittleOverItsDecodedSize)
{
    const std::string stated = std::string(VESTIGE_AUDIO_FIXTURES_DIR) + "/clip_test.mp3";
    std::ifstream in(stated, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::size_t tag = bytes.find("Info");  // the frame that states the length
    ASSERT_NE(tag, std::string::npos);
    bytes.replace(tag, 4, "none");
    const fs::path unstated =
        fs::temp_directory_path() / ("vestige_prefetch_unstated_" + vestigeTestStamp() + ".mp3");
    const fs::path highRate =
        fs::temp_directory_path() / ("vestige_prefetch_320kbps_" + vestigeTestStamp() + ".mp3");
    Cleanup cleanup{{unstated, highRate}};
    std::ofstream(unstated, std::ios::binary) << bytes;
    {
        // Silent frames at the highest rate: 320 kbit/s, 44.1 kHz, stereo.
        std::string silence(1044, '\0');
        silence.replace(0, 3, "\xFF\xFB\xE0");
        std::ofstream out(highRate, std::ios::binary);
        for (int i = 0; i < 40; ++i) out << silence;
    }

    for (const std::string& path : {stated, unstated.string(), highRate.string()})
    {
        const auto clip = AudioClip::loadFromFile(path);
        ASSERT_TRUE(clip.has_value()) << path;
        const auto expected = AudioClip::decodedBytesFromHeader(path);
        ASSERT_TRUE(expected.has_value()) << path;
        EXPECT_GE(*expected, clip->getDataSizeBytes()) << path;
        EXPECT_LE(*expected, clip->getDataSizeBytes() * 3 / 2) << path;
    }

    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{0});
    engine.setPrefetchByteBudget(fs::file_size(unstated) * 2);
    engine.prefetchClip(unstated.string(), jobs);
    EXPECT_EQ(engine.getPrefetchedClipCount(), 0u) << "counted at its compressed size";
}

TEST(AudioClipPrefetch, HeadersGiveTheDecodedSize)
{
    const std::string fixtures = VESTIGE_AUDIO_FIXTURES_DIR;
    const auto wav = uniqueWav("header", 0.5f, 2);
    Cleanup cleanup{{wav}};
    for (const std::string& path : {wav.string(), fixtures + "/clip_test.flac",
                                    fixtures + "/music_loop_test.ogg"})
    {
        const auto clip = AudioClip::loadFromFile(path);
        ASSERT_TRUE(clip.has_value()) << path;
        EXPECT_EQ(AudioClip::decodedBytesFromHeader(path), clip->getDataSizeBytes()) << path;
    }
    EXPECT_FALSE(AudioClip::decodedBytesFromHeader("/nonexistent/a.wav").has_value());
}

namespace
{
/// A bare engine with an AudioSystem on the null device in its registry, and
/// an active scene.
struct EngineRig
{
    Engine engine;
    AudioSystem* audio = nullptr;
    bool ready = false;

    EngineRig()
    {
        audio = engine.getSystemRegistry().registerSystem<AudioSystem>();
        TestAudio::withNullAudioDriver([this] { return audio->initialize(engine); });
        engine.getSceneManager().createScene("prefetch");
        ready = audio->isAvailable();
    }

    ~EngineRig() { audio->shutdown(); }

    Scene& scene() { return *engine.getSceneManager().getActiveScene(); }
};
}  // namespace

TEST(AudioClipPrefetch, AudioSystemSceneLoadPrefetchesSourceClips)
{
    EngineRig rig;
    if (!rig.ready)
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = uniqueWav("source", 0.5f, 1);
    Cleanup cleanup{{wav}};
    Scene& scene = rig.scene();
    scene.createEntity("source")->addComponent<AudioSourceComponent>()->clipPath = wav.string();
    scene.createEntity("same clip")->addComponent<AudioSourceComponent>()->clipPath = wav.string();
    scene.createEntity("no clip")->addComponent<AudioSourceComponent>();

    rig.audio->onSceneLoad(scene);
    EXPECT_EQ(rig.audio->getAudioEngine().getPrefetchedClipCount(), 1u);
}

TEST(AudioClipPrefetch, AmbientSystemSceneLoadPrefetchesZoneClips)
{
    EngineRig rig;
    if (!rig.ready)
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    AmbientSystem ambient;
    ASSERT_TRUE(ambient.initialize(rig.engine));
    const auto bed = uniqueWav("bed", 0.5f, 2);
    const auto shot = uniqueWav("shot", 0.25f, 1);
    Cleanup cleanup{{bed, shot}};
    auto* zone = rig.scene().createEntity("zone")->addComponent<AmbientZoneComponent>();
    zone->zone.clipPath = bed.string();
    zone->oneShotClips = {shot.string(), ""};

    ambient.onSceneLoad(rig.scene());
    EXPECT_EQ(rig.audio->getAudioEngine().getPrefetchedClipCount(), 2u);
    ambient.shutdown();
}
#endif

}  // namespace Vestige::AudioClipPrefetch::Test
