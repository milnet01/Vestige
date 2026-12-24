// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file density_paint_command.h
/// @brief Undoable density-map brush stroke (before and after copies of the changed rectangle).
#pragma once

#include "editor/commands/editor_command.h"
#include "environment/density_map.h"

#include <algorithm>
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

        int maxX = -1;
        int maxZ = -1;
        m_minX = m_mapWidth;
        m_minZ = m_mapHeight;
        for (int z = 0; z < m_mapHeight; ++z)
        {
            for (int x = 0; x < m_mapWidth; ++x)
            {
                if (before[indexOf(x, z)] != after[indexOf(x, z)])
                {
                    m_minX = std::min(m_minX, x);
                    maxX = std::max(maxX, x);
                    m_minZ = std::min(m_minZ, z);
                    maxZ = z;
                }
            }
        }
        if (maxX < 0)
        {
            return;  // nothing changed
        }

        m_rectWidth = maxX - m_minX + 1;
        for (int z = m_minZ; z <= maxZ; ++z)
        {
            const auto first = static_cast<std::ptrdiff_t>(indexOf(m_minX, z));
            m_before.insert(m_before.end(), before.begin() + first,
                            before.begin() + first + m_rectWidth);
            m_after.insert(m_after.end(), after.begin() + first,
                           after.begin() + first + m_rectWidth);
        }
    }

    /// Re-applies the stroke. The first call (CommandHistory::execute) writes
    /// the same texels the stroke already wrote, so it changes nothing.
    void execute() override { apply(m_after); }

    void undo() override { apply(m_before); }

    std::string getDescription() const override { return "Paint density"; }

    /// @brief How many texels this command keeps, over both copies.
    size_t getStoredTexelCount() const { return m_before.size() + m_after.size(); }

private:
    size_t indexOf(int x, int z) const
    {
        return static_cast<size_t>(z) * static_cast<size_t>(m_mapWidth) + static_cast<size_t>(x);
    }

    void apply(const std::vector<float>& texels)
    {
        if (m_map.getWidth() != m_mapWidth || m_map.getHeight() != m_mapHeight)
        {
            return;  // the map was re-initialised since the stroke
        }
        for (size_t i = 0; i < texels.size(); ++i)
        {
            const int column = static_cast<int>(i % static_cast<size_t>(m_rectWidth));
            const int row = static_cast<int>(i / static_cast<size_t>(m_rectWidth));
            m_map.setTexel(m_minX + column, m_minZ + row, texels[i]);
        }
    }

    DensityMap& m_map;
    int m_mapWidth;
    int m_mapHeight;
    int m_minX = 0;       ///< The changed rectangle's first column.
    int m_minZ = 0;       ///< The changed rectangle's first row.
    int m_rectWidth = 0;  ///< The changed rectangle's width in texels.
    std::vector<float> m_before;  ///< The rectangle before the stroke, row-major.
    std::vector<float> m_after;   ///< The rectangle after the stroke, row-major.
};

} // namespace Vestige
