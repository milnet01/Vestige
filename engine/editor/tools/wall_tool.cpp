// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file wall_tool.cpp
/// @brief WallTool implementation -- interactive two-click wall placement.
#include "editor/tools/wall_tool.h"
#include "editor/commands/create_entity_command.h"
#include "editor/command_history.h"
#include "environment/ground_query.h"
#include "scene/scene.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "resource/resource_manager.h"
#include "renderer/material.h"
#include "renderer/debug_draw.h"
#include "utils/wall_mesh.h"
#include "core/logger.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace Vestige
{

namespace
{

/// How far below the line from @a start to @a end the ground reaches anywhere
/// under a wall of that thickness; 0 when the line lies on or in the ground.
float footingUnderWall(const Terrain& terrain, const glm::vec3& start, const glm::vec3& end,
                       float thickness)
{
    constexpr float SAMPLE_SPACING = 0.1f;  // metres
    constexpr float LEVEL_TOLERANCE = 0.001f;
    constexpr float MARGIN = 0.02f;  // for the ground between two samples

    const glm::vec3 along = end - start;
    const float length = std::hypot(along.x, along.z);
    const glm::vec3 side = glm::vec3(-along.z, 0.0f, along.x) * (thickness * 0.5f / length);
    const int steps = std::max(1, static_cast<int>(std::ceil(length / SAMPLE_SPACING)));
    float deepest = 0.0f;
    for (int i = 0; i <= steps; ++i)
    {
        const glm::vec3 line =
            start + along * (static_cast<float>(i) / static_cast<float>(steps));
        for (const float across : {-1.0f, 0.0f, 1.0f})
        {
            const glm::vec3 foot = line + side * across;
            deepest = std::max(deepest, foot.y - groundHeightAt(&terrain, foot.x, foot.z));
        }
    }
    return deepest > LEVEL_TOLERANCE ? deepest + MARGIN : 0.0f;
}

}  // namespace

void WallTool::activate()
{
    m_state = State::WAITING_START;
    m_startPoint = glm::vec3(0.0f);
    Logger::info("WallTool: activated, click to set start point");
}

void WallTool::cancel()
{
    m_state = State::INACTIVE;
    Logger::info("WallTool: cancelled");
}

bool WallTool::processClick(const glm::vec3& hitPoint, Scene& scene,
                            ResourceManager& resources, CommandHistory& history,
                            const Terrain* terrain)
{
    if (m_state == State::WAITING_START)
    {
        m_startPoint = hitPoint;
        m_state = State::WAITING_END;
        Logger::info("WallTool: start point set, click to set end point");
        return true;
    }
    else if (m_state == State::WAITING_END)
    {
        glm::vec3 endPoint = hitPoint;

        // Calculate wall dimensions from the two click points
        float dx = endPoint.x - m_startPoint.x;
        float dz = endPoint.z - m_startPoint.z;
        float wallWidth = std::sqrt(dx * dx + dz * dz);

        // Avoid degenerate walls
        if (wallWidth < 0.01f)
        {
            Logger::warning("WallTool: wall too short, click a different point");
            return true;
        }

        // The wall mesh runs along local +X. A Y rotation of theta sends +X
        // to (cos theta, 0, -sin theta), so this angle points it from the
        // start click to the end click.
        float angle = glm::degrees(std::atan2(-dz, dx));

        // The mesh's ground line is at y = 0 in the middle of the wall.
        const glm::vec3 midpoint = (m_startPoint + endPoint) * 0.5f;

        // Create the wall entity
        Entity* entity = scene.createEntity("Wall");
        entity->transform.position = midpoint;
        entity->transform.rotation.y = angle;

        // The ground line runs from click to click, so the wall has its height
        // at both ends; the footing closes the gap where the ground is lower.
        MeshRecipe wall;
        wall.generator = MeshRecipe::Generator::WALL;
        wall.width = wallWidth;
        wall.height = height;
        wall.thickness = thickness;
        wall.rise = endPoint.y - m_startPoint.y;
        wall.footing = terrain
            ? footingUnderWall(*terrain, m_startPoint, endPoint, thickness) : 0.0f;
        auto mesh = std::make_shared<Mesh>(buildWallMesh(wall));
        auto material = resources.createMaterial(
            "__editor_mat_" + std::to_string(entity->getId()));
        material->setType(MaterialType::PBR);
        material->setAlbedo(glm::vec3(0.7f));
        material->setMetallic(0.0f);
        material->setRoughness(0.5f);
        entity->addComponent<MeshRenderer>(mesh, material);

        // Register with undo system
        auto cmd = std::make_unique<CreateEntityCommand>(scene, entity->getId());
        history.execute(std::move(cmd));

        Logger::info("WallTool: placed wall (" + std::to_string(wallWidth)
                     + "m x " + std::to_string(height) + "m)");

        // Stay active for the next wall, using the end point as the new start
        m_startPoint = endPoint;
        m_state = State::WAITING_END;
        return true;
    }

    return false;
}

void WallTool::queueDebugDraw(const glm::vec3& currentHit) const
{
    if (m_state != State::WAITING_END)
    {
        return;
    }

    glm::vec3 color(0.0f, 1.0f, 1.0f); // Cyan preview line

    // The wall's ground line runs from click to click, as processClick builds it.
    DebugDraw::line(m_startPoint, currentHit, color);

    // Draw markers at the start point
    float markerSize = 0.15f;
    DebugDraw::line(m_startPoint - glm::vec3(markerSize, 0.0f, 0.0f),
                    m_startPoint + glm::vec3(markerSize, 0.0f, 0.0f), color);
    DebugDraw::line(m_startPoint - glm::vec3(0.0f, markerSize, 0.0f),
                    m_startPoint + glm::vec3(0.0f, markerSize, 0.0f), color);
    DebugDraw::line(m_startPoint - glm::vec3(0.0f, 0.0f, markerSize),
                    m_startPoint + glm::vec3(0.0f, 0.0f, markerSize), color);

    // Draw a rectangle preview showing wall height at the current position
    glm::vec3 topStart = m_startPoint + glm::vec3(0.0f, height, 0.0f);
    glm::vec3 topEnd = currentHit + glm::vec3(0.0f, height, 0.0f);
    DebugDraw::line(topStart, topEnd, color);
    DebugDraw::line(m_startPoint, topStart, color);
    DebugDraw::line(currentHit, topEnd, color);
}

} // namespace Vestige
