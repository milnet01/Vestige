// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file editor_command.h
/// @brief Abstract base class for undoable editor commands.
#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace Vestige
{

/// @brief Abstract base for all undoable editor commands.
///
/// Commands are executed via CommandHistory::execute(), which calls execute()
/// and pushes the command onto the undo stack. Undo calls undo(), redo calls
/// execute() again.
class EditorCommand
{
public:
    virtual ~EditorCommand() = default;

    /// @brief Applies the change (first time or redo).
    virtual void execute() = 0;

    /// @brief Reverses the change.
    virtual void undo() = 0;

    /// @brief Returns a human-readable description for the history panel.
    virtual std::string getDescription() const = 0;

    /// @brief The memory this command keeps for undo beyond a few fields, such
    ///        as copies of map texels. CommandHistory drops its oldest commands
    ///        when the sum passes CommandHistory::MAX_BYTES.
    virtual std::size_t getMemoryBytes() const { return 0; }
};

} // namespace Vestige
