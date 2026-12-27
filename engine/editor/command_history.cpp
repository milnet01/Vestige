// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file command_history.cpp
/// @brief CommandHistory implementation — undo/redo stack with dirty tracking.
#include "editor/command_history.h"
#include "core/logger.h"

namespace Vestige
{

size_t CommandHistory::countOverLimits() const
{
    // From the newest back, for as long as the commands fit.
    size_t kept = 0;
    size_t bytes = 0;
    while (kept < m_commands.size() && kept < MAX_COMMANDS)
    {
        bytes += m_commands[m_commands.size() - 1 - kept]->getMemoryBytes();
        if (bytes > MAX_BYTES && kept > 0)
        {
            break;
        }
        ++kept;
    }
    return m_commands.size() - kept;
}

void CommandHistory::execute(std::unique_ptr<EditorCommand> cmd)
{
    if (!cmd)
    {
        return;
    }

    // Execute the command
    cmd->execute();

    // Discard any redo branch (commands after current index).
    // If the saved state lives in the discarded branch (savedVersion > version),
    // it can no longer be reached — mark it lost so isDirty() stays true even
    // when the new execute happens to bump m_version back to the old saved value.
    if (m_currentIndex + 1 < static_cast<int>(m_commands.size()))
    {
        if (m_savedVersion > m_version)
        {
            m_savedVersionLost = true;
        }
        m_commands.erase(m_commands.begin() + m_currentIndex + 1, m_commands.end());
    }

    // Push the new command
    m_commands.push_back(std::move(cmd));
    m_currentIndex = static_cast<int>(m_commands.size()) - 1;
    ++m_version;

    // Trim oldest commands if we exceed a limit
    if (const size_t trimCount = countOverLimits(); trimCount > 0)
    {
        m_commands.erase(m_commands.begin(),
                         m_commands.begin() + static_cast<ptrdiff_t>(trimCount));
        m_currentIndex -= static_cast<int>(trimCount);

        // Lowest reachable version after trim is achieved by undoing down to
        // index -1 (before the oldest remaining command): that is
        // m_version - (m_currentIndex + 1). If the saved version sits below
        // that floor it is permanently unreachable.
        if (m_savedVersion < m_version - m_currentIndex - 1)
        {
            m_savedVersionLost = true;
        }
    }

    Logger::info("Executed: " + m_commands[static_cast<size_t>(m_currentIndex)]->getDescription());
}

void CommandHistory::undo()
{
    if (!canUndo())
    {
        return;
    }

    m_commands[static_cast<size_t>(m_currentIndex)]->undo();
    Logger::info("Undo: " + m_commands[static_cast<size_t>(m_currentIndex)]->getDescription());
    --m_currentIndex;
    --m_version;
}

void CommandHistory::redo()
{
    if (!canRedo())
    {
        return;
    }

    ++m_currentIndex;
    ++m_version;
    m_commands[static_cast<size_t>(m_currentIndex)]->execute();
    Logger::info("Redo: " + m_commands[static_cast<size_t>(m_currentIndex)]->getDescription());
}

void CommandHistory::clear()
{
    m_commands.clear();
    m_currentIndex = -1;
    m_version = 0;
    m_savedVersion = 0;
    m_savedVersionLost = false;
}

bool CommandHistory::canUndo() const
{
    return m_currentIndex >= 0;
}

bool CommandHistory::canRedo() const
{
    return m_currentIndex + 1 < static_cast<int>(m_commands.size());
}

bool CommandHistory::isDirty() const
{
    if (m_savedVersionLost) return true;
    return m_version != m_savedVersion;
}

void CommandHistory::markSaved()
{
    m_savedVersion = m_version;
    m_savedVersionLost = false;
}

void CommandHistory::markUnsavedChange()
{
    // Phase 10.9 Slice 12 Ed7. Sticky-dirty flag for non-undoable
    // scene replacements (wizard apply, template apply). Clears on
    // the next markSaved() (Save / Save As), same as the existing
    // saved-version-fell-off-trim-window path.
    m_savedVersionLost = true;
}

const std::vector<std::unique_ptr<EditorCommand>>& CommandHistory::getCommands() const
{
    return m_commands;
}

int CommandHistory::getCurrentIndex() const
{
    return m_currentIndex;
}

} // namespace Vestige
