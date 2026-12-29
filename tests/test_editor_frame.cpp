// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_editor_frame.cpp
/// @brief The real editor's frame: what fullscreen still draws, and what a
///        pause keeps.
#include "core/settings.h"
#include "editor/editor.h"
#include "gl_test_fixture.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <string>

using namespace Vestige;

class EditorFrameGlTest : public Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        const std::string assets = std::filesystem::path(VESTIGE_FONT_DIR).parent_path().string();
        ASSERT_TRUE(m_editor.initialize(glfwGetCurrentContext(), assets));
        ImGui::GetIO().IniFilename = nullptr;
    }

    OnboardingSettings m_onboarding;
    ResourceManager m_resources;
    Editor m_editor;
};

// Both boxes open from a menu or at the first start, which fullscreen does not stop.
TEST_F(EditorFrameGlTest, FullscreenStillShowsTheTemplateBoxAndTheWizard_1572)
{
    Scene scene("Hall");
    m_editor.setResourceManager(&m_resources);
    m_editor.wireFirstRunWizard(&m_onboarding, {}, []() {});
    const auto frames = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            m_editor.prepareFrame();
            m_editor.drawPanels(nullptr, &scene, nullptr, nullptr, nullptr);
            m_editor.endFrame();
        }
    };
    const auto isShown = [](const char* window)
    {
        const ImGuiWindow* found = ImGui::FindWindowByName(window);
        return found != nullptr && found->Active;
    };
    frames(3);
    ASSERT_TRUE(isShown("Hierarchy"));
    ImGui::SetWindowFocus("Viewport");
    frames(2);
    for (const ImGuiKey key : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_F})
    {
        ImGui::GetIO().AddKeyEvent(key, true);
    }
    frames(3);
    for (const ImGuiKey key : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_F})
    {
        ImGui::GetIO().AddKeyEvent(key, false);
    }
    frames(3);
    ASSERT_FALSE(isShown("Hierarchy")) << "not in fullscreen";

    m_editor.getFirstRunWizard().openFromHelpMenu();
    frames(3);
    EXPECT_TRUE(isShown("Welcome to Vestige"));
    m_editor.prepareFrame();  // the menu that opens the box is drawn in a frame
    m_editor.getTemplateDialog().open();
    m_editor.drawPanels(nullptr, &scene, nullptr, nullptr, nullptr);
    m_editor.endFrame();
    frames(3);
    EXPECT_NE(ImGui::GetTopMostPopupModal(), nullptr) << "no template box";
}

// Ctrl+G groups what is selected; the grid has plain G.
TEST_F(EditorFrameGlTest, AModifiedLetterIsNotThePlainShortcut_1571)
{
    Scene scene("Hall");
    const auto frames = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            m_editor.prepareFrame();
            m_editor.drawPanels(nullptr, &scene, nullptr, nullptr, nullptr);
            m_editor.endFrame();
        }
    };
    frames(3);
    ImGui::SetWindowFocus("Viewport");
    frames(2);
    const auto pressG = [&]()
    {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_G, true);
        frames(2);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_G, false);
        frames(2);
    };
    const bool isShown = m_editor.isGridVisible();
    for (const ImGuiKey modifier : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt})
    {
        ImGui::GetIO().AddKeyEvent(modifier, true);
        frames(2);
        pressG();
        ImGui::GetIO().AddKeyEvent(modifier, false);
        frames(2);
        EXPECT_EQ(m_editor.isGridVisible(), isShown) << ImGui::GetKeyName(modifier);
    }
    pressG();
    EXPECT_NE(m_editor.isGridVisible(), isShown) << "plain G no longer works";
}

// Ctrl+H and the like are not H, which hides what is selected.
TEST_F(EditorFrameGlTest, AModifiedHLeavesTheSelectionShown_1571)
{
    Scene scene("Hall");
    const Entity* lamp = scene.createEntity("Lamp");
    m_editor.getSelection().select(lamp->getId());
    const auto frames = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            m_editor.prepareFrame();
            m_editor.drawPanels(nullptr, &scene, nullptr, nullptr, nullptr);
            m_editor.endFrame();
        }
    };
    frames(3);
    ImGui::SetWindowFocus("Viewport");
    frames(2);
    const auto pressH = [&]()
    {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_H, true);
        frames(2);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_H, false);
        frames(2);
    };
    for (const ImGuiKey modifier : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt})
    {
        ImGui::GetIO().AddKeyEvent(modifier, true);
        frames(2);
        pressH();
        ImGui::GetIO().AddKeyEvent(modifier, false);
        frames(2);
        EXPECT_TRUE(lamp->isVisible()) << ImGui::GetKeyName(modifier);
    }
    pressH();
    EXPECT_FALSE(lamp->isVisible()) << "plain H no longer works";
}

// A minimised window draws nothing, for as long as it stays so.
TEST_F(EditorFrameGlTest, APauseKeepsTheFieldInUse_1819)
{
    float height = 1.0f;
    const auto frames = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            m_editor.prepareFrame();
            ImGui::Begin("Wall");
            if (i == 0 && height == 1.0f && ImGui::GetActiveID() == 0)
            {
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::InputFloat("Height", &height);
            ImGui::End();
            m_editor.endFrame();
        }
    };
    frames(3);
    ImGuiIO& io = ImGui::GetIO();
    ASSERT_TRUE(io.WantTextInput);
    const ImGuiID field = ImGui::GetActiveID();
    io.AddInputCharactersUTF8("12");
    frames(4);
    io.AddFocusEvent(false);
    frames(2);
    for (int i = 0; i < 20; ++i)
    {
        m_editor.prepareFrame(true);
    }
    io.AddFocusEvent(true);
    frames(2);
    EXPECT_EQ(ImGui::GetActiveID(), field) << "the field is no longer in use";
    io.AddInputCharactersUTF8(".5");
    frames(4);
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frames(2);
    EXPECT_FLOAT_EQ(height, 12.5f);
}

// The viewport's tools read the mouse in a paused frame too.
TEST_F(EditorFrameGlTest, AClickDoesNotRepeatDuringAPause_1819)
{
    const auto frame = [this]()
    {
        m_editor.prepareFrame();
        m_editor.endFrame();
    };
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frame();
    ASSERT_TRUE(ImGui::IsMouseClicked(0));
    m_editor.prepareFrame(true);
    EXPECT_FALSE(ImGui::IsMouseClicked(0));
    EXPECT_FALSE(ImGui::IsMouseDown(0));
}

TEST_F(EditorFrameGlTest, ANoticeStaysForItsTimeAfterAPause_1819)
{
    const auto frame = [this]()
    {
        m_editor.prepareFrame();
        m_editor.drawPanels(nullptr, nullptr, nullptr, nullptr, nullptr);
        m_editor.endFrame();
    };
    const auto isNoticeShown = []()
    {
        const ImGuiWindow* notice = ImGui::FindWindowByName("##Notification");
        return notice != nullptr && notice->Active;
    };
    frame();
    m_editor.showNotification("The prefab lacks a model", 8.0f);
    frame();
    ASSERT_TRUE(isNoticeShown());
    m_editor.prepareFrame(true);
    glfwSetTime(glfwGetTime() + 60.0);  // a minute, minimised
    m_editor.prepareFrame(true);
    frame();
    frame();
    EXPECT_TRUE(isNoticeShown()) << "the minute counted";
    for (int i = 0; i < 40; ++i)
    {
        glfwSetTime(glfwGetTime() + 0.25);
        frame();
    }
    EXPECT_FALSE(isNoticeShown()) << "it never goes away";
}
