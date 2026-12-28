// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_editor_frame.cpp
/// @brief The real editor's frame: what fullscreen still draws, and what a
///        pause keeps.
#include "core/settings.h"
#include "editor/editor.h"
#include "gl_test_fixture.h"
#include "resource/resource_manager.h"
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
