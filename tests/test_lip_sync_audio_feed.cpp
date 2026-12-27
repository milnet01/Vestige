// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_lip_sync_audio_feed.cpp
/// @brief 3D_E-1414 — an audio thread hands its samples to LipSyncPlayer.
///
/// The two threaded tests are the ones to run under ThreadSanitizer.
#include "alloc_counter.h"
#include "animation/facial_animation.h"
#include "animation/lip_sync.h"
#include "utils/spsc_ring.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

using namespace Vestige;

TEST(SpscRing, FullRingTakesWhatFitsAndKeepsOrder)
{
    SpscRing<int> ring(3);  // rounded up to 4
    ASSERT_EQ(ring.capacity(), 4u);
    const int in[] = {1, 2, 3, 4, 5, 6};
    EXPECT_EQ(ring.push(in, 6), 4u);
    EXPECT_EQ(ring.push(in, 1), 0u) << "a full ring must drop, not overwrite";

    int out[4] = {};
    ASSERT_EQ(ring.pop(out, 3), 3u);
    EXPECT_EQ(out[2], 3);
    EXPECT_EQ(ring.push(in + 4, 2), 2u) << "freed slots, across the wrap";
    ASSERT_EQ(ring.pop(out, 4), 3u);
    EXPECT_EQ(out[0], 4);
    EXPECT_EQ(out[2], 6);
    EXPECT_EQ(ring.pop(out, 4), 0u);
}

TEST(SpscRing, EveryValueCrossesOnceInOrder)
{
    static constexpr int kTotal = 200000;
    SpscRing<int> ring(256);
    std::thread producer([&ring]
    {
        int block[37];
        for (int next = 0; next < kTotal;)
        {
            int count = 0;
            while (count < 37 && next + count < kTotal)
            {
                block[count] = next + count;
                ++count;
            }
            const auto taken = static_cast<int>(ring.push(block, static_cast<size_t>(count)));
            next += taken;
            if (taken == 0)
            {
                std::this_thread::yield();
            }
        }
    });

    int expected = 0;
    bool inOrder = true;
    std::vector<int> out(64);
    while (expected < kTotal)
    {
        const size_t count = ring.pop(out.data(), out.size());
        for (size_t i = 0; i < count; ++i)
        {
            inOrder = inOrder && out[i] == expected;
            ++expected;
        }
        if (count == 0)
        {
            std::this_thread::yield();
        }
    }
    producer.join();
    EXPECT_TRUE(inOrder);
    EXPECT_EQ(ring.pop(out.data(), 1), 0u);
}

// Each block is silent but for one spike, at a place that moves through the
// block, so the analyzer hears a block only if that very sample reached it.
TEST(LipSyncAudioFeed, AnalyzerHearsEverySampleOfASecondThread_1414)
{
    constexpr int kBlocks = 512;
    constexpr size_t kBlockSize = 512;
    FacialAnimator face;
    LipSyncPlayer player;
    player.setFacialAnimator(&face);
    player.enableAmplitudeMode();
    player.enableAudioFeed(48000);
    player.play();

    std::atomic<int> pushed{0};
    std::atomic<int> heard{0};
    std::thread audio([&]
    {
        std::vector<float> block(kBlockSize, 0.0f);
        for (int b = 0; b < kBlocks; ++b)
        {
            block.assign(kBlockSize, 0.0f);
            block[static_cast<size_t>(b) % kBlockSize] = 1.0f;
            EXPECT_EQ(player.pushAudioSamples(block.data(), block.size()), kBlockSize);
            pushed.store(b + 1, std::memory_order_release);
            while (heard.load(std::memory_order_acquire) <= b)
            {
                std::this_thread::yield();
            }
        }
    });

    int missed = 0;
    const float oneSpike = std::sqrt(1.0f / static_cast<float>(kBlockSize));
    for (int b = 0; b < kBlocks; ++b)
    {
        while (pushed.load(std::memory_order_acquire) <= b)
        {
            std::this_thread::yield();
        }
        player.update(1.0f / 60.0f);
        missed += std::abs(player.getAnalyzer().getRMS() - oneSpike) < 1e-4f ? 0 : 1;
        heard.store(b + 1, std::memory_order_release);
    }
    audio.join();
    EXPECT_EQ(missed, 0);
}

// The same with no hand-shake: the audio thread runs free, as a real one does.
TEST(LipSyncAudioFeed, FreeRunningThreadAndUpdatesDoNotRace_1414)
{
    FacialAnimator face;
    LipSyncPlayer player;
    player.setFacialAnimator(&face);
    player.enableAmplitudeMode();
    player.enableAudioFeed(48000);
    player.play();

    std::atomic<bool> done{false};
    std::thread audio([&]
    {
        std::vector<float> block(256, 0.5f);
        for (int b = 0; b < 2000; ++b)
        {
            player.pushAudioSamples(block.data(), block.size());
        }
        done.store(true);
    });
    float loudest = 0.0f;
    while (!done.load())
    {
        player.update(1.0f / 60.0f);
        loudest = std::max(loudest, player.getAnalyzer().getRMS());
    }
    audio.join();
    player.update(1.0f / 60.0f);
    loudest = std::max(loudest, player.getAnalyzer().getRMS());
    EXPECT_NEAR(loudest, 0.5f, 1e-3f);
}

TEST(LipSyncAudioFeed, MouthClosesWhenTheThreadStopsFeeding_1414)
{
    FacialAnimator face;
    LipSyncPlayer player;
    player.setFacialAnimator(&face);
    player.enableAmplitudeMode();
    player.enableAudioFeed(48000);
    player.play();
    const std::vector<float> loud(1024, 0.5f);
    ASSERT_EQ(player.pushAudioSamples(loud.data(), loud.size()), loud.size());
    player.update(1.0f / 60.0f);
    ASSERT_GT(player.getAnalyzer().getRMS(), 0.0f);

    player.update(1.0f / 60.0f);
    EXPECT_GT(player.getAnalyzer().getRMS(), 0.0f) << "one empty frame is only a gap between blocks";
    for (int frame = 0; frame < 10; ++frame)
    {
        player.update(1.0f / 60.0f);
    }
    EXPECT_FLOAT_EQ(player.getAnalyzer().getRMS(), 0.0f);
}

TEST(LipSyncAudioFeed, HandOffAndUpdateAllocateNothing_1414)
{
    FacialAnimator face;
    LipSyncPlayer player;
    player.setFacialAnimator(&face);
    player.enableAmplitudeMode();
    player.enableAudioFeed(48000);
    player.play();
    const std::vector<float> block(1024, 0.5f);
    player.pushAudioSamples(block.data(), block.size());
    player.update(1.0f / 60.0f);

    Vestige::Test::AllocationCounter allocations;
    for (int frame = 0; frame < 30; ++frame)
    {
        player.pushAudioSamples(block.data(), block.size());
        player.update(1.0f / 60.0f);
    }
    EXPECT_EQ(allocations.count(), 0u);
}

TEST(LipSyncAudioFeed, PushWithoutAFeedTakesNothing_1414)
{
    LipSyncPlayer player;
    const float sample = 1.0f;
    EXPECT_EQ(player.pushAudioSamples(&sample, 1), 0u);
}
