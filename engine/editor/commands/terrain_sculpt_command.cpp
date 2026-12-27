// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_sculpt_command.cpp
/// @brief Undoable commands for terrain heightmap sculpting and splatmap painting.

#include "editor/commands/terrain_sculpt_command.h"

#include "editor/command_history.h"
#include "editor/commands/texel_rect.h"

#include <memory>
#include <utility>

namespace Vestige
{

// ---------------------------------------------------------------------------
// TerrainSculptCommand
// ---------------------------------------------------------------------------

TerrainSculptCommand::TerrainSculptCommand(Terrain& terrain,
                                           int x, int z, int w, int h,
                                           std::vector<float> beforeHeights,
                                           std::vector<float> afterHeights,
                                           bool alreadyApplied,
                                           std::string description)
    : m_terrain(terrain)
    , m_x(x), m_z(z), m_w(w), m_h(h)
    , m_otherHeights(alreadyApplied ? std::move(beforeHeights) : std::move(afterHeights))
    , m_skipFirstApply(alreadyApplied)
    , m_description(std::move(description))
{
}

void TerrainSculptCommand::execute()
{
    if (m_skipFirstApply)
    {
        // The brush wrote and uploaded these heights while stroking; only the
        // quadtree (not rebuilt per frame) is still stale.
        m_skipFirstApply = false;
        m_terrain.buildQuadtree();
        return;
    }
    swapHeights();
}

void TerrainSculptCommand::undo()
{
    swapHeights();
}

std::string TerrainSculptCommand::getDescription() const
{
    return m_description;
}

size_t TerrainSculptCommand::getMemoryBytes() const
{
    return m_otherHeights.size() * sizeof(float);
}

void TerrainSculptCommand::swapHeights()
{
    for (int rz = 0; rz < m_h; ++rz)
    {
        for (int rx = 0; rx < m_w; ++rx)
        {
            float& other = m_otherHeights[static_cast<size_t>(rz * m_w + rx)];
            const float current = m_terrain.getRawHeight(m_x + rx, m_z + rz);
            m_terrain.setRawHeight(m_x + rx, m_z + rz, other);
            other = current;
        }
    }

    // Update GPU textures for the affected region
    m_terrain.updateHeightmapRegion(m_x, m_z, m_w, m_h);
    m_terrain.updateNormalMapRegion(m_x, m_z, m_w, m_h);
    m_terrain.buildQuadtree();
}

// ---------------------------------------------------------------------------
// TerrainPaintCommand
// ---------------------------------------------------------------------------

TerrainPaintCommand::TerrainPaintCommand(Terrain& terrain,
                                         int x, int z, int w, int h,
                                         std::vector<glm::vec4> beforeSplat,
                                         std::vector<glm::vec4> afterSplat,
                                         bool alreadyApplied,
                                         std::string description)
    : m_terrain(terrain)
    , m_x(x), m_z(z), m_w(w), m_h(h)
    , m_otherSplat(alreadyApplied ? std::move(beforeSplat) : std::move(afterSplat))
    , m_skipFirstApply(alreadyApplied)
    , m_description(std::move(description))
{
}

void TerrainPaintCommand::execute()
{
    if (m_skipFirstApply)
    {
        // The brush already wrote and uploaded these weights while stroking.
        m_skipFirstApply = false;
        return;
    }
    swapSplat();
}

void TerrainPaintCommand::undo()
{
    swapSplat();
}

std::string TerrainPaintCommand::getDescription() const
{
    return m_description;
}

size_t TerrainPaintCommand::getMemoryBytes() const
{
    return m_otherSplat.size() * sizeof(glm::vec4);
}

void TerrainPaintCommand::swapSplat()
{
    for (int rz = 0; rz < m_h; ++rz)
    {
        for (int rx = 0; rx < m_w; ++rx)
        {
            glm::vec4& other = m_otherSplat[static_cast<size_t>(rz * m_w + rx)];
            const glm::vec4 current = m_terrain.getSplatWeight(m_x + rx, m_z + rz);
            for (int c = 0; c < 4; ++c)
            {
                m_terrain.setSplatWeight(m_x + rx, m_z + rz, c, other[c]);
            }
            other = current;
        }
    }

    m_terrain.updateSplatmapRegion(m_x, m_z, m_w, m_h);
}

// ---------------------------------------------------------------------------
// Whole-terrain edits
// ---------------------------------------------------------------------------

namespace
{

/// Runs @p edit and records what it changed of @p texels, one of the terrain's
/// own maps, as a Command.
template <typename Command, typename Texel>
bool recordEdit(Terrain& terrain, const std::vector<Texel>& texels, CommandHistory& history,
                const char* description, const std::function<bool()>& edit)
{
    const std::vector<Texel> before = texels;
    const bool isDone = edit();
    const TexelRect rect = changedRect(before, texels, terrain.getWidth());
    if (!rect.isEmpty())
    {
        history.execute(std::make_unique<Command>(
            terrain, rect.x, rect.z, rect.width, rect.depth,
            copyRect(before, terrain.getWidth(), rect), std::vector<Texel>(), true, description));
    }
    return isDone;
}

} // namespace

bool recordHeightEdit(Terrain& terrain, CommandHistory& history, const char* description,
                      const std::function<bool()>& edit)
{
    return recordEdit<TerrainSculptCommand>(terrain, terrain.getHeights(), history, description,
                                            edit);
}

bool recordSplatEdit(Terrain& terrain, CommandHistory& history, const char* description,
                     const std::function<bool()>& edit)
{
    return recordEdit<TerrainPaintCommand>(terrain, terrain.getSplats(), history, description,
                                           edit);
}

} // namespace Vestige
