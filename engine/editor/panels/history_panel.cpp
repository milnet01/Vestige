// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file history_panel.cpp
/// @brief History panel implementation — scrollable undo/redo list.
#include "editor/panels/history_panel.h"
#include "editor/command_history.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <string>

namespace Vestige
{

std::string HistoryPanel::entryLabel(int index, int currentIndex, const std::string& description)
{
    std::string label = (index == currentIndex) ? "> " : "  ";
    label += std::to_string(index + 1) + ". " + description;
    if (index > currentIndex)
    {
        label += " (redo)";
    }
    return label;
}

void HistoryPanel::draw(CommandHistory& history)
{
    // A hidden or collapsed window draws nothing, so build no labels for it.
    if (ImGui::GetCurrentWindowRead()->SkipItems)
    {
        return;
    }

    const auto& commands = history.getCommands();
    int currentIndex = history.getCurrentIndex();

    ImGui::Text("History (%d)", static_cast<int>(commands.size()));
    ImGui::Separator();

    // "Initial State" entry — represents the state before any commands
    {
        bool isBase = (currentIndex == -1);
        if (ImGui::Selectable(isBase ? "> Initial State###initial" : "  Initial State###initial", isBase))
        {
            // Undo everything to return to base state
            while (history.canUndo())
            {
                history.undo();
            }
        }
    }

    // Command entries; only the rows on screen are built.
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(commands.size()), ImGui::GetTextLineHeightWithSpacing());
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            bool isCurrent = (i == currentIndex);
            bool isRedoTerritory = (i > currentIndex);

            // Gray out redo territory
            if (isRedoTerritory)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.40f, 0.40f, 0.45f, 1.0f));
            }

            // Build label: "> N. Description (redo)"; the ### id keeps the row's identity stable.
            std::string label = entryLabel(i, currentIndex,
                                           commands[static_cast<size_t>(i)]->getDescription())
                + "###hist" + std::to_string(i);

            if (ImGui::Selectable(label.c_str(), isCurrent))
            {
                // Click-to-jump: undo or redo to reach this index
                while (history.getCurrentIndex() > i)
                {
                    history.undo();
                }
                while (history.getCurrentIndex() < i)
                {
                    history.redo();
                }
            }

            if (isRedoTerritory)
            {
                ImGui::PopStyleColor();
            }
        }
    }

    // Auto-scroll to current position only when it changes, so the user can
    // scroll away from it between changes.
    const bool indexChanged = (currentIndex != m_lastScrolledIndex);
    m_lastScrolledIndex = currentIndex;
    if (indexChanged && currentIndex >= 0)
    {
        float itemHeight = ImGui::GetTextLineHeightWithSpacing();
        float targetY = static_cast<float>(currentIndex + 1) * itemHeight;
        float scrollY = ImGui::GetScrollY();
        float windowHeight = ImGui::GetWindowHeight();

        if (targetY < scrollY || targetY > scrollY + windowHeight - itemHeight * 2)
        {
            ImGui::SetScrollY(targetY - windowHeight * 0.5f);
        }
    }
}

} // namespace Vestige
