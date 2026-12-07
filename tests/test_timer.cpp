// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_timer.cpp
/// @brief Unit tests for the Timer class.
/// @details Timer uses `std::chrono::steady_clock` internally, so these
///          tests are pure unit tests — no GLFW / windowing / display
///          dependency. Adding a monotonic-sleep test to verify that
///          elapsed time actually advances in wall time.
#include "core/timer.h"

#include <chrono>
#include <thread>

#include <gtest/gtest.h>

TEST(TimerTest, InitialState)
{
    Vestige::Timer timer;
    // Before first update, delta time should be 0
    EXPECT_FLOAT_EQ(timer.getDeltaTime(), 0.0f);
    EXPECT_EQ(timer.getFps(), 0);
}

TEST(TimerTest, UpdateReturnsDeltaTime)
{
    Vestige::Timer timer;
    float dt = timer.update();
    // Delta time should be non-negative
    EXPECT_GE(dt, 0.0f);
    // And should match getDeltaTime()
    EXPECT_FLOAT_EQ(dt, timer.getDeltaTime());
}

TEST(TimerTest, DeltaTimeIsClamped)
{
    Vestige::Timer timer;
    // A frame much longer than the 0.25 s clamp (a breakpoint, a long load).
    // sleep_for never returns early by this much, so the raw delta is > 0.25.
    std::this_thread::sleep_for(std::chrono::milliseconds(350));
    float dt = timer.update();
    EXPECT_FLOAT_EQ(dt, 0.25f);
    EXPECT_FLOAT_EQ(timer.getDeltaTime(), 0.25f);
}

TEST(TimerTest, ElapsedTimeIncreases)
{
    Vestige::Timer timer;
    double time1 = timer.getElapsedTime();
    timer.update();
    double time2 = timer.getElapsedTime();
    EXPECT_GE(time2, time1);
}

TEST(TimerTest, ElapsedTimeAdvancesWithWallClock)
{
    Vestige::Timer timer;
    double before = timer.getElapsedTime();
    // Sleep for a measurable-but-short interval. 10 ms is large enough
    // that steady_clock resolution on every supported platform will
    // register the advance, small enough that the test stays fast.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    double after = timer.getElapsedTime();
    // Threshold deliberately well below the 10 ms sleep — POSIX permits
    // sleep_for to return slightly early, and under ASAN/LSAN the
    // instrumentation adds enough jitter that a 5 ms floor would
    // occasionally bite. 1 ms is a safe POSIX-monotonic floor.
    EXPECT_GT(after - before, 0.001);
}

TEST(TimerTest, FrameRateCapRoundTrip)
{
    Vestige::Timer timer;
    EXPECT_EQ(timer.getFrameRateCap(), 0);  // uncapped by default

    timer.setFrameRateCap(60);
    EXPECT_EQ(timer.getFrameRateCap(), 60);

    timer.setFrameRateCap(0);
    EXPECT_EQ(timer.getFrameRateCap(), 0);
}

// Fixed-step mode (--demo-capture): every update() is exactly one step and
// the elapsed clock is simulated, however long a frame really takes.
TEST(TimerTest, FixedStepAdvancesExactlyOneStepPerUpdate)
{
    Vestige::Timer timer;
    EXPECT_FALSE(timer.isFixedStep());
    timer.setFixedStep(1.0 / 30.0);
    EXPECT_TRUE(timer.isFixedStep());

    const double start = timer.getElapsedTime();
    for (int i = 0; i < 30; ++i)
    {
        // A slow frame must not stretch the step.
        std::this_thread::sleep_for(std::chrono::milliseconds(i == 5 ? 60 : 0));
        EXPECT_FLOAT_EQ(timer.update(), 1.0f / 30.0f);
        EXPECT_FLOAT_EQ(timer.getDeltaTime(), 1.0f / 30.0f);
    }
    EXPECT_NEAR(timer.getElapsedTime() - start, 1.0, 1e-9);
}

TEST(TimerTest, FixedStepOffReturnsToRealTime)
{
    Vestige::Timer timer;
    timer.setFixedStep(0.5);
    timer.update();
    timer.setFixedStep(0.0);
    EXPECT_FALSE(timer.isFixedStep());
    const double before = timer.getElapsedTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    EXPECT_GT(timer.getElapsedTime() - before, 0.001);
}

// 3D_E-0791: in fixed-step capture the simulation advances by the step, but the
// real frame time (what the profiler must record) is what the frame took.
TEST(TimerTest, RealDeltaIsWallTimeInFixedStepMode)
{
    Vestige::Timer timer;
    timer.setFixedStep(1.0);  // far from the real frame time below
    timer.update();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    timer.update();

    EXPECT_FLOAT_EQ(timer.getDeltaTime(), 1.0f);
    EXPECT_GT(timer.getRealDeltaTime(), 0.015f);
    EXPECT_LT(timer.getRealDeltaTime(), 0.5f);
}

TEST(TimerTest, RealDeltaIsNotClampedLikeSimulationDelta)
{
    Vestige::Timer timer;
    timer.update();
    // A frame longer than the 0.25 s clamp: the simulation delta is clamped,
    // the real delta (what the profiler records) is the full frame time.
    std::this_thread::sleep_for(std::chrono::milliseconds(350));
    timer.update();
    EXPECT_FLOAT_EQ(timer.getDeltaTime(), 0.25f);
    EXPECT_GT(timer.getRealDeltaTime(), 0.25f);
}
