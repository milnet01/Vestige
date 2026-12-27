// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_sculpt_command.h
/// @brief Undoable changes to a terrain's heights and splatmap.
#pragma once

#include "editor/commands/editor_command.h"
#include "environment/terrain.h"

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Vestige
{

class CommandHistory;

/// @brief One change to a rectangular region of the heightmap.
///
/// Keeps one copy of the region: the heights the terrain does not have now. Undo
/// and redo each swap that copy with the terrain's, so a step costs 4 bytes per
/// texel. Both also update normals and the CDLOD quadtree for the region.
class TerrainSculptCommand : public EditorCommand
{
public:
    /// @brief Constructs a sculpt command with before/after height data.
    /// @param terrain Terrain to modify (must outlive this command).
    /// @param x Region origin X (texel).
    /// @param z Region origin Z (texel).
    /// @param w Region width (texels).
    /// @param h Region height (texels).
    /// @param beforeHeights Height data before the change. Read only when
    ///        @p alreadyApplied; otherwise the terrain still holds it.
    /// @param afterHeights Height data after the change. Read only when not
    ///        @p alreadyApplied; otherwise the terrain already holds it.
    /// @param alreadyApplied True when the brush already wrote the "after"
    ///        heights and uploaded them while stroking; the first execute()
    ///        then only rebuilds the quadtree (3D_E-1270).
    /// @param description The step's name in the History panel.
    TerrainSculptCommand(Terrain& terrain,
                         int x, int z, int w, int h,
                         std::vector<float> beforeHeights,
                         std::vector<float> afterHeights,
                         bool alreadyApplied = false,
                         std::string description = "Sculpt Terrain");

    void execute() override;
    void undo() override;
    std::string getDescription() const override;
    size_t getMemoryBytes() const override;

private:
    /// Swaps m_otherHeights with the terrain's.
    void swapHeights();

    Terrain& m_terrain;
    int m_x, m_z, m_w, m_h;
    std::vector<float> m_otherHeights;
    bool m_skipFirstApply = false;
    std::string m_description;
};

/// @brief One change to a rectangular region of the splatmap. As
///        TerrainSculptCommand, for 16 bytes per texel.
class TerrainPaintCommand : public EditorCommand
{
public:
    TerrainPaintCommand(Terrain& terrain,
                        int x, int z, int w, int h,
                        std::vector<glm::vec4> beforeSplat,
                        std::vector<glm::vec4> afterSplat,
                        bool alreadyApplied = false,
                        std::string description = "Paint Terrain");

    void execute() override;
    void undo() override;
    std::string getDescription() const override;
    size_t getMemoryBytes() const override;

private:
    /// Swaps m_otherSplat with the terrain's.
    void swapSplat();

    Terrain& m_terrain;
    int m_x, m_z, m_w, m_h;
    std::vector<glm::vec4> m_otherSplat;
    bool m_skipFirstApply = false;
    std::string m_description;
};

/// @brief Runs an edit that may write any of the terrain's heights and records
///        what it changed as one undo step; nothing when it changed nothing.
/// @param description The step's name in the History panel.
/// @param edit Changes the terrain; false when it failed.
/// @return What @p edit returned.
bool recordHeightEdit(Terrain& terrain, CommandHistory& history, const char* description,
                      const std::function<bool()>& edit);

/// @brief As recordHeightEdit(), for the splatmap.
bool recordSplatEdit(Terrain& terrain, CommandHistory& history, const char* description,
                     const std::function<bool()>& edit);

} // namespace Vestige
