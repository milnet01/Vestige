// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_character_controller_2d.cpp
/// @brief Unit tests for CharacterController2DComponent +
/// stepCharacterController2D (Phase 9F-4).
#include "physics/physics_world.h"
#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "systems/physics2d_system.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace Vestige;

// /test-audit 2026-05-17 Ts19-F3: was a plain `struct ControllerFixture`
// constructed inline in every test. Promoted to a proper
// `::testing::Test` fixture so any failure in the construction path
// (PhysicsWorld init, component wiring, ensureBody) is reported with the
// fixture name attached, and GoogleTest's TestInfo records SetUp time
// separately from the test body.
class CharacterController2DTest : public ::testing::Test
{
protected:
    PhysicsWorld world;
    Physics2DSystem system;
    std::unique_ptr<Entity> character;

    void SetUp() override
    {
        ASSERT_TRUE(world.initialize());
        system.setPhysicsWorldForTesting(&world);

        character = std::make_unique<Entity>("Hero");
        auto* rb = character->addComponent<RigidBody2DComponent>();
        rb->type = BodyType2D::Dynamic;
        rb->mass = 1.0f;
        rb->fixedRotation = true;
        auto* cc = character->addComponent<Collider2DComponent>();
        cc->shape = ColliderShape2D::Capsule;
        cc->radius = 0.4f;
        cc->height = 1.8f;
        character->addComponent<CharacterController2DComponent>();
        system.ensureBody(*character);
    }

    void TearDown() override
    {
        character.reset();
        world.shutdown();
    }

    CharacterController2DComponent& controller()
    {
        return *character->getComponent<CharacterController2DComponent>();
    }
};

TEST_F(CharacterController2DTest, HorizontalInputAcceleratesOnGround)
{
    controller().onGround = true;
    CharacterControl2DInput input;
    input.inputX = 1.0f;

    for (int i = 0; i < 30; ++i)
    {
        stepCharacterController2D(controller(), *character, system,
                                  input, 1.0f / 60.0f);
        world.update(1.0f / 60.0f);
        controller().onGround = true;  // re-assert ground each step
    }
    auto v = system.getLinearVelocity(*character);
    EXPECT_GT(v.x, controller().maxSpeed * 0.9f);
}

TEST_F(CharacterController2DTest, JumpRequiresGroundOrCoyoteTime)
{
    auto& ctrl = controller();
    ctrl.onGround = true;

    CharacterControl2DInput input;
    input.wantsJump = true;
    input.jumpHeld = true;

    const bool jumped = stepCharacterController2D(ctrl, *character, system,
                                                  input, 1.0f / 60.0f);
    EXPECT_TRUE(jumped);
    auto v = system.getLinearVelocity(*character);
    EXPECT_GT(v.y, ctrl.jumpVelocity * 0.9f);
}

TEST_F(CharacterController2DTest, CoyoteTimeAllowsLateJump)
{
    auto& ctrl = controller();
    ctrl.onGround = true;
    // Advance a frame with ground, then leave ground.
    stepCharacterController2D(ctrl, *character, system, {}, 0.016f);
    ctrl.onGround = false;

    // Simulate a few frames of "air" within the coyote window.
    for (int i = 0; i < 3; ++i)
    {
        stepCharacterController2D(ctrl, *character, system, {}, 0.016f);
    }
    ASSERT_LE(ctrl.timeSinceGrounded, ctrl.coyoteTimeSec);

    // Late jump.
    CharacterControl2DInput input;
    input.wantsJump = true;
    input.jumpHeld = true;
    const bool jumped = stepCharacterController2D(ctrl, *character, system,
                                                  input, 0.016f);
    EXPECT_TRUE(jumped);
}

TEST_F(CharacterController2DTest, AJumpAfterTheCoyoteWindowIsRefused)
{
    auto& ctrl = controller();
    ctrl.onGround = true;
    stepCharacterController2D(ctrl, *character, system, {}, 0.016f);
    ctrl.onGround = false;
    const int steps = static_cast<int>(ctrl.coyoteTimeSec / 0.016f) + 1;
    for (int i = 0; i < steps; ++i)
    {
        stepCharacterController2D(ctrl, *character, system, {}, 0.016f);
    }

    CharacterControl2DInput input;
    input.wantsJump = true;
    input.jumpHeld = true;
    EXPECT_FALSE(stepCharacterController2D(ctrl, *character, system, input, 0.016f));
    EXPECT_LE(system.getLinearVelocity(*character).y, 0.0f);
}

TEST_F(CharacterController2DTest, JumpBufferPersistsUntilLanding)
{
    auto& ctrl = controller();
    ctrl.onGround = false;

    // Press jump mid-air — buffered for jumpBufferSec.
    CharacterControl2DInput press;
    press.wantsJump = true;
    stepCharacterController2D(ctrl, *character, system, press, 0.016f);
    EXPECT_GT(ctrl.jumpBufferRemaining, 0.0f);

    // Touch down within the buffer — next step should auto-jump.
    ctrl.onGround = true;
    const bool jumped = stepCharacterController2D(ctrl, *character, system,
                                                  {}, 0.016f);
    EXPECT_TRUE(jumped);
    EXPECT_TRUE(ctrl.jumpingFromBuffer);
}

TEST_F(CharacterController2DTest, JumpBufferExpires)
{
    auto& ctrl = controller();
    ctrl.onGround = false;

    CharacterControl2DInput press;
    press.wantsJump = true;
    stepCharacterController2D(ctrl, *character, system, press, 0.016f);

    // Run several frames past the buffer without landing.
    for (int i = 0; i < 20; ++i)
    {
        stepCharacterController2D(ctrl, *character, system, {}, 0.016f);
    }
    EXPECT_FLOAT_EQ(ctrl.jumpBufferRemaining, 0.0f);

    ctrl.onGround = true;
    const bool jumped = stepCharacterController2D(ctrl, *character, system,
                                                  {}, 0.016f);
    EXPECT_FALSE(jumped);
}

TEST_F(CharacterController2DTest, VariableJumpCutReducesUpwardVelocity)
{
    auto& ctrl = controller();
    ctrl.onGround = true;
    ctrl.variableJumpCut = 0.5f;

    CharacterControl2DInput press;
    press.wantsJump = true;
    press.jumpHeld = true;
    stepCharacterController2D(ctrl, *character, system, press, 0.016f);
    ctrl.onGround = false;

    auto vBeforeCut = system.getLinearVelocity(*character);
    ASSERT_GT(vBeforeCut.y, 0.0f);

    CharacterControl2DInput release;
    release.jumpHeld = false;
    stepCharacterController2D(ctrl, *character, system, release, 0.016f);

    auto vAfterCut = system.getLinearVelocity(*character);
    EXPECT_LT(vAfterCut.y, vBeforeCut.y * 0.6f);
}

// 3D_E-1805: the cut came on every frame after the release, so a short jump was
// lower the faster the computer drew.
TEST_F(CharacterController2DTest, JumpHeightDoesNotDependOnTheFrameRate)
{
    auto& ctrl = controller();
    // The top of a jump whose button is held for @a heldSeconds.
    const auto jumpHeight = [&](int framesPerSecond, float heldSeconds)
    {
        const float dt = 1.0f / static_cast<float>(framesPerSecond);
        const int heldFrames = static_cast<int>(std::lround(heldSeconds / dt));
        system.setTransform(*character, glm::vec2(0.0f), 0.0f);
        system.setLinearVelocity(*character, glm::vec2(0.0f));
        const JPH::BodyID body = character->getComponent<RigidBody2DComponent>()->bodyId;
        const float start = world.getBodyPosition(body).y;
        float top = start;
        for (int i = 0; i < 2 * framesPerSecond; ++i)
        {
            ctrl.onGround = (i == 0);
            CharacterControl2DInput input;
            input.wantsJump = (i == 0);
            input.jumpHeld = i < heldFrames;
            stepCharacterController2D(ctrl, *character, system, input, dt);
            world.update(dt);
            top = std::max(top, world.getBodyPosition(body).y);
        }
        return top - start;
    };

    for (const float held : {0.1f, 0.3f})
    {
        const float at60 = jumpHeight(60, held);
        const float speedAtRelease = ctrl.jumpVelocity - 9.81f * held;
        const float cutSpeed = speedAtRelease * ctrl.variableJumpCut;
        EXPECT_NEAR(at60, 0.5f * (ctrl.jumpVelocity + speedAtRelease) * held
                              + cutSpeed * cutSpeed / (2.0f * 9.81f), 0.3f)
            << "the speed must be cut once; button held " << held << " s";
        EXPECT_NEAR(jumpHeight(30, held), at60, 0.12f) << "button held " << held << " s";
        EXPECT_NEAR(jumpHeight(240, held), at60, 0.12f) << "button held " << held << " s";
    }
    // Held all the way: the full height, v squared over 2 g.
    const float full = ctrl.jumpVelocity * ctrl.jumpVelocity / (2.0f * 9.81f);
    for (const int rate : {30, 60, 240})
    {
        EXPECT_NEAR(jumpHeight(rate, 2.0f), full, 0.15f) << rate << " frames a second";
    }
}

TEST_F(CharacterController2DTest, WallSlideCapsFallSpeed)
{
    auto& ctrl = controller();
    ctrl.onWall = true;
    ctrl.onGround = false;
    ctrl.wallSlideMaxSpeed = 2.0f;

    // Shove a high downward velocity at the body before the step.
    system.setLinearVelocity(*character, glm::vec2(0.0f, -20.0f));
    stepCharacterController2D(ctrl, *character, system, {}, 0.016f);
    auto v = system.getLinearVelocity(*character);
    EXPECT_GE(v.y, -2.5f);  // clamped (small slack for intermediate math)
}

TEST_F(CharacterController2DTest, NoInputAppliesGroundFriction)
{
    auto& ctrl = controller();
    ctrl.onGround = true;
    system.setLinearVelocity(*character, glm::vec2(5.0f, 0.0f));

    // No input — friction should decelerate.
    for (int i = 0; i < 30; ++i)
    {
        stepCharacterController2D(ctrl, *character, system, {}, 1.0f / 60.0f);
    }
    auto v = system.getLinearVelocity(*character);
    EXPECT_LT(std::abs(v.x), 2.0f);
}

TEST(CharacterController2D, CloneResetsRuntimeState)
{
    CharacterController2DComponent original;
    original.jumpVelocity = 15.0f;
    original.onGround = true;
    original.jumpBufferRemaining = 0.05f;

    auto cloned = original.clone();
    auto* c = static_cast<CharacterController2DComponent*>(cloned.get());
    EXPECT_FLOAT_EQ(c->jumpVelocity, 15.0f);   // authoring carried
    EXPECT_FALSE(c->onGround);                 // runtime reset
    EXPECT_FLOAT_EQ(c->jumpBufferRemaining, 0.0f);
}
