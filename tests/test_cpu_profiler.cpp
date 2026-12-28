// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cpu_profiler.cpp
/// @brief Unit tests for the CpuProfiler.
#include "profiler/cpu_profiler.h"

#include <gtest/gtest.h>

#include <chrono>

using namespace Vestige;

namespace
{
/// The time a test's profiler reads; a test moves it on by hand.
CpuProfiler::TimePoint g_now{};

CpuProfiler::TimePoint testNow()
{
    return g_now;
}

void passMs(int ms)
{
    g_now += std::chrono::milliseconds(ms);
}
} // namespace

// =============================================================================
// CpuProfilerTest — Frame lifecycle and scope recording
// =============================================================================

TEST(CpuProfilerTest, LastFrameIsEmptyBeforeFirstEndFrame)
{
    CpuProfiler profiler;
    EXPECT_TRUE(profiler.getLastFrame().empty());
    EXPECT_FLOAT_EQ(profiler.getTotalCpuTimeMs(), 0.0f);
}

TEST(CpuProfilerTest, BeginEndFrameRecordsTheTimeBetween)
{
    CpuProfiler profiler(&testNow);
    profiler.beginFrame();
    passMs(5);
    profiler.endFrame();

    EXPECT_FLOAT_EQ(profiler.getTotalCpuTimeMs(), 5.0f);
}

TEST(CpuProfilerTest, PushPopScopeRecordsOneEntry)
{
    CpuProfiler profiler;
    profiler.beginFrame();
    profiler.pushScope("TestScope");
    profiler.popScope();
    profiler.endFrame();

    const auto& frame = profiler.getLastFrame();
    ASSERT_EQ(frame.size(), 1u);
    EXPECT_STREQ(frame[0].name, "TestScope");
    EXPECT_GE(frame[0].endMs, frame[0].startMs);
    EXPECT_EQ(frame[0].parentIndex, -1);
    EXPECT_EQ(frame[0].depth, 0);
}

TEST(CpuProfilerTest, NestedScopesRecordParentAndDepth)
{
    CpuProfiler profiler;
    profiler.beginFrame();

    profiler.pushScope("Outer");
    profiler.pushScope("Inner");
    profiler.popScope();   // Inner
    profiler.popScope();   // Outer

    profiler.endFrame();

    const auto& frame = profiler.getLastFrame();
    ASSERT_EQ(frame.size(), 2u);

    // Outer scope
    EXPECT_STREQ(frame[0].name, "Outer");
    EXPECT_EQ(frame[0].parentIndex, -1);
    EXPECT_EQ(frame[0].depth, 0);

    // Inner scope
    EXPECT_STREQ(frame[1].name, "Inner");
    EXPECT_EQ(frame[1].parentIndex, 0);
    EXPECT_EQ(frame[1].depth, 1);

    // Inner should be fully contained within Outer's time span
    EXPECT_GE(frame[1].startMs, frame[0].startMs);
    EXPECT_LE(frame[1].endMs, frame[0].endMs);
}

TEST(CpuProfilerTest, MultipleScopesAtSameDepth)
{
    CpuProfiler profiler;
    profiler.beginFrame();

    profiler.pushScope("A");
    profiler.popScope();

    profiler.pushScope("B");
    profiler.popScope();

    profiler.pushScope("C");
    profiler.popScope();

    profiler.endFrame();

    const auto& frame = profiler.getLastFrame();
    ASSERT_EQ(frame.size(), 3u);

    EXPECT_STREQ(frame[0].name, "A");
    EXPECT_STREQ(frame[1].name, "B");
    EXPECT_STREQ(frame[2].name, "C");

    for (size_t i = 0; i < 3; i++)
    {
        EXPECT_EQ(frame[i].parentIndex, -1);
        EXPECT_EQ(frame[i].depth, 0);
    }
}

TEST(CpuProfilerTest, BeginFrameClearsPreviousScopes)
{
    CpuProfiler profiler;

    // First frame with some scopes
    profiler.beginFrame();
    profiler.pushScope("OldScope");
    profiler.popScope();
    profiler.endFrame();

    ASSERT_EQ(profiler.getLastFrame().size(), 1u);

    // Second frame with no scopes — should snapshot as empty
    profiler.beginFrame();
    profiler.endFrame();

    EXPECT_TRUE(profiler.getLastFrame().empty());
}

TEST(CpuProfilerTest, ScopeTimingsAreRelativeToFrameStart)
{
    CpuProfiler profiler;
    profiler.beginFrame();

    profiler.pushScope("First");
    profiler.popScope();
    profiler.endFrame();

    const auto& frame = profiler.getLastFrame();
    ASSERT_EQ(frame.size(), 1u);

    // Slice 18 Ts1 strengthening: pin the start time to be smaller
    // than the total frame time, not a literal `< 100ms` (a bug
    // where `startMs` was wall-clock epoch would also satisfy that
    // on any machine that booted < 100ms ago — never). The frame-
    // relative ceiling fails the moment startMs leaks an absolute time.
    const float totalMs = profiler.getTotalCpuTimeMs();
    EXPECT_LT(frame[0].startMs, totalMs + 1.0f)
        << "startMs (" << frame[0].startMs << ") must be frame-relative, "
           "not an absolute wall-clock value";
    EXPECT_GE(frame[0].startMs, 0.0f);
}

TEST(CpuProfilerTest, PopScopeOnEmptyStackDoesNotCrash)
{
    CpuProfiler profiler;
    profiler.beginFrame();

    // Pop without any push — should be a no-op, not a crash
    EXPECT_NO_THROW(profiler.popScope());

    profiler.endFrame();
    EXPECT_TRUE(profiler.getLastFrame().empty());
}

TEST(CpuProfilerTest, DeeplyNestedScopes)
{
    CpuProfiler profiler;
    profiler.beginFrame();

    constexpr int DEPTH = 5;
    for (int i = 0; i < DEPTH; i++)
    {
        profiler.pushScope("Level");
    }
    for (int i = 0; i < DEPTH; i++)
    {
        profiler.popScope();
    }

    profiler.endFrame();

    const auto& frame = profiler.getLastFrame();
    ASSERT_EQ(frame.size(), static_cast<size_t>(DEPTH));

    for (int i = 0; i < DEPTH; i++)
    {
        EXPECT_EQ(frame[static_cast<size_t>(i)].depth, i);

        if (i == 0)
        {
            EXPECT_EQ(frame[static_cast<size_t>(i)].parentIndex, -1);
        }
        else
        {
            EXPECT_EQ(frame[static_cast<size_t>(i)].parentIndex, i - 1);
        }
    }
}

// 3D_E-0789: the work time stops at markWorkEnd, so a wait after it (vsync or
// the frame cap) does not count toward CPU-bound.
TEST(CpuProfilerTest, WorkTimeExcludesTheWaitAfterMarkWorkEnd)
{
    CpuProfiler profiler(&testNow);
    profiler.beginFrame();
    passMs(5);
    profiler.markWorkEnd();
    passMs(40);
    profiler.endFrame();

    EXPECT_FLOAT_EQ(profiler.getTotalCpuTimeMs(), 45.0f);
    EXPECT_FLOAT_EQ(profiler.getWorkTimeMs(), 5.0f);
}

TEST(CpuProfilerTest, WorkTimeEqualsTotalWithoutMarkWorkEnd)
{
    CpuProfiler profiler(&testNow);
    profiler.beginFrame();
    passMs(5);
    profiler.endFrame();
    EXPECT_FLOAT_EQ(profiler.getWorkTimeMs(), 5.0f);
}
