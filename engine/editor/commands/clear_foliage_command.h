// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file clear_foliage_command.h
/// @brief Undoable "Clear All Foliage".
#pragma once

#include "editor/commands/editor_command.h"
#include "environment/foliage_manager.h"

#include <nlohmann/json.hpp>

#include <string>

namespace Vestige
{

/// @brief Removes every foliage, scatter and tree instance. Undo restores
///        them from the snapshot taken when the command was made, so one
///        misclick can be taken back (3D_E-1112).
class ClearFoliageCommand : public EditorCommand
{
public:
    explicit ClearFoliageCommand(FoliageManager& manager)
        : m_manager(manager)
        , m_before(manager.serialize())
    {
    }

    void execute() override { m_manager.clear(); }

    void undo() override { m_manager.deserialize(m_before); }

    std::string getDescription() const override { return "Clear all foliage"; }

private:
    FoliageManager& m_manager;
    nlohmann::json m_before;
};

} // namespace Vestige
