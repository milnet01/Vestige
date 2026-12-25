// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_pause_menu.cpp
/// @brief 3D_E-1746 — a pause menu holds every sound of the world and lets the
///        same sounds carry on after; music and menu clicks play on.
#include "audio/audio_engine.h"
#include "audio_device_helpers.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <string>
#include <thread>

#ifndef _WIN32

using namespace Vestige;

namespace
{

/// Runs until @a done, for at most ten seconds. The null device plays in real
/// time on its own thread.
bool waitFor(const std::function<bool()>& done)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done())
    {
        if (std::chrono::steady_clock::now() > end)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

class PauseMenuSoundTest : public ::testing::Test
{
protected:
    AudioEngine m_audio;
    std::string m_wav;
    Testing::ScopedTempFiles m_cleanup;

    void SetUp() override
    {
        if (!TestAudio::openNullAudioDevice(m_audio))
        {
            GTEST_SKIP() << "no OpenAL device could be opened";
        }
        m_wav = TestAudio::writeTestWav("pause_menu.wav", 30.0f).string();
        m_cleanup.add(m_wav);
    }
    void TearDown() override { m_audio.shutdown(); }

    unsigned int play(AudioBus bus)
    {
        return m_audio.playSound(m_wav, glm::vec3(0.0f), 1.0f, false, bus);
    }
    float seconds(unsigned int source) const
    {
        return m_audio.playbackSeconds(source).value_or(-1.0f);
    }
};

} // namespace

TEST_F(PauseMenuSoundTest, MusicPlaysOnAndAFootstepResumesWhereItWas)
{
    const unsigned int music = play(AudioBus::Music);
    const unsigned int footstep = play(AudioBus::Sfx);
    ASSERT_NE(music, 0u);
    ASSERT_NE(footstep, 0u);
    const std::uint64_t ticket = m_audio.playbackTicket(footstep);
    ASSERT_TRUE(waitFor([&] { return seconds(footstep) > 0.05f; }));

    m_audio.setWorldPaused(true);
    EXPECT_TRUE(m_audio.isSourcePlaying(music));
    EXPECT_FALSE(m_audio.isSourcePlaying(footstep));
    const float heldAt = seconds(footstep);
    const float musicAt = seconds(music);
    ASSERT_TRUE(waitFor([&] { return seconds(music) > musicAt + 0.2f; })) << "the music stopped";
    m_audio.updateGains();  // the per-frame pass that frees ended voices
    EXPECT_FLOAT_EQ(seconds(footstep), heldAt) << "the footstep went on while paused";
    EXPECT_TRUE(m_audio.isOwnedPlaybackPlaying(footstep, ticket))
        << "its owner would take the held sound for a finished one";

    m_audio.setWorldPaused(false);
    EXPECT_TRUE(m_audio.isSourcePlaying(footstep));
    EXPECT_EQ(m_audio.playbackTicket(footstep), ticket);
    // Both sounds started together, so the footstep now trails the music.
    const float resumedAt = seconds(footstep);
    EXPECT_GE(resumedAt, heldAt) << "the footstep started over";
    EXPECT_LT(resumedAt, seconds(music) - 0.1f) << "the footstep skipped the paused time";
}

TEST_F(PauseMenuSoundTest, AMenuClickSoundsAndAWorldSoundWaits)
{
    m_audio.setWorldPaused(true);
    const unsigned int click = m_audio.playSound2D(m_wav);  // the Ui bus
    const unsigned int voice = play(AudioBus::Voice);
    ASSERT_NE(click, 0u);
    ASSERT_NE(voice, 0u);
    EXPECT_TRUE(m_audio.isSourcePlaying(click));
    EXPECT_FALSE(m_audio.isSourcePlaying(voice));
    EXPECT_TRUE(m_audio.isOwnedPlaybackPlaying(voice, m_audio.playbackTicket(voice)));

    m_audio.setWorldPaused(false);
    EXPECT_TRUE(m_audio.isSourcePlaying(voice));
}

#endif
