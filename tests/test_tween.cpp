// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_tween.cpp
/// @brief Unit tests for the tween system (property animation).
#include "animation/tween.h"
#include "scene/entity.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <limits>
#include <memory>
#include <string>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Float tween basics
// ---------------------------------------------------------------------------

TEST(TweenTest, FloatReachesTarget)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.update(1.0f);

    EXPECT_NEAR(value, 10.0f, 0.001f);
    EXPECT_TRUE(tween.isFinished());
}

TEST(TweenTest, FloatMidpoint)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.update(0.5f);

    EXPECT_NEAR(value, 5.0f, 0.001f);
    EXPECT_FALSE(tween.isFinished());
}

TEST(TweenTest, FloatWithEasing)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f, EaseType::EASE_IN_QUAD);
    tween.update(0.5f);

    // EaseInQuad(0.5) = 0.25 → value = 2.5
    EXPECT_NEAR(value, 2.5f, 0.01f);
}

// ---------------------------------------------------------------------------
// Vec3 tween
// ---------------------------------------------------------------------------

TEST(TweenTest, Vec3Interpolation)
{
    glm::vec3 value(0.0f);
    auto tween = Tween::vec3Tween(&value, glm::vec3(0.0f), glm::vec3(10.0f, 20.0f, 30.0f), 1.0f);
    tween.update(0.5f);

    EXPECT_NEAR(value.x, 5.0f, 0.01f);
    EXPECT_NEAR(value.y, 10.0f, 0.01f);
    EXPECT_NEAR(value.z, 15.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// Vec4 tween
// ---------------------------------------------------------------------------

TEST(TweenTest, Vec4Interpolation)
{
    glm::vec4 value(0.0f);
    auto tween = Tween::vec4Tween(&value, glm::vec4(0.0f), glm::vec4(1.0f, 2.0f, 3.0f, 4.0f), 1.0f);
    tween.update(1.0f);

    EXPECT_NEAR(value.x, 1.0f, 0.001f);
    EXPECT_NEAR(value.y, 2.0f, 0.001f);
    EXPECT_NEAR(value.z, 3.0f, 0.001f);
    EXPECT_NEAR(value.w, 4.0f, 0.001f);
}

// ---------------------------------------------------------------------------
// Quaternion tween (slerp)
// ---------------------------------------------------------------------------

TEST(TweenTest, QuatUsesSlerp)
{
    glm::quat value(1, 0, 0, 0); // identity
    glm::quat from(1, 0, 0, 0);
    glm::quat to = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));

    auto tween = Tween::quatTween(&value, from, to, 1.0f);
    // A quarter of the way: half way, a straight blend gives the same turn.
    tween.update(0.25f);

    // Around Y, a quarter of 90 degrees. A normalised straight blend gives 21.6.
    EXPECT_NEAR(glm::degrees(2.0f * std::atan2(value.y, value.w)), 22.5f, 0.01f);
    EXPECT_NEAR(glm::length(value), 1.0f, 1e-5f);
}

// ---------------------------------------------------------------------------
// Delay
// ---------------------------------------------------------------------------

TEST(TweenTest, DelayPostponesStart)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setDelay(0.5f);

    tween.update(0.3f);  // Still in delay
    EXPECT_NEAR(value, 0.0f, 0.001f);

    tween.update(0.7f);  // 0.3+0.7=1.0, active time = 0.5
    EXPECT_NEAR(value, 5.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// Pause / Resume
// ---------------------------------------------------------------------------

TEST(TweenTest, PauseResumePreservesProgress)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);

    tween.update(0.3f);
    EXPECT_NEAR(value, 3.0f, 0.01f);

    tween.pause();
    tween.update(0.5f);  // Should not advance
    EXPECT_NEAR(value, 3.0f, 0.01f);
    EXPECT_TRUE(tween.isPaused());

    tween.resume();
    tween.update(0.2f);
    EXPECT_NEAR(value, 5.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// Playback modes
// ---------------------------------------------------------------------------

TEST(TweenTest, OnceModeFinishes)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::ONCE);

    tween.update(1.5f);  // Overshoots duration
    EXPECT_NEAR(value, 10.0f, 0.001f);
    EXPECT_TRUE(tween.isFinished());
}

TEST(TweenTest, LoopWrapsAround)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::LOOP);

    // At 1.5s, should be 50% into second cycle → value = 5
    tween.update(1.5f);
    EXPECT_NEAR(value, 5.0f, 0.5f);
    EXPECT_FALSE(tween.isFinished());
}

TEST(TweenTest, PingPongReverses)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::PING_PONG);

    // At exactly 1.0s, should be at the end (10.0)
    tween.update(1.0f);
    EXPECT_NEAR(value, 10.0f, 0.5f);

    // At 1.5s, should be 50% back → value = 5
    tween.update(0.5f);
    EXPECT_NEAR(value, 5.0f, 0.5f);
    EXPECT_FALSE(tween.isFinished());
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

TEST(TweenTest, EventFiresAtCorrectTime)
{
    float value = 0.0f;
    bool eventFired = false;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.addEvent(0.5f, [&eventFired]() { eventFired = true; });

    tween.update(0.3f);
    EXPECT_FALSE(eventFired);

    tween.update(0.3f);  // Progress crosses 0.5
    EXPECT_TRUE(eventFired);
}

TEST(TweenTest, EventFiresOnFrameSkip)
{
    float value = 0.0f;
    bool eventFired = false;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.addEvent(0.5f, [&eventFired]() { eventFired = true; });

    // Jump from 0 to 1.0 in one frame — should still fire the 0.5 event
    tween.update(1.0f);
    EXPECT_TRUE(eventFired);
}

TEST(TweenTest, MultipleEventsFireInOrder)
{
    float value = 0.0f;
    int order = 0;
    int firstOrder = -1, secondOrder = -1;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.addEvent(0.3f, [&]() { firstOrder = order++; });
    tween.addEvent(0.7f, [&]() { secondOrder = order++; });

    tween.update(1.0f);
    EXPECT_EQ(firstOrder, 0);
    EXPECT_EQ(secondOrder, 1);
}

// ---------------------------------------------------------------------------
// onComplete / onLoop callbacks
// ---------------------------------------------------------------------------

TEST(TweenTest, OnCompleteFiresOnce)
{
    float value = 0.0f;
    int completions = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.onComplete([&completions]() { completions++; });

    tween.update(1.0f);
    EXPECT_EQ(completions, 1);

    // Already finished, update should not fire again
    tween.update(0.1f);
    EXPECT_EQ(completions, 1);
}

TEST(TweenTest, OnLoopFiresOnWrap)
{
    float value = 0.0f;
    int loops = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::LOOP);
    tween.onLoop([&loops]() { loops++; });

    tween.update(0.5f);  // No wrap yet
    EXPECT_EQ(loops, 0);

    tween.update(0.6f);  // Wraps at 1.0s
    EXPECT_EQ(loops, 1);

    tween.update(0.1f);  // Still in the second cycle — no new wrap
    tween.update(0.1f);
    EXPECT_EQ(loops, 1);

    tween.update(0.8f);  // Wraps at 2.0s
    EXPECT_EQ(loops, 2);
}

TEST(TweenTest, LoopWrapFiresOnlyCrossedEvents)
{
    float value = 0.0f;
    int midFired = 0;
    int endFired = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::LOOP);
    tween.addEvent(0.5f, [&midFired]() { midFired++; });
    tween.addEvent(0.98f, [&endFired]() { endFired++; });

    tween.update(0.6f);   // 0.0 -> 0.6: crosses 0.5
    EXPECT_EQ(midFired, 1);
    EXPECT_EQ(endFired, 0);

    tween.update(0.5f);   // 0.6 -> wrap -> 0.1: crosses 0.98, not 0.5
    EXPECT_EQ(midFired, 1);
    EXPECT_EQ(endFired, 1);
}

// GitHub issue #29: a long frame can span several cycles. The callbacks must
// not depend on how the same time is split into updates.
TEST(TweenTest, LoopCallbacksDoNotDependOnTheFrameLength)
{
    for (const bool split : {true, false})
    {
        SCOPED_TRACE(split ? "short frames" : "one long frame");
        float value = 0.0f;
        std::string calls;
        auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 0.125f);
        tween.setPlayback(TweenPlayback::LOOP);
        tween.onLoop([&calls]() { calls += 'L'; });
        tween.addEvent(0.0f, [&calls]() { calls += '0'; });
        tween.addEvent(0.75f, [&calls]() { calls += '7'; });

        tween.update(0.0625f);
        for (int i = 0; i < (split ? 5 : 1); ++i)
        {
            tween.update(split ? 0.0625f : 0.3125f);
        }
        EXPECT_EQ(calls, "07L07L07L0");
        EXPECT_FLOAT_EQ(value, 0.0f);
    }
}

TEST(TweenTest, StoppingInOnLoopEndsALongFrame)
{
    float value = 0.0f;
    int loops = 0;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 0.125f);
    tween.setPlayback(TweenPlayback::LOOP);
    tween.onLoop([&]() { ++loops; tween.stop(); });
    tween.update(1.0f);
    EXPECT_EQ(loops, 1);
}

// 3D_E-0860: an update that turns a ping-pong tween round must fire the
// events on the leg to the end as well as on the leg back.
TEST(TweenTest, PingPongTurnaroundFiresBothLegs)
{
    float value = 0.0f;
    int lowFired = 0;
    int midFired = 0;
    int highFired = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::PING_PONG);
    tween.addEvent(0.05f, [&lowFired]() { lowFired++; });
    tween.addEvent(0.85f, [&midFired]() { midFired++; });
    tween.addEvent(0.95f, [&highFired]() { highFired++; });

    tween.update(0.9f);   // 0.0 -> 0.9 forward
    EXPECT_EQ(lowFired, 1);
    EXPECT_EQ(midFired, 1);
    EXPECT_EQ(highFired, 0);

    tween.update(0.2f);   // 0.9 -> 1.0 -> 0.9: 0.95 crossed up and back
    EXPECT_EQ(highFired, 2);
    EXPECT_EQ(midFired, 1);

    tween.update(0.85f);  // 0.9 -> 0.05 backward
    EXPECT_EQ(midFired, 2);
    EXPECT_EQ(lowFired, 2);

    tween.update(0.2f);   // 0.05 -> 0.0 -> 0.15: 0.05 crossed down and up
    EXPECT_EQ(lowFired, 3);
    EXPECT_EQ(midFired, 2);
    EXPECT_EQ(highFired, 2);
}

// 3D_E-0860: one update spanning several legs fires each event once per
// leg and onLoop once per turnaround.
TEST(TweenTest, PingPongMultiLegUpdateFiresEveryLeg)
{
    float value = 0.0f;
    int midFired = 0;
    int loops = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::PING_PONG);
    tween.addEvent(0.5f, [&midFired]() { midFired++; });
    tween.onLoop([&loops]() { loops++; });

    tween.update(0.1f);   // start playback
    tween.update(2.4f);   // 0.1 -> 1 -> 0 -> 0.5: three legs, two turnarounds
    EXPECT_EQ(midFired, 3);
    EXPECT_EQ(loops, 2);
    EXPECT_NEAR(value, 5.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// Custom cubic bezier easing
// ---------------------------------------------------------------------------

TEST(TweenTest, CustomBezierEasing)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setCustomEase(0.42f, 0.0f, 1.0f, 1.0f);  // ease-in

    tween.update(0.5f);
    // Ease-in at 50% should produce less than 5.0
    EXPECT_LT(value, 5.0f);
}

// ---------------------------------------------------------------------------
// Restart
// ---------------------------------------------------------------------------

TEST(TweenTest, RestartResetsToBeginning)
{
    float value = 0.0f;
    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);

    tween.update(1.0f);
    EXPECT_TRUE(tween.isFinished());

    tween.restart();
    EXPECT_FALSE(tween.isFinished());
    EXPECT_NEAR(tween.getProgress(), 0.0f, 0.001f);

    tween.update(0.5f);
    EXPECT_NEAR(value, 5.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// TweenManager
// ---------------------------------------------------------------------------

TEST(TweenManagerTest, TicksAllTweens)
{
    TweenManager mgr;
    float a = 0.0f, b = 0.0f;

    mgr.add(Tween::floatTween(&a, 0.0f, 10.0f, 1.0f));
    mgr.add(Tween::floatTween(&b, 0.0f, 20.0f, 1.0f));
    EXPECT_EQ(mgr.activeTweenCount(), 2u);

    mgr.update(0.5f);
    EXPECT_NEAR(a, 5.0f, 0.01f);
    EXPECT_NEAR(b, 10.0f, 0.01f);
}

TEST(TweenManagerTest, RemovesFinishedTweens)
{
    TweenManager mgr;
    float value = 0.0f;

    mgr.add(Tween::floatTween(&value, 0.0f, 10.0f, 1.0f));
    EXPECT_EQ(mgr.activeTweenCount(), 1u);

    EXPECT_EQ(mgr.storedTweenCount(), 1u);

    mgr.update(1.1f);
    EXPECT_EQ(mgr.activeTweenCount(), 0u);
    EXPECT_EQ(mgr.storedTweenCount(), 0u) << "the finished tween is still kept";
}

TEST(TweenManagerTest, CancelTargetRemovesSpecificTweens)
{
    TweenManager mgr;
    float a = 0.0f, b = 0.0f;

    mgr.add(Tween::floatTween(&a, 0.0f, 10.0f, 1.0f));
    mgr.add(Tween::floatTween(&b, 0.0f, 20.0f, 1.0f));

    mgr.cancelTarget(&a);
    EXPECT_EQ(mgr.activeTweenCount(), 1u);

    mgr.update(0.5f);
    EXPECT_NEAR(a, 0.0f, 0.001f);  // Cancelled, not updated
    EXPECT_NEAR(b, 10.0f, 0.01f);  // Still active
}

TEST(TweenManagerTest, CancelAllClearsEverything)
{
    TweenManager mgr;
    float a = 0.0f, b = 0.0f;

    mgr.add(Tween::floatTween(&a, 0.0f, 10.0f, 1.0f));
    mgr.add(Tween::floatTween(&b, 0.0f, 20.0f, 1.0f));

    mgr.cancelAll();
    EXPECT_EQ(mgr.activeTweenCount(), 0u);
}

TEST(TweenManagerTest, LoopingTweensNotRemoved)
{
    TweenManager mgr;
    float value = 0.0f;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::LOOP);
    mgr.add(std::move(tween));

    mgr.update(2.5f);  // Past multiple cycles
    EXPECT_EQ(mgr.activeTweenCount(), 1u);  // Still alive
}

// A completion callback may start more tweens on the same manager. Those must
// not move the tweens the manager is in the middle of ticking.
TEST(TweenManagerTest, OnCompleteMayAddTweens)
{
    TweenManager mgr;
    float first = 0.0f;
    float second = 0.0f;
    float extras[64] = {};

    mgr.add(Tween::floatTween(&first, 0.0f, 1.0f, 0.1f))
        .onComplete([&]()
        {
            for (float& extra : extras)
            {
                mgr.add(Tween::floatTween(&extra, 0.0f, 10.0f, 1.0f));
            }
        });
    mgr.add(Tween::floatTween(&second, 0.0f, 10.0f, 1.0f));

    mgr.update(0.2f);

    EXPECT_NEAR(second, 2.0f, 0.01f);
    EXPECT_EQ(mgr.activeTweenCount(), 65u);

    // Tweens added during an update start ticking on the next one.
    mgr.update(0.5f);
    EXPECT_NEAR(extras[0], 5.0f, 0.01f);
    EXPECT_NEAR(extras[63], 5.0f, 0.01f);
}

// 3D_E-0874: an event placed at the very start was skipped on the first pass,
// because the crossed span excluded the progress the tween started from.
TEST(TweenTest, EventAtZeroFiresOnceOnTheFirstUpdate)
{
    float value = 0.0f;
    int fired = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.addEvent(0.0f, [&fired]() { ++fired; });

    tween.update(0.1f);
    EXPECT_EQ(fired, 1);

    tween.update(0.1f);
    EXPECT_EQ(fired, 1);
}

TEST(TweenTest, EventAtZeroFiresOncePerLoopCycle)
{
    float value = 0.0f;
    int fired = 0;

    auto tween = Tween::floatTween(&value, 0.0f, 10.0f, 1.0f);
    tween.setPlayback(TweenPlayback::LOOP);
    tween.addEvent(0.0f, [&fired]() { ++fired; });

    tween.update(0.4f);
    EXPECT_EQ(fired, 1);
    tween.update(0.4f);
    EXPECT_EQ(fired, 1);
    tween.update(0.4f);  // wraps into the second cycle
    EXPECT_EQ(fired, 2);
}

// 3D_E-0874: cancelling from a tween's callback erased tweens from the list
// update() was walking. Cancelled tweens must not tick again, and the tweens
// that were not cancelled must tick exactly once.
TEST(TweenManagerTest, CallbackMayCancelAnotherTarget)
{
    TweenManager mgr;
    float first = 0.0f;
    float cancelled = 0.0f;
    float kept = 0.0f;
    bool cancelledCompleted = false;

    mgr.add(Tween::floatTween(&first, 0.0f, 1.0f, 0.1f))
        .onComplete([&]() { mgr.cancelTarget(&cancelled); });
    mgr.add(Tween::floatTween(&kept, 0.0f, 10.0f, 1.0f));
    mgr.add(Tween::floatTween(&cancelled, 0.0f, 10.0f, 1.0f))
        .onComplete([&]() { cancelledCompleted = true; });

    mgr.update(0.2f);

    EXPECT_FLOAT_EQ(cancelled, 0.0f);
    EXPECT_NEAR(kept, 2.0f, 0.01f);
    EXPECT_EQ(mgr.activeTweenCount(), 1u);

    mgr.update(0.2f);
    EXPECT_FLOAT_EQ(cancelled, 0.0f);
    EXPECT_NEAR(kept, 4.0f, 0.01f);
    EXPECT_FALSE(cancelledCompleted);
}

TEST(TweenManagerTest, CallbackMayCancelAll)
{
    TweenManager mgr;
    float first = 0.0f;
    float other = 0.0f;
    float added = 0.0f;

    mgr.add(Tween::floatTween(&first, 0.0f, 1.0f, 0.1f))
        .onComplete([&]()
        {
            mgr.add(Tween::floatTween(&added, 0.0f, 10.0f, 1.0f));
            mgr.cancelAll();
        });
    mgr.add(Tween::floatTween(&other, 0.0f, 10.0f, 1.0f));

    mgr.update(0.2f);
    EXPECT_FLOAT_EQ(other, 0.0f);
    EXPECT_EQ(mgr.activeTweenCount(), 0u);

    mgr.update(0.2f);
    EXPECT_FLOAT_EQ(other, 0.0f);
    EXPECT_FLOAT_EQ(added, 0.0f);
}

// An event callback that cancels its own tween must not then be told the
// tween completed.
TEST(TweenManagerTest, TweenCancelledFromItsOwnEventDoesNotComplete)
{
    TweenManager mgr;
    float value = 0.0f;
    bool completed = false;

    auto& tween = mgr.add(Tween::floatTween(&value, 0.0f, 10.0f, 1.0f));
    tween.addEvent(0.5f, [&]() { mgr.cancelTarget(&value); });
    tween.onComplete([&]() { completed = true; });

    mgr.update(0.6f);
    EXPECT_FALSE(completed);
    EXPECT_EQ(mgr.activeTweenCount(), 0u);

    mgr.update(1.0f);
    EXPECT_FALSE(completed);
}

// The same on the update that reaches the end, where the tween has run its
// course before the event is told (C-394).
TEST(TweenManagerTest, TweenCancelledOnItsLastUpdateDoesNotComplete)
{
    TweenManager mgr;
    float value = 0.0f;
    bool completed = false;

    auto& tween = mgr.add(Tween::floatTween(&value, 0.0f, 10.0f, 1.0f));
    tween.addEvent(0.5f, [&]() { mgr.cancelTarget(&value); });
    tween.onComplete([&]() { completed = true; });

    mgr.update(1.5f);
    EXPECT_FALSE(completed);
    EXPECT_EQ(mgr.activeTweenCount(), 0u);
}

// ---------------------------------------------------------------------------
// Tweens of the owner's transform (C-171)
// ---------------------------------------------------------------------------

TEST(TransformTweenTest, StartTweenRunsInPlayOnly)
{
    Entity door("Door");
    door.transform.position = glm::vec3(1.0f, 0.0f, 0.0f);
    auto* tweens = door.addComponent<TweenManager>();
    tweens->startTween.change = glm::vec3(0.0f, 4.0f, 0.0f);
    tweens->startTween.duration = 2.0f;

    door.update(1.0f, glm::mat4(1.0f), true);
    EXPECT_EQ(door.transform.position, glm::vec3(1.0f, 0.0f, 0.0f)) << "Edit mode";

    door.update(1.0f);
    EXPECT_NEAR(door.transform.position.y, 2.0f, 1e-5f);
    EXPECT_FLOAT_EQ(door.transform.position.x, 1.0f);
    door.update(1.0f);
    door.update(1.0f);
    EXPECT_NEAR(door.transform.position.y, 4.0f, 1e-5f) << "it plays once";
    EXPECT_EQ(tweens->activeTweenCount(), 0u);
}

TEST(TransformTweenTest, EachPropertyEaseAndLoop)
{
    Entity e("Lamp");
    auto* tweens = e.addComponent<TweenManager>();
    tweens->tweenTransform(TransformProperty::ROTATION, glm::vec3(0.0f, 90.0f, 0.0f), 1.0f,
                           EaseType::EASE_IN_QUAD);
    tweens->tweenTransform(TransformProperty::SCALE, glm::vec3(3.0f), 1.0f, EaseType::LINEAR,
                           TweenPlayback::PING_PONG);
    e.update(0.5f);
    EXPECT_NEAR(e.transform.rotation.y, 22.5f, 1e-3f);
    EXPECT_NEAR(e.transform.scale.x, 2.0f, 1e-5f);
    e.update(1.0f);
    EXPECT_NEAR(e.transform.rotation.y, 90.0f, 1e-3f);
    EXPECT_NEAR(e.transform.scale.x, 2.0f, 1e-5f) << "on its way back";
    EXPECT_EQ(tweens->activeTweenCount(), 1u);
}

TEST(TransformTweenTest, ANewTweenReplacesTheOneOfTheSameProperty)
{
    Entity e("Lift");
    auto* tweens = e.addComponent<TweenManager>();
    tweens->tweenTransform(TransformProperty::POSITION, glm::vec3(10.0f, 0.0f, 0.0f), 1.0f);
    e.update(0.5f);
    tweens->tweenTransform(TransformProperty::POSITION, glm::vec3(0.0f), 1.0f);
    EXPECT_EQ(tweens->activeTweenCount(), 1u);
    e.update(0.5f);
    EXPECT_NEAR(e.transform.position.x, 2.5f, 1e-5f) << "it starts from where the entity is";
}

TEST(TransformTweenTest, NoDurationSetsItAtOnceAndBadValuesDoNothing)
{
    Entity e("Rock");
    auto* tweens = e.addComponent<TweenManager>();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    tweens->tweenTransform(TransformProperty::POSITION, glm::vec3(nan, 0.0f, 0.0f), 1.0f);
    EXPECT_EQ(tweens->activeTweenCount(), 0u);
    tweens->tweenTransform(TransformProperty::POSITION, glm::vec3(5.0f), nan);
    EXPECT_EQ(e.transform.position, glm::vec3(5.0f));
    EXPECT_EQ(tweens->activeTweenCount(), 0u);

    e.transform.setLocalMatrix(glm::mat4(1.0f));
    tweens->tweenTransform(TransformProperty::POSITION, glm::vec3(9.0f), 1.0f);
    EXPECT_EQ(tweens->activeTweenCount(), 0u) << "a matrix holds it in place";

    TweenManager unowned;
    unowned.startTween.change = glm::vec3(1.0f);
    unowned.update(0.1f);
    unowned.cancelTransformTweens();
    EXPECT_EQ(unowned.activeTweenCount(), 0u);
}

TEST(TransformTweenTest, RemovingTheComponentStopsTheEntityWhereItIs)
{
    Entity e("Door");
    e.addComponent<TweenManager>()->tweenTransform(TransformProperty::POSITION,
                                                   glm::vec3(4.0f, 0.0f, 0.0f), 1.0f);
    e.update(0.5f);
    e.removeComponent<TweenManager>();
    e.update(0.5f);
    EXPECT_NEAR(e.transform.position.x, 2.0f, 1e-5f);
}

TEST(TransformTweenTest, ACopyRunsItsOwnStartTween)
{
    Entity e("Fan");
    auto* tweens = e.addComponent<TweenManager>();
    tweens->startTween.property = TransformProperty::ROTATION;
    tweens->startTween.change = glm::vec3(0.0f, 0.0f, 90.0f);
    tweens->startTween.playback = TweenPlayback::LOOP;
    const std::unique_ptr<Entity> copy = e.clone();
    copy->update(0.5f);
    EXPECT_NEAR(copy->transform.rotation.z, 45.0f, 1e-3f);
    EXPECT_FLOAT_EQ(e.transform.rotation.z, 0.0f);

    tweens->setEnabled(false);
    EXPECT_FALSE(e.clone()->getComponent<TweenManager>()->isEnabled());
}

// 3D_E-1484: at 0.7 s of a 0.1 s loop the cycle count and the progress were
// rounded to different sides of the loop point.
TEST(TweenTest, ALoopPointFiresEachEventOnce_1484)
{
    float value = 0.0f;
    int early = 0;
    int late = 0;
    int loops = 0;
    auto tween = Tween::floatTween(&value, 0.0f, 1.0f, 0.1f);
    tween.setPlayback(TweenPlayback::LOOP);
    tween.addEvent(0.25f, [&early]() { ++early; });
    tween.addEvent(0.75f, [&late]() { ++late; });
    tween.onLoop([&loops]() { ++loops; });

    tween.update(0.65f);
    EXPECT_EQ(early, 7);
    EXPECT_EQ(late, 6);
    tween.update(0.05f);
    tween.update(0.05f);
    EXPECT_EQ(early, 8);
    EXPECT_EQ(late, 7);
    EXPECT_EQ(loops, 7);
}

// 3D_E-1484: once a callback has stopped the tween, nothing more happens.
TEST(TweenTest, StoppingInACallbackFiresNothingMore_1484)
{
    for (const TweenPlayback playback : {TweenPlayback::LOOP, TweenPlayback::PING_PONG})
    {
        for (const bool stopInOnLoop : {true, false})
        {
            SCOPED_TRACE(stopInOnLoop ? "stopped in onLoop" : "stopped in an event");
            float value = 0.0f;
            std::string calls;
            auto tween = Tween::floatTween(&value, 0.0f, 1.0f, 1.0f);
            const auto stop = [&]()
            {
                tween.stop();
                value = 42.0f;
            };
            tween.setPlayback(playback);
            tween.addEvent(0.5f, [&calls]() { calls += '5'; });
            tween.addEvent(0.9f, [&, stopInOnLoop]()
            {
                calls += '9';
                if (!stopInOnLoop)
                {
                    stop();
                }
            });
            tween.addEvent(0.95f, [&calls]() { calls += 'x'; });
            tween.onLoop([&]()
            {
                calls += 'L';
                stop();
            });
            tween.update(3.7f);
            EXPECT_EQ(calls, stopInOnLoop ? "59xL" : "59");
            EXPECT_EQ(value, 42.0f) << "it wrote over the value set by the callback";
        }
    }
}
