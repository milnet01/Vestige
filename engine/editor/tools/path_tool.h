// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file path_tool.h
/// @brief Interactive spline-based path/road creation tool.
#pragma once

#include "utils/catmull_rom_spline.h"

#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class Scene;
class ResourceManager;
class CommandHistory;
class EditorCommand;
class FoliageManager;

/// @brief Path presets for quick road/path creation.
enum class PathPreset
{
    NARROW_FOOTPATH,    ///< 1.0m wide, gravel
    WIDE_ROAD,          ///< 4.0m wide, stone
    STONE_WALKWAY       ///< 2.0m wide, stone pavers
};

/// @brief Create paths by clicking waypoints. Generates a spline mesh.
class PathTool
{
public:
    enum class State
    {
        INACTIVE,
        PLACING_POINTS,
        FINISHED
    };

    PathTool() = default;

    void activate();
    void cancel();
    bool processClick(const glm::vec3& hitPoint);

    /// @brief Builds the path from the placed waypoints, as one undo step.
    /// @param foliage When not null and clearPlants is on, the grass, scatter
    ///        and trees under the path are removed and the density map is set to
    ///        "no plants" there; undoing the path brings them back.
    /// @return False when fewer than two waypoints are placed.
    bool finishPath(Scene& scene, ResourceManager& resources, CommandHistory& history,
                    FoliageManager* foliage = nullptr);

    /// @brief Brings width and samples into their ranges; building the path
    ///        does this first (3D_E-1114).
    void clampParameters();
    void queueDebugDraw(const glm::vec3& currentHit) const;
    void drawConfigPanel();

    State getState() const { return m_state; }
    bool isActive() const { return m_state == State::PLACING_POINTS; }
    bool showingPanel() const { return m_state != State::INACTIVE; }
    bool finishRequested() const { return m_state == State::FINISHED; }
    size_t getPointCount() const { return m_spline.getPointCount(); }

    // Parameters
    float pathWidth = 2.0f;
    int samplesPerSegment = 10;
    PathPreset preset = PathPreset::STONE_WALKWAY;
    bool clearPlants = true;     ///< Remove the plants the finished path covers.
    float clearMargin = 0.5f;    ///< How far past the path's edge plants are removed (meters).

private:
    void applyPreset(PathPreset p);
    void generatePathMesh(Scene& scene, ResourceManager& resources,
                          CommandHistory& history, FoliageManager* foliage);

    /// Clears the plants under the path and adds the undo commands for it.
    void clearPlantsUnderPath(FoliageManager& foliage,
                              std::vector<std::unique_ptr<EditorCommand>>& commands) const;

    State m_state = State::INACTIVE;
    CatmullRomSpline m_spline;
};

} // namespace Vestige
