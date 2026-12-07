// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file history_panel.h
/// @brief Undo history panel — scrollable list of commands with click-to-jump.
#pragma once

#include <string>

namespace Vestige
{

class CommandHistory;

/// @brief Draws the undo/redo history as a scrollable list.
///
/// The current position is highlighted, redo territory is grayed out.
/// Clicking an entry jumps to that point in history by undoing/redoing
/// the appropriate commands.
class HistoryPanel
{
public:
    /// @brief Draws the history panel contents inside the current ImGui window.
    /// @param history Command history to display.
    void draw(CommandHistory& history);

    /// @brief Display text of one history row. The current row starts with a
    ///        "> " cursor and redo rows end in " (redo)", so neither is shown
    ///        by colour alone.
    /// @param index Zero-based position in the history.
    /// @param currentIndex History's current position (-1 for the initial state).
    /// @param description The command's description.
    static std::string entryLabel(int index, int currentIndex, const std::string& description);

private:
    /// @brief Current index at the last draw; the list scrolls only when it changes.
    int m_lastScrolledIndex = -2;
};

} // namespace Vestige
