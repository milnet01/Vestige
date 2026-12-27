// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file density_paint_command.h
/// @brief Undoable density-map brush stroke (before and after copies of the changed rectangle).
#pragma once

#include "editor/commands/editor_command.h"
#include "editor/commands/texel_rect.h"
#include "environment/density_map.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief One density-brush stroke, undone by restoring the map's texels.
///
/// Keeps only the smallest rectangle that holds every changed texel, so a
/// small stroke on a large map costs little undo memory.
class DensityPaintCommand : public EditorCommand
{
public:
    /// @param map The map the stroke painted (must outlive this command).
    /// @param before Texels before the stroke, row-major (DensityMap::snapshot).
    /// @param after Texels after the stroke, same layout.
    DensityPaintCommand(DensityMap& map, const std::vector<float>& before,
                        const std::vector<float>& after)
        : m_map(map)
        , m_mapWidth(map.getWidth())
        , m_mapHeight(map.getHeight())
    {
        const size_t texels = static_cast<size_t>(m_mapWidth) * static_cast<size_t>(m_mapHeight);
        if (before.size() != texels || after.size() != texels)
        {
            return;  // the map was re-initialised during the stroke
        }

        m_rect = changedRect(before, after, m_mapWidth);
        m_before = copyRect(before, m_mapWidth, m_rect);
        m_after = copyRect(after, m_mapWidth, m_rect);
    }

    /// Re-applies the stroke. The first call (CommandHistory::execute) writes
    /// the same texels the stroke already wrote, so it changes nothing.
    void execute() override { apply(m_after); }

    void undo() override { apply(m_before); }

    std::string getDescription() const override { return "Paint density"; }

    size_t getMemoryBytes() const override { return getStoredTexelCount() * sizeof(float); }

    /// @brief How many texels this command keeps, over both copies.
    size_t getStoredTexelCount() const { return m_before.size() + m_after.size(); }

private:
    void apply(const std::vector<float>& texels)
    {
        if (m_map.getWidth() != m_mapWidth || m_map.getHeight() != m_mapHeight)
        {
            return;  // the map was re-initialised since the stroke
        }
        for (size_t i = 0; i < texels.size(); ++i)
        {
            const int column = static_cast<int>(i % static_cast<size_t>(m_rect.width));
            const int row = static_cast<int>(i / static_cast<size_t>(m_rect.width));
            m_map.setTexel(m_rect.x + column, m_rect.z + row, texels[i]);
        }
    }

    DensityMap& m_map;
    int m_mapWidth;
    int m_mapHeight;
    TexelRect m_rect;              ///< What the stroke changed.
    std::vector<float> m_before;  ///< The rectangle before the stroke, row-major.
    std::vector<float> m_after;   ///< The rectangle after the stroke, row-major.
};

} // namespace Vestige
