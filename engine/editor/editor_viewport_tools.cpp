// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file editor_viewport_tools.cpp
/// @brief The part of Editor that runs its brushes and placement tools: which
///        one is on, and what a click in the viewport does with it.
#include "editor/editor.h"
#include "environment/ground_query.h"
#include "environment/terrain.h"
#include "renderer/camera.h"
#include "renderer/renderer.h"

#include <algorithm>

namespace Vestige
{

bool Editor::isToolOn(EditorTool tool) const
{
    switch (tool)
    {
        case EditorTool::NONE:          return false;
        case EditorTool::PLANT_BRUSH:   return m_brushTool.isActive();
        case EditorTool::TERRAIN_BRUSH: return m_terrainBrush.isActive();
        case EditorTool::RULER:         return m_rulerTool.isActive();
        case EditorTool::WALL:          return m_wallTool.isActive();
        case EditorTool::ROOM:          return m_roomTool.isActive();
        case EditorTool::CUTOUT:        return m_cutoutTool.isActive();
        case EditorTool::ROOF:          return m_roofTool.isActive();
        case EditorTool::STAIR:         return m_stairTool.isActive();
        case EditorTool::PATH:          return m_pathTool.showingPanel();
        case EditorTool::TILE_BRUSH:    return m_tilemapPanel.isPainting();
    }
    return false;
}

void Editor::cancelTool(EditorTool tool)
{
    switch (tool)
    {
        case EditorTool::NONE:
            break;
        case EditorTool::PLANT_BRUSH:
            if (m_foliageManager)
            {
                m_brushTool.setEnabled(false, *m_foliageManager, m_commandHistory);
            }
            break;
        case EditorTool::TERRAIN_BRUSH: m_terrainBrush.setEnabled(false); break;
        case EditorTool::RULER:         m_rulerTool.cancel(); break;
        case EditorTool::WALL:          m_wallTool.cancel(); break;
        case EditorTool::ROOM:          m_roomTool.cancel(); break;
        case EditorTool::CUTOUT:        m_cutoutTool.cancel(); break;
        case EditorTool::ROOF:          m_roofTool.cancel(); break;
        case EditorTool::STAIR:         m_stairTool.cancel(); break;
        case EditorTool::PATH:          m_pathTool.cancel(); break;
        case EditorTool::TILE_BRUSH:    m_tilemapPanel.setPainting(false); break;
    }
}

void Editor::keepOneToolOn()
{
    constexpr EditorTool ALL_TOOLS[] = {
        EditorTool::PLANT_BRUSH, EditorTool::TERRAIN_BRUSH, EditorTool::RULER,
        EditorTool::WALL, EditorTool::ROOM, EditorTool::CUTOUT,
        EditorTool::ROOF, EditorTool::STAIR, EditorTool::PATH,
        EditorTool::TILE_BRUSH};

    if (!isToolOn(m_activeTool))
    {
        m_activeTool = EditorTool::NONE;
    }
    const EditorTool previous = m_activeTool;
    for (const EditorTool tool : ALL_TOOLS)
    {
        if (tool != previous && isToolOn(tool))
        {
            m_activeTool = tool;  // Just turned on, by a menu or a panel.
        }
    }
    for (const EditorTool tool : ALL_TOOLS)
    {
        if (tool != m_activeTool && isToolOn(tool))
        {
            cancelTool(tool);
        }
    }
}

bool Editor::cancelPlacementTool()
{
    keepOneToolOn();  // a menu may have turned one on since the last frame
    if (m_activeTool == EditorTool::NONE || m_activeTool == EditorTool::PLANT_BRUSH
        || m_activeTool == EditorTool::TERRAIN_BRUSH)
    {
        return false;
    }
    cancelTool(m_activeTool);
    m_activeTool = EditorTool::NONE;
    return true;
}

bool Editor::isToolWaitingForClick(const Terrain* shownTerrain) const
{
    switch (m_activeTool)
    {
        case EditorTool::NONE:
            return false;
        case EditorTool::PLANT_BRUSH:
        case EditorTool::RULER:
        case EditorTool::WALL:
            return true;
        case EditorTool::TERRAIN_BRUSH:
            return shownTerrain != nullptr;
        // While these show their settings panel, clicks select as usual.
        case EditorTool::ROOM:
            return m_roomTool.getState() == RoomTool::State::WAITING_CORNER;
        case EditorTool::CUTOUT:
            return m_cutoutTool.getState() == CutoutTool::State::SELECT_WALL;
        case EditorTool::ROOF:
            return m_roofTool.getState() == RoofTool::State::PLACING;
        case EditorTool::STAIR:
            return m_stairTool.getState() == StairTool::State::PLACING;
        case EditorTool::PATH:
            return m_pathTool.isActive();
        case EditorTool::TILE_BRUSH:
            return m_tilemapPanel.isReadyToPaint();
    }
    return false;
}

void Editor::setViewportArea(const glm::vec2& min, const glm::vec2& max, bool isHovered)
{
    m_viewportMin = min;
    m_viewportMax = max;
    m_viewportHovered = isHovered;
}

bool Editor::isMouseInViewport() const
{
    // The hover flag also covers the window's title bar, and is last frame's.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    return m_viewportHovered
        && mouse.x >= m_viewportMin.x && mouse.x < m_viewportMax.x
        && mouse.y >= m_viewportMin.y && mouse.y < m_viewportMax.y;
}

glm::ivec2 Editor::screenToFbo(const glm::vec2& screen) const
{
    const glm::vec2 fraction = (screen - m_viewportMin) / (m_viewportMax - m_viewportMin);
    const int x = static_cast<int>(fraction.x * static_cast<float>(m_fboSize.x));
    const int y = static_cast<int>((1.0f - fraction.y) * static_cast<float>(m_fboSize.y));
    return glm::ivec2(std::clamp(x, 0, m_fboSize.x - 1), std::clamp(y, 0, m_fboSize.y - 1));
}

void Editor::processTools(const Camera& camera, Scene* scene, Terrain* shownTerrain,
                          float deltaTime)
{
    m_toolPick = {};
    const glm::vec2 size = m_viewportMax - m_viewportMin;
    if (size.x < 1.0f || size.y < 1.0f)
    {
        return;
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const Ray ray = BrushTool::createRay(camera, (mouse.x - m_viewportMin.x) / size.x,
                                         (mouse.y - m_viewportMin.y) / size.y, size.x / size.y);

    // A stroke dragged off the viewport stays open but changes nothing until
    // the mouse comes back: the user cannot see what it would paint there.
    const bool isHeld = m_viewportMouse.isHeldFor(ViewportMouse::Owner::TOOL);
    if (!isHeld || isMouseInViewport())
    {
        if (m_foliageManager)
        {
            m_brushTool.processInput(ray, isHeld, deltaTime, *m_foliageManager,
                                     m_commandHistory, shownTerrain);
        }
        if (shownTerrain)
        {
            m_terrainBrush.processInput(ray, isHeld, deltaTime, *shownTerrain, m_commandHistory);
        }
        if (scene)
        {
            m_tilemapPanel.processPaint(ray, isHeld, *scene, m_selection, m_commandHistory);
        }
    }

    if (scene && m_resourceManager)
    {
        processPlacementTool(ray, *scene, *m_resourceManager, shownTerrain);
    }
}

void Editor::processPlacementTool(const Ray& ray, Scene& scene, ResourceManager& resources,
                                  const Terrain* shownTerrain)
{
    if (m_activeTool == EditorTool::NONE || m_activeTool == EditorTool::PLANT_BRUSH
        || m_activeTool == EditorTool::TERRAIN_BRUSH || m_activeTool == EditorTool::TILE_BRUSH)
    {
        return;
    }

    GroundHit ground;
    const bool hasGround = groundUnderRay(ray, shownTerrain, ground);
    const bool isClicked = m_viewportMouse.isPressedFor(ViewportMouse::Owner::TOOL);
    const bool isPlaced = isClicked && hasGround;

    switch (m_activeTool)
    {
        case EditorTool::RULER:
            m_rulerTool.queueDebugDraw();
            break;
        case EditorTool::WALL:
            if (hasGround)
            {
                m_wallTool.queueDebugDraw(ground.point);
            }
            if (isPlaced)
            {
                m_wallTool.processClick(ground.point, scene, resources, m_commandHistory,
                                        shownTerrain);
            }
            break;
        case EditorTool::ROOM:
            if (hasGround)
            {
                m_roomTool.queueDebugDraw(ground.point);
            }
            if (isPlaced)
            {
                m_roomTool.processClick(ground.point, scene, resources, m_commandHistory);
            }
            break;
        case EditorTool::ROOF:
            if (isPlaced)
            {
                m_roofTool.processClick(ground.point, scene, resources, m_commandHistory);
            }
            break;
        case EditorTool::STAIR:
            if (isPlaced)
            {
                m_stairTool.processClick(ground.point, scene, resources, m_commandHistory);
            }
            break;
        case EditorTool::PATH:
            if (hasGround)
            {
                m_pathTool.queueDebugDraw(ground.point);
            }
            if (isPlaced)
            {
                m_pathTool.processClick(ground.point);
            }
            if (m_pathTool.finishRequested())
            {
                m_pathTool.finishPath(scene, resources, m_commandHistory, m_foliageManager);
            }
            break;
        case EditorTool::CUTOUT:
        case EditorTool::NONE:
        case EditorTool::PLANT_BRUSH:
        case EditorTool::TERRAIN_BRUSH:
        case EditorTool::TILE_BRUSH:
            break;
    }

    // These two act on what is drawn under the cursor, which is known once
    // this frame is rendered: resolveToolPick() finishes the click.
    if (isClicked && (m_activeTool == EditorTool::RULER || m_activeTool == EditorTool::CUTOUT))
    {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        m_toolPick.isPending = true;
        m_toolPick.pixel = screenToFbo(glm::vec2(mouse.x, mouse.y));
        m_toolPick.hasGround = hasGround;
        m_toolPick.ground = ground.point;
    }
}

void Editor::resolveToolPick(Renderer& renderer, const SceneRenderData& renderData,
                             const Camera& camera, Scene& scene)
{
    if (!m_toolPick.isPending)
    {
        return;
    }
    m_toolPick.isPending = false;
    const glm::ivec2 pixel = m_toolPick.pixel;
    const float aspect = static_cast<float>(m_fboSize.x) / static_cast<float>(m_fboSize.y);

    if (m_activeTool == EditorTool::CUTOUT)
    {
        renderer.renderIdBuffer(renderData, camera, aspect);
        const uint32_t entityId = renderer.pickEntityAt(pixel.x, pixel.y);
        if (entityId != 0)
        {
            m_cutoutTool.selectWall(entityId, scene);
        }
    }
    else if (m_activeTool == EditorTool::RULER)
    {
        const float depth = renderer.readSceneDepthAt(pixel.x, pixel.y);
        if (depth > 0.0f)
        {
            const glm::vec2 centre = (glm::vec2(pixel) + 0.5f) / glm::vec2(m_fboSize);
            m_rulerTool.processClick(BrushTool::pointAtDepth(
                camera, centre.x, 1.0f - centre.y, aspect, depth));
        }
        else if (m_toolPick.hasGround)
        {
            m_rulerTool.processClick(m_toolPick.ground);
        }
    }
}

} // namespace Vestige
