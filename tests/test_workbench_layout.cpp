// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_workbench_layout.cpp
/// @brief 3D_E-1064: with no saved imgui.ini the Workbench windows are tiled,
///        not piled on one spot.
#include "workbench_layout.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <set>

using namespace Vestige;

namespace
{

class WorkbenchLayoutTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_context = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;  // a first launch: nothing saved
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.DisplaySize = ImVec2(1600.0f, 900.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
    }

    void TearDown() override { ImGui::DestroyContext(m_context); }

    /// One frame as Workbench::render() runs it: layout, dockspace, panels.
    bool frame()
    {
        ImGui::NewFrame();
        const ImGuiID dockspaceId = ImGui::GetID("WorkbenchDock");
        const bool built = ensureWorkbenchDefaultLayout(dockspaceId, ImGui::GetIO().DisplaySize);
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("WorkbenchDockSpace", nullptr,
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar);
        ImGui::DockSpace(dockspaceId);
        ImGui::End();
        for (const char* title : workbenchPanelTitles())
        {
            ImGui::Begin(title);
            ImGui::End();
        }
        ImGui::Render();
        return built;
    }

    ImGuiContext* m_context = nullptr;
};

}  // namespace

TEST_F(WorkbenchLayoutTest, FirstLaunchDocksEveryPanelIntoSeveralAreas)
{
    EXPECT_TRUE(frame());
    frame();  // docking settles over a second frame

    std::set<ImGuiID> areas;
    for (const char* title : workbenchPanelTitles())
    {
        ImGuiWindow* window = ImGui::FindWindowByName(title);
        ASSERT_NE(window, nullptr) << title;
        EXPECT_NE(window->DockId, 0u) << title << " floats instead of docking";
        areas.insert(window->DockId);
    }
    EXPECT_GE(areas.size(), 4u) << "the panels still pile into too few areas";
}

TEST_F(WorkbenchLayoutTest, ASavedLayoutIsNotReplaced)
{
    EXPECT_TRUE(frame());
    EXPECT_FALSE(frame()) << "a second frame rebuilt a layout that already exists";
}
