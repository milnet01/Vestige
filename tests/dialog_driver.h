// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dialog_driver.h
/// @brief Asks ImGui where a dialog's buttons are, at normal and larger text.
#pragma once

#include "imgui_panel_helpers.h"

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Vestige::Test
{

/// @brief Draws dialogs on a 1600 x 1000 screen with the editor's font and the
///        spacing that places buttons, and finds them.
class DialogDriver
{
public:
    /// @param textScale 1 for the editor's normal text, 2 for twice as large.
    DialogDriver(float textScale, std::function<void()> drawDialogs)
        : m_drawDialogs(std::move(drawDialogs))
        , m_panel([this]() { draw(); }, ImVec2(1500.0f, 900.0f))
    {
        ImGuiIO& io = ImGui::GetIO();
        const std::string font = std::string(VESTIGE_FONT_DIR) + "/inter_tight.ttf";
        io.FontDefault = io.Fonts->AddFontFromFileTTF(font.c_str(), 18.0f);
        // Of Editor::setupTheme() only what decides a button's size and place.
        ImGuiStyle& style = ImGui::GetStyle();
        style.FontSizeBase = 18.0f;
        style.FontScaleMain = textScale;
        style.WindowPadding = ImVec2(10.0f, 10.0f);
        style.FramePadding = ImVec2(8.0f, 5.0f);
        style.ItemSpacing = ImVec2(8.0f, 6.0f);
    }

    void frames(int count = 1) { m_panel.frames(count); }

    /// Where the button is on the screen, less what is cut off at the sides of
    /// its window; nothing when the window does not draw it.
    std::optional<ImRect> buttonRect(const char* window, const char* label)
    {
        ImGuiWindow* found = ImGui::FindWindowByName(window);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        // ImGui records the place of the item that has the keyboard focus.
        const ImRect none(-1.0f, -1.0f, -1.0f, -1.0f);
        const ImGuiID id = found->GetID(label);
        ImGui::GetCurrentContext()->NavWindow = found;
        ImGui::SetNavID(id, ImGuiNavLayer_Main, 0, none);
        frames();
        const ImRect place = found->NavRectRel[ImGuiNavLayer_Main];
        if (ImGui::GetCurrentContext()->NavId != id || place.Min.x == none.Min.x)
        {
            return std::nullopt;
        }
        return ImGui::WindowRectRelToAbs(found, place);
    }

    /// Fails unless each button shows its whole label, with the frame's
    /// padding, inside the window and no
    /// two of them overlap.
    void expectButtonsShown(const char* window, const std::vector<std::string>& labels)
    {
        for (const std::string& label : labels)
        {
            m_neededWidth[label] = 0.0f;  // draw() fills these in
        }
        frames(4);  // a box that fits its contents settles

        std::vector<ImRect> rects;
        for (const std::string& label : labels)
        {
            const auto rect = buttonRect(window, label.c_str());
            ASSERT_TRUE(rect.has_value()) << window << ": no button " << label;
            const ImRect inner = ImGui::FindWindowByName(window)->InnerRect;
            EXPECT_GE(rect->GetWidth(), m_neededWidth[label]) << window << ": cut off: " << label;
            EXPECT_GE(rect->Min.x, inner.Min.x) << window << ": left of the window: " << label;
            EXPECT_LE(rect->Max.x, inner.Max.x) << window << ": right of the window: " << label;
            EXPECT_LE(rect->Max.y, inner.Max.y) << window << ": below the window: " << label;
            for (size_t i = 0; i < rects.size(); ++i)
            {
                EXPECT_FALSE(rects[i].Overlaps(*rect))
                    << window << ": " << label << " lies over " << labels[i];
            }
            rects.push_back(*rect);
        }
    }

    /// Clicks the middle of the button as it is drawn, whatever is under it.
    void click(const char* window, const char* label)
    {
        frames(4);
        const auto rect = buttonRect(window, label);
        ASSERT_TRUE(rect.has_value()) << window << ": no button " << label;
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(rect->GetCenter().x, rect->GetCenter().y);
        frames(2);
        io.AddMouseButtonEvent(0, true);
        frames();
        io.AddMouseButtonEvent(0, false);
        frames(2);
    }

private:
    void draw()
    {
        // Takes the size and place PanelDriver sets for the next window.
        ImGui::Begin("##host", nullptr, ImGuiWindowFlags_NoBringToFrontOnFocus);
        for (auto& [label, width] : m_neededWidth)
        {
            width = ImGui::CalcTextSize(label.c_str()).x
                + ImGui::GetStyle().FramePadding.x * 2.0f;
        }
        ImGui::End();
        m_drawDialogs();
    }

    std::function<void()> m_drawDialogs;
    std::map<std::string, float> m_neededWidth;
    PanelDriver m_panel;
};

} // namespace Vestige::Test
