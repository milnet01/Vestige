// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_player_gamepad.cpp
/// @brief 3D_E-1561: the sticks and triggers move and turn the player through
///        the bindings, so they can be rebound. A probe stands in for the
///        gamepad; the window is there because the input manager needs one.
#include "core/event_bus.h"
#include "core/first_person_controller.h"
#include "core/input_manager.h"
#include "core/settings.h"
#include "core/settings_apply.h"
#include "gl_test_fixture.h"
#include "input/input_bindings.h"
#include "renderer/camera.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <utility>

using namespace Vestige;

namespace
{

constexpr float FRAME = 1.0f / 60.0f;
const InputBinding LEFT_STICK_UP   = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);
const InputBinding LEFT_STICK_LEFT = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_X, -1);
const InputBinding RIGHT_STICK_UP  = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_Y, -1);
const InputBinding RIGHT_TRIGGER   = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER);
const InputBinding LEFT_BUMPER     = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER);

class PlayerGamepad : public Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped()) return;
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        m_window.reset(glfwCreateWindow(64, 64, "gamepad", nullptr, nullptr));
        ASSERT_NE(m_window, nullptr);
        m_input = std::make_unique<InputManager>(m_window.get(), m_events);
        m_player = std::make_unique<FirstPersonController>(m_camera, *m_input);
        addPlayerActions(m_bindings);
        m_player->setActionMap(&m_bindings);
        m_player->setBindingProbe([this](const InputBinding& binding)
        {
            const auto it = m_pushed.find(binding.code);
            return it != m_pushed.end() && it->second.first == binding.device
                ? it->second.second : 0.0f;
        });
    }

    void push(const InputBinding& binding, float amount)
    {
        m_pushed = {{binding.code, {binding.device, amount}}};
    }

    /// The speed forward, up and to the right for what is pushed now.
    glm::vec3 speeds()
    {
        const glm::vec3 velocity = m_player->computeDesiredVelocity(FRAME);
        const glm::vec3 front = m_camera.getFront();
        const glm::vec3 right = glm::normalize(glm::cross(front, glm::vec3(0.0f, 1.0f, 0.0f)));
        return {glm::dot(velocity, right), velocity.y, glm::dot(velocity, front)};
    }

    /// How far one frame of what is pushed now turns the view up, in degrees.
    float turnUp()
    {
        const float before = m_camera.getPitch();
        m_player->processLookOnly(FRAME);
        return m_camera.getPitch() - before;
    }

    /// The mouse arrives at a place in the window, as GLFW reports it.
    void mouseAt(double x, double y)
    {
        const GLFWcursorposfun report = glfwSetCursorPosCallback(m_window.get(), nullptr);
        ASSERT_NE(report, nullptr);
        glfwSetCursorPosCallback(m_window.get(), report);
        report(m_window.get(), x, y);
    }

    struct WindowDeleter
    {
        void operator()(GLFWwindow* window) const { glfwDestroyWindow(window); }
    };
    EventBus m_events;
    Camera m_camera{glm::vec3(0.0f)};
    InputActionMap m_bindings;
    std::map<int, std::pair<InputDevice, float>> m_pushed;
    std::unique_ptr<GLFWwindow, WindowDeleter> m_window;
    std::unique_ptr<InputManager> m_input;
    std::unique_ptr<FirstPersonController> m_player;
};

}  // namespace

TEST_F(PlayerGamepad, TheDefaultBindingsMoveAndTurnThePlayer_1561)
{
    push(LEFT_STICK_UP, 1.0f);
    const float walk = speeds().z;
    EXPECT_GT(walk, 1.0f) << "the left stick pushed forward";
    push(LEFT_STICK_LEFT, 1.0f);
    EXPECT_LT(speeds().x, -1.0f);
    push(RIGHT_TRIGGER, 1.0f);
    EXPECT_GT(speeds().y, 1.0f);

    push(RIGHT_STICK_UP, 1.0f);
    EXPECT_GT(turnUp(), 0.01f);
    EXPECT_EQ(speeds(), glm::vec3(0.0f)) << "the right stick only turns";

    push(LEFT_STICK_UP, 1.0f);
    m_pushed[LEFT_BUMPER.code] = {LEFT_BUMPER.device, 1.0f};
    EXPECT_GT(speeds().z, walk * 1.5f) << "the left bumper sprints";
}

TEST_F(PlayerGamepad, AReboundStickStopsDoingWhatItDid_1561)
{
    ASSERT_TRUE(m_bindings.setGamepad(MovementActions::Forward, RIGHT_STICK_UP));
    ASSERT_TRUE(m_bindings.setGamepad(LookActions::Up, LEFT_STICK_UP));
    push(LEFT_STICK_UP, 1.0f);
    EXPECT_EQ(speeds(), glm::vec3(0.0f));
    EXPECT_GT(turnUp(), 0.01f);
    push(RIGHT_STICK_UP, 1.0f);
    EXPECT_GT(speeds().z, 1.0f);
    EXPECT_EQ(turnUp(), 0.0f);
}

TEST_F(PlayerGamepad, EachStickKeepsItsDeadZoneWhateverItDoes_1561)
{
    m_player->setGamepadDeadzones(0.5f, 0.1f);
    ASSERT_TRUE(m_bindings.setGamepad(LookActions::Up, LEFT_STICK_UP));
    push(LEFT_STICK_UP, 0.4f);
    EXPECT_EQ(turnUp(), 0.0f) << "inside the left stick's dead zone";
    ASSERT_TRUE(m_bindings.setGamepad(MovementActions::Forward, RIGHT_STICK_UP));
    push(RIGHT_STICK_UP, 0.4f);
    EXPECT_GT(speeds().z, 0.0f) << "outside the right stick's dead zone";
}

TEST_F(PlayerGamepad, InvertingTheGamepadIsNotInvertingTheMouse_1561)
{
    push(RIGHT_STICK_UP, 1.0f);
    ControlsSettings controls;
    controls.invertY = true;
    ControllerControlsApplySink sink(*m_player);
    applyControls(controls, sink);
    EXPECT_GT(turnUp(), 0.01f) << "the mouse's switch turned the stick over";
    controls.gamepadInvertY = true;
    applyControls(controls, sink);
    EXPECT_LT(turnUp(), -0.01f);
}

// Play captures the mouse and a menu or Stop frees it again. GLFW may report no
// position in between, and counts from another place each time.
TEST_F(PlayerGamepad, CapturingTheMouseDoesNotTurnTheView_1579)
{
    const auto turnedBy = [this](bool isWalking)
    {
        const float before = m_camera.getYaw();
        if (isWalking)
        {
            m_player->processLookOnly(FRAME);  // the physics walker moves the player
        }
        else
        {
            m_player->update(FRAME);
        }
        m_input->update();
        return m_camera.getYaw() - before;
    };
    mouseAt(10.0, 10.0);
    m_input->update();
    for (const bool isWalking : {false, true})
    {
        m_input->setCursorEnabled(false);  // Play
        mouseAt(500.0, 400.0);
        EXPECT_EQ(turnedBy(isWalking), 0.0f) << "on Play, walking " << isWalking;
        mouseAt(5000.0, 400.0);
        EXPECT_GT(turnedBy(isWalking), 1.0f) << "the mouse must still turn the view";

        m_input->setCursorEnabled(true);  // the pause menu, or Stop
        m_input->setCursorEnabled(false);
        mouseAt(301.0, 200.0);
        EXPECT_EQ(turnedBy(isWalking), 0.0f) << "after a pause, walking " << isWalking;
        m_input->setCursorEnabled(false);  // no change, so no new starting point
        mouseAt(311.0, 200.0);
        EXPECT_GT(turnedBy(isWalking), 0.0f);

        mouseAt(900.0, 200.0);
        m_input->setCursorEnabled(true);
        EXPECT_EQ(turnedBy(isWalking), 0.0f) << "movement from before the change";
        mouseAt(40.0, 30.0);
        EXPECT_EQ(turnedBy(isWalking), 0.0f) << "on Stop";
    }
}
