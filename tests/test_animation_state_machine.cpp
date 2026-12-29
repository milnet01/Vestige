// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_animation_state_machine.cpp
/// @brief Unit tests for the animation state machine.
#include "animation/animation_state_machine.h"
#include "animation/skeleton_animator.h"
#include "animation/skeleton.h"
#include "animation/animation_clip.h"
#include "skeleton_test_helpers.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>

#include <string>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// /test-audit 2026-05-17 Ts19-D2: chain-skeleton builder shared with
// test_root_motion.cpp + test_crossfade.cpp via skeleton_test_helpers.h.
static std::shared_ptr<Skeleton> makeTestSkeleton()
{
    return ::Vestige::Testing::makeJointChainSkeleton(1);
}

static std::shared_ptr<AnimationClip> makeClip(const std::string& name, float duration)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = name;

    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::TRANSLATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, duration};
    ch.values = {0, 0, 0, 1, 0, 0};  // move along X
    clip->m_channels.push_back(ch);
    clip->computeDuration();
    return clip;
}

class StateMachineTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_skel = makeTestSkeleton();
        m_idle = makeClip("idle", 2.0f);
        m_walk = makeClip("walk", 1.0f);
        m_run  = makeClip("run",  0.8f);

        m_animator.setSkeleton(m_skel);
        m_animator.addClip(m_idle);  // index 0
        m_animator.addClip(m_walk);  // index 1
        m_animator.addClip(m_run);   // index 2
    }

    std::shared_ptr<Skeleton> m_skel;
    std::shared_ptr<AnimationClip> m_idle, m_walk, m_run;
    SkeletonAnimator m_animator;
};

TEST_F(StateMachineTest, InitialStateIsNotRunning)
{
    AnimationStateMachine sm;
    EXPECT_FALSE(sm.isRunning());
    EXPECT_EQ(sm.getCurrentStateIndex(), -1);
}

TEST_F(StateMachineTest, StartEntersFirstState)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.start(m_animator);

    EXPECT_TRUE(sm.isRunning());
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);
    EXPECT_EQ(sm.getCurrentStateName(), "idle");
    EXPECT_TRUE(m_animator.isPlaying());
}

TEST_F(StateMachineTest, TransitionFiresWhenConditionMet)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"walk", 1, 1.0f, true});

    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.2f;
    trans.conditions.push_back({"speed", AnimCompareOp::GREATER, 0.1f});
    sm.addTransition(trans);

    sm.start(m_animator);
    m_animator.update(0.01f);

    // Speed is 0 — transition should NOT fire
    sm.setFloat("speed", 0.0f);
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);

    // Speed > 0.1 — transition should fire
    sm.setFloat("speed", 1.5f);
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);
    EXPECT_EQ(sm.getCurrentStateName(), "walk");
}

TEST_F(StateMachineTest, TransitionBlockedWhenConditionNotMet)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"walk", 1, 1.0f, true});

    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.2f;
    trans.conditions.push_back({"speed", AnimCompareOp::GREATER, 5.0f});
    sm.addTransition(trans);

    sm.start(m_animator);
    m_animator.update(0.01f);

    sm.setFloat("speed", 3.0f);  // Not > 5.0
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);  // Still idle
}

TEST_F(StateMachineTest, MultipleConditionsRequireAll)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"run", 2, 1.0f, true});

    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.2f;
    trans.conditions.push_back({"speed", AnimCompareOp::GREATER, 3.0f});
    trans.conditions.push_back({"isGrounded", AnimCompareOp::EQUAL, 1.0f});
    sm.addTransition(trans);

    sm.start(m_animator);
    m_animator.update(0.01f);

    // Only speed met, not grounded
    sm.setFloat("speed", 5.0f);
    sm.setBool("isGrounded", false);
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);  // Still idle

    // Both met
    sm.setBool("isGrounded", true);
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);  // Transitioned
}

TEST_F(StateMachineTest, AnyStateTransition)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"walk", 1, 1.0f, true});
    sm.addState({"run", 2, 1.0f, true});

    // Any state → run when speed > 5
    AnimTransition anyToRun;
    anyToRun.fromState = -1;  // any state
    anyToRun.toState = 2;
    anyToRun.crossfadeDuration = 0.1f;
    anyToRun.conditions.push_back({"speed", AnimCompareOp::GREATER, 5.0f});
    sm.addTransition(anyToRun);

    sm.start(m_animator);
    m_animator.update(0.01f);

    sm.setFloat("speed", 6.0f);
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 2);
    EXPECT_EQ(sm.getCurrentStateName(), "run");
}

TEST_F(StateMachineTest, TriggerConsumedAfterTransition)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"attack", 1, 1.0f, false});

    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.1f;
    trans.conditions.push_back({"doAttack", AnimCompareOp::GREATER, 0.5f});
    sm.addTransition(trans);

    // Also add return transition
    AnimTransition returnTrans;
    returnTrans.fromState = 1;
    returnTrans.toState = 0;
    returnTrans.crossfadeDuration = 0.1f;
    returnTrans.conditions.push_back({"doAttack", AnimCompareOp::GREATER, 0.5f});
    sm.addTransition(returnTrans);

    sm.start(m_animator);
    m_animator.update(0.01f);

    sm.setTrigger("doAttack");
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);  // Transitioned to attack

    // Trigger should be consumed — next update should NOT transition back
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);  // Still in attack
}

TEST_F(StateMachineTest, ExitTimePreventsEarlyTransition)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});   // clip duration 2.0s
    sm.addState({"walk", 1, 1.0f, true});

    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.2f;
    trans.exitTime = 0.5f;  // Must be 50% through idle before transition
    trans.conditions.push_back({"speed", AnimCompareOp::GREATER, 0.1f});
    sm.addTransition(trans);

    sm.start(m_animator);
    sm.setFloat("speed", 1.0f);

    // At 0.1s into a 2.0s clip, normalized time = 0.05 < 0.5
    m_animator.update(0.1f);
    sm.update(m_animator, 0.1f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);  // Too early

    // Advance to ~1.1s into a 2.0s clip, normalized time = 0.55 >= 0.5
    m_animator.update(1.0f);
    sm.update(m_animator, 1.0f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);  // Now transitions
}

TEST_F(StateMachineTest, SelfTransitionBlocked)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});

    // Transition from idle to idle
    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 0;
    trans.crossfadeDuration = 0.2f;
    sm.addTransition(trans);

    sm.start(m_animator);
    m_animator.update(0.01f);
    sm.update(m_animator, 0.016f);

    // A 0→0 transition is dropped by the `toState == m_currentState` guard
    // (animation_state_machine.cpp:110) before crossfadeToIndex is reached.
    // Only 0.016 s has elapsed against a 0.2 s crossfade, so had the
    // self-transition fired it would still register as crossfading — its
    // absence confirms the guard rather than a crossfade that already
    // completed. The state index staying 0 confirms no other transition fired.
    EXPECT_FALSE(m_animator.isCrossfading());
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);
}

TEST_F(StateMachineTest, ParameterDefaults)
{
    AnimationStateMachine sm;
    EXPECT_NEAR(sm.getFloat("nonexistent"), 0.0f, 0.001f);
    EXPECT_FALSE(sm.getBool("nonexistent"));
}

TEST_F(StateMachineTest, CompareOpsWork)
{
    AnimationStateMachine sm;
    sm.addState({"s0", 0, 1.0f, true});
    sm.addState({"s1", 1, 1.0f, true});

    // Test LESS
    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.0f;
    trans.conditions.push_back({"val", AnimCompareOp::LESS, 5.0f});
    sm.addTransition(trans);

    sm.start(m_animator);
    m_animator.update(0.01f);

    sm.setFloat("val", 10.0f);  // 10 < 5 = false
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 0);

    sm.setFloat("val", 3.0f);  // 3 < 5 = true
    sm.update(m_animator, 0.016f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);
}

TEST_F(StateMachineTest, GetStateCount)
{
    AnimationStateMachine sm;
    EXPECT_EQ(sm.getStateCount(), 0);
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"walk", 1, 1.0f, true});
    EXPECT_EQ(sm.getStateCount(), 2);
}

TEST_F(StateMachineTest, EmptyStateMachineStartDoesNothing)
{
    AnimationStateMachine sm;
    sm.start(m_animator);
    EXPECT_FALSE(sm.isRunning());
}

// 3D_E-0874: a state whose clipIndex names no clip used to be entered
// anyway. The animator ignored the bad index and kept the old clip, but had
// already taken the new state's speed and loop flag.
TEST_F(StateMachineTest, TransitionToStateWithMissingClipDoesNotFire)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"broken", 99, 3.0f, false});

    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 0.2f;
    trans.conditions.push_back({"speed", AnimCompareOp::GREATER, 0.1f});
    sm.addTransition(trans);

    sm.start(m_animator);
    m_animator.update(0.01f);

    sm.setFloat("speed", 1.5f);
    sm.update(m_animator, 0.016f);

    EXPECT_EQ(sm.getCurrentStateIndex(), 0);
    EXPECT_EQ(m_animator.getActiveClipIndex(), 0);
    EXPECT_FLOAT_EQ(m_animator.getSpeed(), 1.0f);
    EXPECT_TRUE(m_animator.isLooping());
}

// 3D_E-0874 lane 9 — a transition's speed and loop apply to the incoming
// clip only. The state machine set them before starting the crossfade, and
// the animator sampled both clips with the one speed and loop flag, so the
// outgoing clip sped up, slowed down or stopped looping mid-fade.
namespace
{
float jointX(const SkeletonAnimator& animator)
{
    return animator.getBoneMatrices()[0][3].x;
}

AnimTransition fadeIdleToWalk()
{
    AnimTransition trans;
    trans.fromState = 0;
    trans.toState = 1;
    trans.crossfadeDuration = 1.0f;
    trans.conditions.push_back({"go", AnimCompareOp::GREATER, 0.5f});
    return trans;
}
} // namespace

TEST_F(StateMachineTest, OutgoingClipKeepsItsSpeedDuringTheFade)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});    // 2 s, x 0 -> 1
    sm.addState({"walk", 1, 4.0f, false});   // 1 s, x 0 -> 1
    sm.addTransition(fadeIdleToWalk());
    sm.start(m_animator);
    m_animator.update(1.0f);                  // idle at 1.0 s: x = 0.5
    sm.setFloat("go", 1.0f);
    sm.update(m_animator, 0.0f);
    ASSERT_EQ(sm.getCurrentStateName(), "walk");

    m_animator.update(0.25f);
    // idle at 1.25 s (x 0.625), walk at 4 x 0.25 = 1.0 s (x 1.0), blend 0.25.
    EXPECT_NEAR(jointX(m_animator), 0.71875f, 1e-4f);
}

TEST_F(StateMachineTest, OutgoingClipKeepsLoopingDuringTheFade)
{
    AnimationStateMachine sm;
    sm.addState({"idle", 0, 1.0f, true});
    sm.addState({"walk", 1, 1.0f, false});
    sm.addTransition(fadeIdleToWalk());
    sm.start(m_animator);
    m_animator.update(1.9f);                  // idle at 1.9 s: x = 0.95
    sm.setFloat("go", 1.0f);
    sm.update(m_animator, 0.0f);
    ASSERT_EQ(sm.getCurrentStateName(), "walk");

    m_animator.update(0.2f);
    // idle wraps to 0.1 s (x 0.05), walk at 0.2 s (x 0.2), blend 0.2.
    EXPECT_NEAR(jointX(m_animator), 0.08f, 1e-4f);
}

// Starting in a state whose clip is missing would run the machine while the
// animator plays nothing (C-392).
TEST_F(StateMachineTest, StartWithAMissingClipDoesNotStart)
{
    AnimationStateMachine sm;
    AnimState lost;
    lost.name = "lost";
    lost.clipIndex = 7;
    lost.playbackSpeed = 3.0f;
    sm.addState(lost);

    sm.start(m_animator);

    EXPECT_FALSE(sm.isRunning());
    EXPECT_FALSE(m_animator.isPlaying());
    EXPECT_FLOAT_EQ(m_animator.getSpeed(), 1.0f);
}

// ---------------------------------------------------------------------------
// Exit time of a looping clip (3D_E-1448)
// ---------------------------------------------------------------------------

/// The chain the Inspector's "Add state" builds: each clip plays through, then
/// the next one starts.
static AnimationStateMachine makeLoopingChain(int stateCount)
{
    AnimationStateMachine sm;
    for (int i = 0; i < stateCount; ++i)
    {
        sm.addState({"state " + std::to_string(i), i, 1.0f, true});
        if (i > 0)
        {
            AnimTransition next;
            next.fromState = i - 1;
            next.toState = i;
            next.exitTime = 1.0f;
            sm.addTransition(next);
        }
    }
    return sm;
}

TEST_F(StateMachineTest, LoopingStatesMoveOnAfterOnePass_1448)
{
    AnimationStateMachine sm = makeLoopingChain(3);
    sm.start(m_animator);
    const auto step = [&](float dt)
    {
        m_animator.update(dt);
        sm.update(m_animator, dt);
        return sm.getCurrentStateIndex();
    };
    for (int i = 0; i < 6; ++i)
    {
        EXPECT_EQ(step(0.3f), 0) << "the clip lasts 2 s; step " << i;
    }
    EXPECT_EQ(step(0.3f), 1);
    // The next state counts from its own start.
    EXPECT_EQ(step(0.5f), 1);
    EXPECT_EQ(step(0.6f), 2);
}

TEST_F(StateMachineTest, AFrameLongerThanTheClipMovesOn_1448)
{
    AnimationStateMachine sm = makeLoopingChain(2);
    sm.start(m_animator);
    m_animator.update(5.0f);
    sm.update(m_animator, 5.0f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);
}

// An exit time is the share of the clip that has been played, whichever way.
TEST_F(StateMachineTest, ExitTimeOfABackwardClipIsTheShareItHasPlayed_1483)
{
    for (const bool looping : {false, true})
    {
        SCOPED_TRACE(looping ? "looping" : "once");
        AnimationStateMachine sm;
        AnimState back;
        back.name = "back";
        back.clipIndex = 0;  // it lasts 2 s
        back.playbackSpeed = -1.0f;
        back.loop = looping;
        sm.addState(back);
        AnimState walk;
        walk.name = "walk";
        walk.clipIndex = 1;
        sm.addState(walk);
        AnimTransition onward;
        onward.fromState = 0;
        onward.toState = 1;
        onward.exitTime = 0.9f;
        sm.addTransition(onward);
        sm.start(m_animator);
        sm.update(m_animator, 0.0f);
        ASSERT_EQ(sm.getCurrentStateIndex(), 0) << "it left before it began";
        for (int i = 1; i <= 7; ++i)
        {
            m_animator.update(0.25f);
            sm.update(m_animator, 0.25f);
            EXPECT_EQ(sm.getCurrentStateIndex(), 0) << "after " << i * 0.25f << " of 2 s";
        }
        // The last quarter ends exactly at the clip's start.
        m_animator.update(0.25f);
        sm.update(m_animator, 0.25f);
        EXPECT_EQ(sm.getCurrentStateIndex(), 1) << "it does not end";
    }
}

// A frame that takes a backward loop past its start passes every exit time, as
// one past the end does forward.
TEST_F(StateMachineTest, ABackwardLoopMovesOnAfterOneRound_1483)
{
    AnimationStateMachine sm = makeLoopingChain(2);
    sm.start(m_animator);
    m_animator.setSpeed(-1.0f);
    for (int i = 0; i < 6; ++i)
    {
        m_animator.update(0.3f);
        sm.update(m_animator, 0.3f);
        ASSERT_EQ(sm.getCurrentStateIndex(), 0) << "the clip lasts 2 s; step " << i;
    }
    m_animator.update(0.3f);
    sm.update(m_animator, 0.3f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);
}

TEST_F(StateMachineTest, AClipWithoutLengthMovesOn_1448)
{
    SkeletonAnimator animator;
    animator.setSkeleton(m_skel);
    animator.addClip(makeClip("pose", 0.0f));
    animator.addClip(m_walk);
    AnimationStateMachine sm = makeLoopingChain(2);
    sm.start(animator);
    animator.update(0.1f);
    sm.update(animator, 0.1f);
    EXPECT_EQ(sm.getCurrentStateIndex(), 1);
}
