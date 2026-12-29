// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_engine_gamepad.cpp
/// @brief 3D_E-1628: the engine's own handling of gamepad buttons, in menus and
///        for its hotkeys. A stand-in gamepad and no engine start-up.
#include "core/engine.h"
#include "core/first_person_controller.h"
#include "core/input_manager.h"
#include "core/system_events.h"
#include "gl_test_fixture.h"
#include "systems/ui_system.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <memory>
#include <vector>

namespace Vestige
{

class EngineGamepadTest : public Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped()) return;
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        m_window.reset(glfwCreateWindow(64, 64, "gamepad", nullptr, nullptr));
        ASSERT_NE(m_window, nullptr);
        m_engine = std::make_unique<Engine>();
        m_engine->m_inputManager =
            std::make_unique<InputManager>(m_window.get(), m_engine->m_eventBus);
        m_engine->m_uiSystem = &m_ui;
        m_engine->m_enableGameScreens = true;
        input().setGamepadSource([this]()
        {
            ++m_timesAsked;
            return std::vector<GamepadState>{m_gamepad};
        });
        m_engine->m_eventBus.subscribe<KeyPressedEvent>([this](const KeyPressedEvent& event)
        {
            m_keys.push_back(event.keyCode);
        });
        InputAction screenshot;
        screenshot.id = "Screenshot";
        screenshot.gamepad = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_START);
        screenshot.secondary = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_X);
        m_engine->m_inputActionMap.addAction(screenshot);
        frame();
    }

    void TearDown() override
    {
        m_engine.reset();
        m_window.reset();
        GLTestFixture::TearDown();
    }

    InputManager& input() { return *m_engine->m_inputManager; }

    /// What the engine does with the gamepad in one frame.
    void frame(float seconds = 1.0f / 60.0f)
    {
        m_engine->m_secondsSinceMenuPress += seconds;
        if (m_isEscapePressed)
        {
            m_isEscapePressed = false;
            m_engine->runEscapeOnGameScreen();
        }
        input().pollGamepads();
        m_engine->runHotkeysFromButtons();
        m_engine->runMenuGamepad(seconds);
    }

    /// Presses a button and lets it go; returns the keys the engine sent.
    std::vector<int> press(int button)
    {
        m_keys.clear();
        m_gamepad.buttons[static_cast<size_t>(button)] = GLFW_PRESS;
        frame();
        m_gamepad.buttons[static_cast<size_t>(button)] = GLFW_RELEASE;
        frame();
        return m_keys;
    }

    void enableGameScreens(bool enabled) { m_engine->m_enableGameScreens = enabled; }

    void addPlayer()
    {
        m_engine->m_controller =
            std::make_unique<FirstPersonController>(*m_engine->m_camera, input());
    }

    void syncCursor() { m_engine->syncCursorToGameScreen(); }

    bool takeScreenshotRequest()
    {
        const bool wasAsked = m_engine->m_isScreenshotAsked;
        m_engine->m_isScreenshotAsked = false;
        return wasAsked;
    }

    struct WindowDeleter
    {
        void operator()(GLFWwindow* window) const { glfwDestroyWindow(window); }
    };

    UISystem m_ui;
    std::unique_ptr<GLFWwindow, WindowDeleter> m_window;
    std::unique_ptr<Engine> m_engine;
    GamepadState m_gamepad;
    std::vector<int> m_keys;
    int m_timesAsked = 0;
    bool m_isEscapePressed = false;  ///< Arrives with the next frame's events.
};

TEST_F(EngineGamepadTest, StartOpensAndClosesThePauseMenu_1628)
{
    m_ui.setRootScreen(GameScreen::Playing);
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Paused);
    frame(0.2f);
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Playing);
    EXPECT_FALSE(takeScreenshotRequest()) << "Start did two things at once";

    m_ui.setRootScreen(GameScreen::MainMenu);
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::MainMenu);
    enableGameScreens(false);  // the editor's Play has no pause menu
    m_ui.setRootScreen(GameScreen::Playing);
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Playing);
}

// A controller program can send Escape for the press of Start the engine sees too.
TEST_F(EngineGamepadTest, StartAndEscapeTogetherAreOnePress_1628)
{
    m_ui.setRootScreen(GameScreen::Playing);
    m_isEscapePressed = true;
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Paused) << "both in one frame";
    frame(0.2f);
    m_isEscapePressed = true;
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Playing) << "both in one frame, to resume";

    frame(0.2f);
    press(GLFW_GAMEPAD_BUTTON_START);
    m_isEscapePressed = true;
    frame();
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Paused) << "Escape a few frames after Start";
    frame(0.2f);
    m_isEscapePressed = true;
    frame();
    press(GLFW_GAMEPAD_BUTTON_START);
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Playing) << "Start a frame after Escape";

    frame(0.2f);
    m_isEscapePressed = true;
    frame();
    EXPECT_EQ(m_ui.getCurrentScreen(), GameScreen::Paused) << "a press of its own";
}

// The pause menu frees the mouse and closing it captures it, without the mouse
// having moved.
TEST_F(EngineGamepadTest, APauseDoesNotTurnTheView_1579)
{
    const auto mouseAt = [this](double x)
    {
        const GLFWcursorposfun report = glfwSetCursorPosCallback(m_window.get(), nullptr);
        glfwSetCursorPosCallback(m_window.get(), report);
        report(m_window.get(), x, 0.0);
    };
    addPlayer();
    m_ui.setRootScreen(GameScreen::Playing);
    syncCursor();
    mouseAt(0.0);
    mouseAt(9000.0);
    input().update();

    m_ui.setRootScreen(GameScreen::Paused);
    syncCursor();
    EXPECT_EQ(glfwGetInputMode(m_window.get(), GLFW_CURSOR), GLFW_CURSOR_NORMAL);
    m_ui.setRootScreen(GameScreen::Playing);
    syncCursor();
    EXPECT_EQ(glfwGetInputMode(m_window.get(), GLFW_CURSOR), GLFW_CURSOR_DISABLED);
    mouseAt(30.0);
    EXPECT_EQ(input().getMouseDelta(), glm::vec2(0.0f)) << "the view jumps";
}

TEST_F(EngineGamepadTest, MenuButtonsReachTheMenuAndBNeverEndsTheGame_1628)
{
    m_ui.setRootScreen(GameScreen::Paused);
    EXPECT_EQ(press(GLFW_GAMEPAD_BUTTON_DPAD_DOWN), std::vector<int>{GLFW_KEY_DOWN});
    EXPECT_EQ(press(GLFW_GAMEPAD_BUTTON_B), std::vector<int>{GLFW_KEY_ESCAPE});

    m_ui.setRootScreen(GameScreen::MainMenu);
    EXPECT_EQ(press(GLFW_GAMEPAD_BUTTON_A), std::vector<int>{GLFW_KEY_ENTER});
    EXPECT_TRUE(press(GLFW_GAMEPAD_BUTTON_B).empty()) << "B would end the game";

    m_ui.setRootScreen(GameScreen::Playing);
    EXPECT_TRUE(press(GLFW_GAMEPAD_BUTTON_A).empty()) << "no menu is open";
}

TEST_F(EngineGamepadTest, AGamepadButtonRunsAHotkey_1524)
{
    m_ui.setRootScreen(GameScreen::Playing);
    press(GLFW_GAMEPAD_BUTTON_Y);
    EXPECT_FALSE(takeScreenshotRequest());
    press(GLFW_GAMEPAD_BUTTON_X);
    EXPECT_TRUE(takeScreenshotRequest());
}

TEST_F(EngineGamepadTest, GamepadsAreReadOnceAFrame_1561)
{
    m_timesAsked = 0;
    m_gamepad.axes[GLFW_GAMEPAD_AXIS_LEFT_X] = -0.75f;
    frame();
    EXPECT_FLOAT_EQ(input().bindingAxisValue(
        InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_X, -1)), 0.75f);
    EXPECT_FLOAT_EQ(input().bindingAxisValue(
        InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER)), 0.0f);
    EXPECT_FALSE(input().isBindingDown(InputBinding::gamepad(99)));
    EXPECT_EQ(m_timesAsked, 1) << "asked again for every binding";
}

} // namespace Vestige
