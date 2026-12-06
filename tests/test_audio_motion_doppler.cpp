// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_motion_doppler.cpp
/// @brief 3D_E-1057 (D-14, C-400) — Doppler is driven by motion.
///
/// Listener and source velocity come from frame-to-frame positions, not from
/// a hand-typed field. `deriveVelocity` is the pure rule; the AudioSystem
/// test checks that a moving camera reaches the audio engine as listener
/// velocity (null device; skips where none opens; POSIX only).

#include "audio/audio_doppler.h"
#include "audio/audio_engine.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "renderer/camera.h"
#include "systems/audio_system.h"

#include <gtest/gtest.h>

#include <cstdlib>

using namespace Vestige;

TEST(AudioMotionDoppler, VelocityIsDistanceOverTime_1057)
{
    const glm::vec3 v = deriveVelocity(glm::vec3(0.0f), glm::vec3(0.5f, 0.0f, 0.0f),
                                       0.1f);
    EXPECT_NEAR(v.x, 5.0f, 1e-4f);
    EXPECT_NEAR(v.y, 0.0f, 1e-4f);
    EXPECT_NEAR(v.z, 0.0f, 1e-4f);
}

TEST(AudioMotionDoppler, TeleportGivesZeroVelocity_1057)
{
    const glm::vec3 v = deriveVelocity(glm::vec3(0.0f), glm::vec3(500.0f, 0.0f, 0.0f),
                                       1.0f / 60.0f);
    EXPECT_EQ(v, glm::vec3(0.0f));
}

TEST(AudioMotionDoppler, SpeedIsClamped_1057)
{
    VelocityDerivationLimits limits;
    limits.maxSpeed = 40.0f;
    const glm::vec3 v = deriveVelocity(glm::vec3(0.0f), glm::vec3(2.0f, 0.0f, 0.0f),
                                       0.01f, limits);  // 200 m/s raw
    EXPECT_NEAR(glm::length(v), 40.0f, 1e-3f);
    EXPECT_GT(v.x, 0.0f);
}

TEST(AudioMotionDoppler, NoTimeGivesZeroVelocity_1057)
{
    EXPECT_EQ(deriveVelocity(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), 0.0f),
              glm::vec3(0.0f));
}

TEST(AudioMotionDoppler, TrackerFirstSightIsStill_ThenMoves_1057)
{
    MotionVelocityTracker tracker;
    constexpr float dt = 1.0f / 60.0f;
    EXPECT_EQ(tracker.update(7, glm::vec3(5.0f, 0.0f, 0.0f), dt), glm::vec3(0.0f));
    const glm::vec3 v = tracker.update(7, glm::vec3(5.1f, 0.0f, 0.0f), dt);
    EXPECT_NEAR(v.x, 6.0f, 1e-2f);
    // another key has its own history
    EXPECT_EQ(tracker.update(8, glm::vec3(50.0f), dt), glm::vec3(0.0f));
}

TEST(AudioMotionDoppler, TrackerForgetsGoneKeys_1057)
{
    MotionVelocityTracker tracker;
    tracker.update(1, glm::vec3(0.0f), 0.016f);
    tracker.update(2, glm::vec3(0.0f), 0.016f);
    tracker.forgetGone([](std::uint32_t k) { return k == 1; });
    EXPECT_EQ(tracker.size(), 1u);
    // key 1 reads as a first frame again
    EXPECT_EQ(tracker.update(1, glm::vec3(1.0f, 0.0f, 0.0f), 0.016f), glm::vec3(0.0f));
}

#ifndef _WIN32
namespace
{
bool openSystem(Engine& engine, AudioSystem& audio)
{
    ::setenv("ALSOFT_DRIVERS", "null", 1);
    audio.initialize(engine);
    ::unsetenv("ALSOFT_DRIVERS");
    return audio.isAvailable();
}
}  // namespace

TEST(AudioMotionDoppler, MovingCameraSetsListenerVelocity_1057)
{
    Engine engine;
    AudioSystem audio;
    if (!openSystem(engine, audio))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    constexpr float dt = 1.0f / 60.0f;
    engine.getCamera().setPosition(glm::vec3(0.0f));
    audio.update(dt);  // first frame: nothing to difference against
    EXPECT_EQ(audio.getAudioEngine().getListenerVelocity(), glm::vec3(0.0f));

    engine.getCamera().setPosition(glm::vec3(0.1f, 0.0f, 0.0f));
    audio.update(dt);
    EXPECT_NEAR(audio.getAudioEngine().getListenerVelocity().x, 6.0f, 1e-2f)
        << "a moving camera left the listener velocity at zero";
    audio.shutdown();
}

#endif
