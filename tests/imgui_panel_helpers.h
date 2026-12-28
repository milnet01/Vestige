// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file imgui_panel_helpers.h
/// @brief Drives a real editor panel headlessly: an ImGui context with no
///        window, and a mouse and keys that act on it.
#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <cstring>
#include <functional>
#include <optional>
#include <utility>

namespace Vestige::Test
{

/// @brief An ImGui context with a font, and the frames a test runs in it.
class PanelDriver
{
public:
    /// @param drawPanel Draws the panel under test, in its own window or one
    ///        it opens here; called once per frame.
    explicit PanelDriver(std::function<void()> drawPanel, ImVec2 size = ImVec2(500.0f, 900.0f))
        : m_drawPanel(std::move(drawPanel))
        , m_size(size)
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(size.x + 100.0f, size.y + 100.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // as in the editor
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        // By name: AddFontDefault() picks by the text size, which tests change.
        io.Fonts->AddFontDefaultBitmap();
    }
    ~PanelDriver() { ImGui::DestroyContext(); }
    PanelDriver(const PanelDriver&) = delete;
    PanelDriver& operator=(const PanelDriver&) = delete;

    void frames(int count = 1)
    {
        for (int i = 0; i < count; ++i)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(m_size);
            m_drawPanel();
            ImGui::Render();
        }
    }

    /// A point over the item, found by hovering only, so no stray click lands.
    std::optional<ImVec2> find(ImGuiID id)
    {
        for (float y = 2.0f; y < m_size.y; y += 4.0f)
        {
            for (float x = 12.0f; x < m_size.x; x += 24.0f)
            {
                ImGui::GetIO().AddMousePosEvent(x, y);
                frames();
                if (ImGui::GetHoveredID() == id)
                {
                    return ImVec2(x, y);
                }
            }
        }
        return std::nullopt;
    }

    /// Clicks the item; false when it is not on show.
    bool click(ImGuiID id)
    {
        const auto at = find(id);
        if (at)
        {
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            frames();
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            frames(30);  // past the double-click time
        }
        return at.has_value();
    }

    /// Presses the item, drags it right over several frames and lets go.
    bool drag(ImGuiID id)
    {
        const auto at = find(id);
        if (at)
        {
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            frames();
            for (int i = 1; i <= 10; ++i)
            {
                ImGui::GetIO().AddMousePosEvent(at->x + 5.0f * static_cast<float>(i), at->y);
                frames();
            }
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            frames(30);
        }
        return at.has_value();
    }

    /// Ctrl+clicks a slider or drag field, which makes it a text box, types
    /// @a text over its value and presses Enter.
    bool type(ImGuiID id, const char* text)
    {
        const auto at = find(id);
        if (at)
        {
            ImGuiIO& io = ImGui::GetIO();
            io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddMouseButtonEvent(0, true);
            frames();
            io.AddMouseButtonEvent(0, false);
            frames();
            io.AddKeyEvent(ImGuiKey_A, true);
            frames();
            io.AddKeyEvent(ImGuiKey_A, false);
            io.AddKeyEvent(ImGuiMod_Ctrl, false);
            frames();
            io.AddInputCharactersUTF8(text);
            frames();
            press(ImGuiKey_Enter);
            frames(30);
        }
        return at.has_value();
    }

    /// Types @a text over the value of a slider or drag field and presses Enter,
    /// as after Tab to it, so the field need not be in view.
    void typeDirectly(ImGuiID id, const char* text)
    {
        ImGuiContext& context = *ImGui::GetCurrentContext();
        context.NavNextActivateId = id;
        context.NavNextActivateFlags = ImGuiActivateFlags_PreferInput;
        frames(2);
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frames(2);
        press(ImGuiKey_Enter);
    }

    void press(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(key, true);
        frames();
        ImGui::GetIO().AddKeyEvent(key, false);
        frames(3);
    }

    /// Opens a combo by mouse and picks the entry below the current one with
    /// the keyboard.
    bool pickNextByKeyboard(ImGuiID combo)
    {
        const bool isFound = click(combo);
        press(ImGuiKey_DownArrow);
        press(ImGuiKey_Enter);
        return isFound;
    }

    /// The id of an item straight inside a window.
    static ImGuiID idIn(const char* window, const char* label)
    {
        ImGuiWindow* found = ImGui::FindWindowByName(window);
        return found ? found->GetID(label) : 0;
    }

    /// The id of a tab, which is also the seed of the ids of what it holds.
    static ImGuiID tabId(const char* window, const char* tabBar, const char* tab)
    {
        ImGuiTabBar* bar = ImGui::GetCurrentContext()->TabBars.GetByKey(idIn(window, tabBar));
        if (bar)
        {
            for (ImGuiTabItem& item : bar->Tabs)
            {
                if (std::strcmp(ImGui::TabBarGetTabName(bar, &item), tab) == 0)
                {
                    return item.ID;
                }
            }
        }
        return 0;
    }

private:
    std::function<void()> m_drawPanel;
    ImVec2 m_size;
};

} // namespace Vestige::Test
