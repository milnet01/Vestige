// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_engine_failures.cpp
/// @brief How AudioEngine copes when OpenAL or a file lets it down: a source
///        pool it cannot allocate, a stale AL error left by another call, a
///        clip or IR that fails to load, a lost device. Also the reverb
///        parameter push and the IR preload.
///
/// Opens OpenAL's null device; skips where none opens. POSIX only, like the
/// device helper.

#include "audio/audio_engine.h"
#include "core/job_system.h"
#include "audio_device_helpers.h"
#include "systems/audio_system.h"
#include "test_helpers.h"

#include <gtest/gtest.h>
#include <AL/al.h>
#include <AL/alc.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace Vestige::AudioEngineFailures::Test
{

#ifndef _WIN32
namespace
{

/// A temp file name no other test, or concurrent run, uses.
std::string uniqueName(const std::string& base)
{
    return "vestige_" + Testing::vestigeTestStamp() + "_" + base;
}

/// Leaves an AL error pending on the current context, as an unrelated bad call
/// elsewhere in the engine would.
void raiseStaleAlError()
{
    alSourcef(0xFFFFFFu, AL_GAIN, 1.0f);  // no such source: AL_INVALID_NAME
}

/// Writes a file that is not audio, for a load that must fail.
std::filesystem::path writeNotAudio(const std::string& name)
{
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path, std::ios::binary) << "not a wav file";
    return path;
}

/// Replaces the file at @a path with a good WAV of the same name.
void makeGood(const std::filesystem::path& path, std::uint16_t channels)
{
    std::filesystem::remove(path);
    TestAudio::writeTestWavAt(path, 0.2f, channels);
}

}  // namespace

// --- Source pool at init ------------------------------------------------

TEST(AudioEngineFailures, SourcePoolFailureLeavesEngineUnavailable)
{
    // OpenAL Soft reads its config once per process, so the limit is set in a
    // fresh process: the threadsafe death-test style re-runs this test there.
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto conf = std::filesystem::temp_directory_path() / uniqueName("few_sources.conf");
    const Testing::ScopedTempFiles confCleanup{{conf.string()}};
    std::ofstream(conf) << "[general]\nsources = 16\n";  // below MAX_SOURCES
    ASSERT_LT(16, AudioEngine::MAX_SOURCES);

    constexpr int kNoDevice = 3;
    int childExit = -1;
    EXPECT_EXIT(
        {
            ::setenv("ALSOFT_CONF", conf.c_str(), 1);
            ::setenv("ALSOFT_DRIVERS", "null", 1);
            // The child re-runs this test body, so `conf` is the child's own
            // file; it removes it, since _Exit skips the parent's cleanup.
            ALCdevice* probe = alcOpenDevice(nullptr);
            if (probe == nullptr)
            {
                std::filesystem::remove(conf);
                std::_Exit(kNoDevice);
            }
            alcCloseDevice(probe);
            AudioEngine engine;
            const bool opened = engine.initialize();
            std::filesystem::remove(conf);
            std::_Exit(opened ? 1 : (engine.isAvailable() ? 2 : 0));
        },
        [&childExit](int status)
        {
            childExit = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            return true;
        },
        "");
    if (childExit == kNoDevice)
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    EXPECT_EQ(childExit, 0) << "1: initialise succeeded; 2: it failed but left the engine available";
}

// --- A stale AL error does not fail the next upload ----------------------

TEST(AudioEngineFailures, StaleAlErrorDoesNotFailAClipLoad)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav(uniqueName("clip.wav"), 0.2f, 1);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    raiseStaleAlError();
    EXPECT_NE(engine.loadBuffer(wav.string()), 0u);
}

TEST(AudioEngineFailures, StaleAlErrorDoesNotFailAnIrLoad)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav(uniqueName("ir.wav"), 0.2f, 2);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    raiseStaleAlError();
    EXPECT_NE(engine.loadReverbIr(wav.string()), 0u);
}

TEST(AudioEngineFailures, StaleAlErrorDoesNotFailASynthStrike)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const unsigned int clean =
        engine.playSynth(SurfaceMaterial::Default, 5.0f, glm::vec3(0.0f));
    ASSERT_NE(clean, 0u) << "a strike with no stale error must play";
    engine.stopSound(clean);

    raiseStaleAlError();
    EXPECT_NE(engine.playSynth(SurfaceMaterial::Default, 5.0f, glm::vec3(0.0f)), 0u);
}

// --- A failed load is remembered until something that could change it ----

TEST(AudioEngineFailures, FailedClipIsNotReadAgainUntilAFlush)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto path = writeNotAudio(uniqueName("clip.wav"));
    const Testing::ScopedTempFiles pathCleanup{{path.string()}};
    EXPECT_EQ(engine.loadBuffer(path.string()), 0u);

    // The file becomes good: a retry that read it again would now succeed.
    makeGood(path, 1);
    EXPECT_EQ(engine.loadBuffer(path.string()), 0u) << "a failed path was read again";

    engine.flushBufferCache();
    EXPECT_NE(engine.loadBuffer(path.string()), 0u) << "a flush must forget the failure";
}

TEST(AudioEngineFailures, NewSandboxOrAssetRootForgetsFailedClips)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto path = writeNotAudio(uniqueName("clip.wav"));
    const Testing::ScopedTempFiles pathCleanup{{path.string()}};
    EXPECT_EQ(engine.loadBuffer(path.string()), 0u);
    makeGood(path, 1);
    engine.setSandboxRoots({path.parent_path()});
    EXPECT_NE(engine.loadBuffer(path.string()), 0u) << "new sandbox roots must forget it";

    const auto other = writeNotAudio(uniqueName("other.wav"));
    const Testing::ScopedTempFiles otherCleanup{{other.string()}};
    EXPECT_EQ(engine.loadBuffer(other.string()), 0u);
    makeGood(other, 1);
    engine.setAssetRoot(other.parent_path());
    EXPECT_NE(engine.loadBuffer(other.string()), 0u) << "a new asset root must forget it";

}

TEST(AudioEngineFailures, FailedIrIsNotReadAgainUntilForgotten)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto path = writeNotAudio(uniqueName("ir.wav"));
    const Testing::ScopedTempFiles pathCleanup{{path.string()}};
    EXPECT_EQ(engine.loadReverbIr(path.string()), 0u);

    makeGood(path, 2);
    EXPECT_EQ(engine.loadReverbIr(path.string()), 0u) << "a failed IR was read again";
    engine.forgetFailedReverbIrLoads();  // what a re-bake or scene change does
    EXPECT_NE(engine.loadReverbIr(path.string()), 0u) << "forgetting must allow a retry";

    const auto other = writeNotAudio(uniqueName("other_ir.wav"));
    const Testing::ScopedTempFiles otherCleanup{{other.string()}};
    EXPECT_EQ(engine.loadReverbIr(other.string()), 0u);
    makeGood(other, 2);
    engine.flushBufferCache();
    EXPECT_NE(engine.loadReverbIr(other.string()), 0u) << "a flush must forget the failure";

}

// --- Parametric reverb: unchanged parameters are not pushed ---------------

TEST(AudioEngineFailures, UnchangedReverbParamsAreNotPushedAgain)
{
    AudioEngine engine;
    engine.setReverbConvolutionAllowed(false);  // force the parametric backend
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    if (engine.reverbBackend() != AudioEngine::ReverbBackend::Parametric
        || !engine.isReverbAvailable())
    {
        GTEST_SKIP() << "no parametric reverb slot on this device";
    }
    const std::uint64_t afterInit = engine.reverbParamPushCount();  // the seeded preset
    const ReverbParams hall = reverbPresetParams(ReverbPreset::LargeHall);
    for (int frame = 0; frame < 5; ++frame)
    {
        engine.setReverbParams(hall);
    }
    EXPECT_EQ(engine.reverbParamPushCount(), afterInit + 1);

    engine.setReverbParams(reverbPresetParams(ReverbPreset::Cave));
    EXPECT_EQ(engine.reverbParamPushCount(), afterInit + 2) << "a change must be pushed";

    // A new effect after a restart holds nothing, so the same set is pushed.
    engine.setReverbParams(reverbPresetParams(ReverbPreset::Generic));
    engine.shutdown();
    ASSERT_TRUE(TestAudio::openNullAudioDevice(engine));
    EXPECT_EQ(engine.reverbParamPushCount(), afterInit + 4) << "init must seed the new effect";
}

// --- Lost device ----------------------------------------------------------

TEST(AudioEngineFailures, LostDeviceMakesEngineUnavailableAndStillFreesBuffers)
{
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Notify);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav(uniqueName("clip.wav"), 0.2f, 1);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    const unsigned int buffer = engine.loadBuffer(wav.string());
    ASSERT_NE(buffer, 0u);

    EXPECT_FALSE(engine.onDeviceDisconnected());
    EXPECT_FALSE(engine.isAvailable());
    EXPECT_EQ(engine.playSound2D(wav.string(), 1.0f), 0u);

    engine.flushBufferCache();
    EXPECT_EQ(engine.getBufferCacheSize(), 0u);
    EXPECT_FALSE(alIsBuffer(buffer)) << "the flush dropped the entry but leaked the buffer";

    engine.shutdown();
}

TEST(AudioEngineFailures, ShutdownFreesALostDevice)
{
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Notify);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const auto wav = TestAudio::writeTestWav(uniqueName("clip.wav"), 0.2f, 1);
    const Testing::ScopedTempFiles wavCleanup{{wav.string()}};
    ASSERT_NE(engine.loadBuffer(wav.string()), 0u);
    engine.onDeviceDisconnected();
    engine.shutdown();
    EXPECT_EQ(engine.getBufferCacheSize(), 0u) << "shutdown skipped a lost device";
}

TEST(AudioEngineFailures, LostDeviceUnderNotifyOffersAReopenThatBringsAudioBack)
{
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Notify);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    int offers = 0;
    engine.setDeviceChangeListener([&](AudioDeviceChange change)
    {
        ++offers;
        EXPECT_EQ(change, AudioDeviceChange::Lost);
    });
    EXPECT_FALSE(engine.onDeviceDisconnected());
    EXPECT_FALSE(engine.isAvailable());
    EXPECT_EQ(offers, 1) << "Notify must tell the UI";

    EXPECT_TRUE(engine.reopenToDefaultDevice());
    EXPECT_TRUE(engine.isAvailable()) << "a reopen must bring a lost device back";
}

TEST(AudioEngineFailures, AudioSystemPollsALostDeviceBackUnderAuto)
{
    AudioSystem system;
    AudioEngine& engine = system.getAudioEngine();
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Notify);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    engine.onDeviceDisconnected();
    ASSERT_FALSE(engine.isAvailable());

    // The user switches to Auto and a new default device appears.
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Auto);
    engine.onDeviceChanged();
    system.update(1.0f / 60.0f);
    EXPECT_TRUE(engine.isAvailable()) << "an unavailable engine was never polled";
}

TEST(AudioEngineFailures, ANewDefaultDeviceUnderAutoIsOpened)
{
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Auto);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    engine.onDeviceChanged();
    EXPECT_TRUE(engine.pollAndHandleDeviceChange()) << "the real driver refused the device";
    EXPECT_TRUE(engine.isAvailable());
}

TEST(AudioEngineFailures, LostDeviceUnderAutoReopensOntoTheDefault)
{
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Auto);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    EXPECT_TRUE(engine.onDeviceDisconnected());
    EXPECT_TRUE(engine.isAvailable());
}

namespace
{
/// An engine on the null device that loses it, with a clock the test moves and
/// counted, faked driver calls. Jobs run inside the poll that starts them.
struct LostDeviceRig
{
    using Clock = std::chrono::steady_clock;

    AudioEngine engine;
    JobSystem jobs{JobSystemConfig{0}};
    Clock::time_point now{};
    bool plugged = true;
    int reopens = 0;
    std::vector<std::chrono::milliseconds> probedAt;  ///< Since the loss.
    bool ready = false;

    explicit LostDeviceRig(DeviceHotSwapMode mode)
    {
        engine.setDeviceHotSwapMode(mode);
        ready = TestAudio::openNullAudioDevice(engine);
        engine.setRetryClock([this] { return now; });
        engine.setDeviceConnectedQuery([this] { return plugged; });
        engine.setDeviceReopenCall([this](const char*) { ++reopens; return plugged; });
        engine.setDeviceProbeCall([this]
        {
            probedAt.push_back(std::chrono::duration_cast<std::chrono::milliseconds>(
                now - Clock::time_point{}));
            return plugged;
        });
    }

    bool poll() { return engine.pollAndHandleDeviceChange(&jobs); }

    void lose()
    {
        plugged = false;
        poll();
    }

    /// Polls every 100 ms for @a time.
    void pollFor(std::chrono::milliseconds time)
    {
        constexpr std::chrono::milliseconds STEP(100);
        for (std::chrono::milliseconds t(0); t < time; t += STEP)
        {
            now += STEP;
            poll();
        }
    }
};
}  // namespace

TEST(AudioEngineFailures, AutoTriesALostDeviceLessAndLessOften)
{
    LostDeviceRig rig(DeviceHotSwapMode::Auto);
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    rig.lose();
    ASSERT_FALSE(rig.engine.isAvailable());
    EXPECT_EQ(rig.reopens, 1);

    rig.pollFor(std::chrono::seconds(95));
    // Each wait starts one poll after the probe, when its answer is read.
    std::vector<long long> waits;
    std::chrono::milliseconds last(0);
    for (const auto at : rig.probedAt)
    {
        waits.push_back((at - last).count());
        last = at;
    }
    EXPECT_EQ(waits, (std::vector<long long>{2000, 4100, 8100, 16100, 30100, 30100}));
    EXPECT_EQ(rig.reopens, 1) << "reopened though no device opens";
}

TEST(AudioEngineFailures, AutoBringsAReplugedDeviceBackOnce)
{
    LostDeviceRig rig(DeviceHotSwapMode::Auto);
    if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
    rig.lose();
    rig.now += std::chrono::seconds(2);
    rig.plugged = true;
    EXPECT_FALSE(rig.poll()) << "the poll that starts a probe does not reopen";
    rig.engine.onDeviceChanged();  // the driver tells of the same device, late

    EXPECT_TRUE(rig.poll()) << "the replugged device was never tried";
    EXPECT_TRUE(rig.engine.isAvailable());
    rig.pollFor(std::chrono::seconds(60));
    EXPECT_EQ(rig.reopens, 2) << "the device was opened again for its own event";
    EXPECT_EQ(rig.probedAt.size(), 1u);
}

TEST(AudioEngineFailures, NotifyAndOffNeverTryALostDevice)
{
    for (const auto mode : {DeviceHotSwapMode::Notify, DeviceHotSwapMode::Off})
    {
        LostDeviceRig rig(mode);
        if (!rig.ready) GTEST_SKIP() << "no OpenAL device could be opened";
        rig.lose();
        ASSERT_FALSE(rig.engine.isAvailable());
        rig.plugged = true;
        rig.pollFor(std::chrono::seconds(60));
        EXPECT_TRUE(rig.probedAt.empty()) << deviceHotSwapModeLabel(mode);
        EXPECT_EQ(rig.reopens, 0) << deviceHotSwapModeLabel(mode);
        EXPECT_FALSE(rig.engine.isAvailable()) << deviceHotSwapModeLabel(mode);
    }
}

// A probe can take seconds: the poll must not wait for it, and the engine may
// be gone before it ends. The fake cannot show OpenAL's own lock (DeviceProbe).
TEST(AudioEngineFailures, ThePollDoesNotWaitForASlowProbeAndTheEngineMayGoFirst)
{
    const auto release = std::make_shared<std::atomic<bool>>(false);
    const auto finished = std::make_shared<std::atomic<bool>>(false);
    {
        JobSystem jobs(JobSystemConfig{1});
        auto engine = std::make_unique<AudioEngine>();
        engine->setDeviceHotSwapMode(DeviceHotSwapMode::Auto);
        if (!TestAudio::openNullAudioDevice(*engine))
        {
            GTEST_SKIP() << "no OpenAL device could be opened";
        }
        std::chrono::steady_clock::time_point now{};
        engine->setRetryClock([&now] { return now; });
        engine->setDeviceConnectedQuery([] { return false; });
        engine->setDeviceReopenCall([](const char*) { return false; });
        engine->setDeviceProbeCall([release, finished]
        {
            for (int ms = 0; ms < 2000 && !release->load(); ++ms)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            finished->store(true);
            return true;
        });
        engine->pollAndHandleDeviceChange(&jobs);
        now += std::chrono::seconds(2);
        engine->pollAndHandleDeviceChange(&jobs);
        EXPECT_FALSE(finished->load()) << "the poll waited for the probe";
        for (int ms = 0; ms < 1000 && !engine->isDeviceProbeRunning(); ++ms)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_TRUE(engine->isDeviceProbeRunning());
        engine.reset();
        EXPECT_FALSE(finished->load()) << "the engine waited for the probe";
        release->store(true);
    }
    EXPECT_TRUE(finished->load());
}

// The one background worker may be busy with a bake for minutes.
TEST(AudioEngineFailures, ADeviceChangeIsActedOnWhileTheProbeIsStillQueued)
{
    std::atomic<bool> release{false};
    std::atomic<int> probes{0};
    std::atomic<bool> last{false};
    JobSystem jobs(JobSystemConfig{1});
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Auto);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    jobs.submitBackground([&release]
    {
        for (int ms = 0; ms < 5000 && !release.load(); ++ms)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    std::chrono::steady_clock::time_point now{};
    bool plugged = false;
    engine.setRetryClock([&now] { return now; });
    engine.setDeviceConnectedQuery([&plugged] { return plugged; });
    engine.setDeviceReopenCall([&plugged](const char*) { return plugged; });
    engine.setDeviceProbeCall([&probes] { ++probes; return true; });
    engine.pollAndHandleDeviceChange(&jobs);
    now += std::chrono::seconds(2);
    engine.pollAndHandleDeviceChange(&jobs);  // queues a probe behind the long job
    ASSERT_FALSE(engine.isAvailable());

    plugged = true;
    engine.onDeviceChanged();
    EXPECT_TRUE(engine.pollAndHandleDeviceChange(&jobs)) << "the change waited for the queue";
    EXPECT_TRUE(engine.isAvailable());

    release.store(true);
    jobs.submitBackground([&last] { last.store(true); });
    for (int ms = 0; ms < 5000 && !last.load(); ++ms)
    {
        jobs.drainMainThreadQueue();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_TRUE(last.load());
    EXPECT_EQ(probes.load(), 0) << "a probe nobody needs opened a device";
}

TEST(AudioEngineFailures, PollNoticesAnUnpluggedDevice)
{
    AudioEngine engine;
    engine.setDeviceHotSwapMode(DeviceHotSwapMode::Notify);
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    EXPECT_FALSE(engine.pollAndHandleDeviceChange());
    EXPECT_TRUE(engine.isAvailable()) << "the null device reads connected";

    engine.setDeviceConnectedQuery([] { return false; });
    EXPECT_FALSE(engine.pollAndHandleDeviceChange());
    EXPECT_FALSE(engine.isAvailable()) << "the poll missed the unplugged device";
}

// --- IR preload -----------------------------------------------------------

TEST(AudioEngineFailures, PreloadPoolsWhatFitsAndEvictsNothing)
{
    JobSystemConfig inlineJobs;
    inlineJobs.numWorkers = 0;  // the file is read before the call returns
    JobSystem jobs(inlineJobs);
    const auto preload = [&jobs](AudioEngine& device, const std::vector<std::string>& irs)
    {
        for (const std::string& ir : irs) EXPECT_TRUE(device.preloadReverbIr(ir, jobs));
    };
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    std::vector<std::string> paths;
    Testing::ScopedTempFiles cleanup;
    for (int i = 0; i < 3; ++i)
    {
        paths.push_back(TestAudio::writeTestWav(
            uniqueName("ir_" + std::to_string(i) + ".wav"), 0.2f, 2).string());
        cleanup.add(paths.back());
    }
    preload(engine, paths);
    EXPECT_EQ(engine.reverbIrCount(), 3u);
    const size_t oneIr = engine.reverbIrPoolBytes() / 3;

    // Room for two and a half: the third must not evict the first.
    AudioEngine tight;
    ASSERT_TRUE(TestAudio::openNullAudioDevice(tight));
    tight.setReverbIrPoolLimitBytes(oneIr * 5 / 2);
    preload(tight, paths);
    EXPECT_EQ(tight.reverbIrCount(), 2u);
    EXPECT_LE(tight.reverbIrPoolBytes(), tight.reverbIrPoolLimitBytes());

    // Room for none.
    AudioEngine full;
    ASSERT_TRUE(TestAudio::openNullAudioDevice(full));
    full.setReverbIrPoolLimitBytes(oneIr / 2);
    preload(full, paths);
    EXPECT_EQ(full.reverbIrCount(), 0u);
}

// Asking for one room's file threw the other's finished answer away, so two
// rooms asked for in turn were read over and over and never heard.
TEST(AudioEngineFailures, AFinishedIrWaitsForTheRoomThatAskedForIt_1794)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    JobSystem jobs(JobSystemConfig{1});
    Testing::ScopedTempFiles cleanup;
    std::vector<std::string> paths;
    for (const char* name : {"near.wav", "next.wav", "left.wav", "far.wav"})
    {
        paths.push_back(TestAudio::writeTestWav(uniqueName(name), 0.2f, 2).string());
        cleanup.add(paths.back());
    }
    const auto askAndWait = [&](const std::string& path)
    {
        const unsigned int buffer = engine.requestReverbIr(path, jobs);
        for (int ms = 0; ms < 5000 && !engine.reverbIrReadsDone(); ++ms)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return buffer;
    };
    askAndWait(paths[0]);
    askAndWait(paths[1]);
    EXPECT_NE(askAndWait(paths[0]), 0u) << "the first room's answer was thrown away";
    EXPECT_NE(askAndWait(paths[1]), 0u) << "the second room's answer was thrown away";

    askAndWait(paths[2]);  // a room the listener then leaves
    for (int i = 0; i < 100; ++i) askAndWait(paths[0]);
    askAndWait(paths[3]);
    EXPECT_FALSE(engine.isReadingReverbIr(paths[2])) << "a left room's answer is kept for ever";
}
#endif

}  // namespace Vestige::AudioEngineFailures::Test
