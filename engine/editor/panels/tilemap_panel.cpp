// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tilemap_panel.cpp
/// @brief TilemapPanel implementation.
#include "editor/panels/tilemap_panel.h"

#include "editor/command_history.h"
#include "editor/commands/component_property_command.h"
#include "editor/dialog_layout.h"
#include "editor/panels/edit_tracker.h"
#include "editor/selection.h"
#include "editor/tools/brush_tool.h"
#include "renderer/debug_draw.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/tilemap_component.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

namespace Vestige
{

namespace
{

TilemapComponent* findTilemap(Scene& scene, std::uint32_t entityId)
{
    Entity* entity = scene.findEntityById(entityId);
    return entity ? entity->getComponent<TilemapComponent>() : nullptr;
}

/// Adds an empty 16 x 16 layer above the others, as one undo step.
void addLayer(Scene& scene, std::uint32_t entityId, std::size_t layerCount,
              CommandHistory* history)
{
    const auto apply = [&scene, entityId, layerCount](const bool& isAdded)
    {
        TilemapComponent* tilemap = findTilemap(scene, entityId);
        if (tilemap && isAdded)
        {
            tilemap->addLayer("Layer", 16, 16);
        }
        else if (tilemap && tilemap->layers.size() > layerCount)
        {
            tilemap->layers.pop_back();
        }
    };
    if (history)
    {
        history->execute(std::make_unique<ComponentPropertyCommand<bool>>(
            false, true, "Add tilemap layer", apply));
    }
    else
    {
        apply(true);
    }
}

/// Outlines the cells from (col, row), @a cols wide and @a rows high.
void outlineCells(const glm::vec3& origin, float tileSize, int col, int row, int cols, int rows,
                  const glm::vec3& color)
{
    const glm::vec3 low = origin + tileSize * glm::vec3(col, row, 0.0f);
    const glm::vec3 right = tileSize * glm::vec3(cols, 0.0f, 0.0f);
    const glm::vec3 up = tileSize * glm::vec3(0.0f, rows, 0.0f);
    DebugDraw::line(low, low + right, color);
    DebugDraw::line(low + right, low + right + up, color);
    DebugDraw::line(low + right + up, low + up, color);
    DebugDraw::line(low + up, low, color);
}

/// The cell of a tilemap under a ray, which may lie outside its layers. Empty
/// when the ray never meets the map, which stands in the XY plane.
std::optional<glm::ivec2> cellUnderRay(const Ray& ray, const glm::vec3& origin, float tileSize)
{
    if (!(tileSize > 0.0f) || std::abs(ray.direction.z) < 1e-6f)
    {
        return std::nullopt;
    }
    const float distance = (origin.z - ray.origin.z) / ray.direction.z;
    if (distance < 0.0f)
    {
        return std::nullopt;
    }
    const glm::vec2 cell =
        glm::floor(glm::vec2(ray.origin + distance * ray.direction - origin) / tileSize);
    // Far beyond any layer, and still safe to turn into whole numbers.
    const glm::vec2 limit(2.0f * TilemapPanel::MAX_LAYER_DIMENSION);
    return glm::ivec2(glm::clamp(cell, -limit, limit));
}

} // namespace

int TilemapPanel::clampLayerDimension(int cells)
{
    return std::clamp(cells, 0, MAX_LAYER_DIMENSION);
}

bool TilemapPanel::paintCell(TilemapComponent& tilemap, int col, int row)
{
    if (m_activeLayer >= tilemap.layers.size())
    {
        return false;
    }
    tilemap.layers[m_activeLayer].set(col, row, m_activeTileId);
    return true;
}

bool TilemapPanel::eraseCell(TilemapComponent& tilemap, int col, int row)
{
    if (m_activeLayer >= tilemap.layers.size())
    {
        return false;
    }
    tilemap.layers[m_activeLayer].set(col, row, 0);
    return true;
}

void TilemapPanel::paintInStroke(TilemapLayer& layer, int col, int row)
{
    if (col < 0 || row < 0 || col >= layer.width || row >= layer.height
        || layer.get(col, row) == m_activeTileId)
    {
        return;
    }
    m_stroke->before.push_back({col, row, layer.get(col, row)});
    m_stroke->after.push_back({col, row, m_activeTileId});
    layer.set(col, row, m_activeTileId);
}

void TilemapPanel::endStroke(Scene& scene, CommandHistory& history)
{
    Stroke stroke = std::move(*m_stroke);
    m_stroke.reset();
    if (stroke.scene != &scene || stroke.after.empty())
    {
        return;
    }
    // The tile may have been changed from the keyboard in mid-stroke, so a cell
    // can be listed twice; undo must then end on the oldest.
    std::reverse(stroke.before.begin(), stroke.before.end());
    history.execute(std::make_unique<ComponentPropertyCommand<std::vector<Cell>>>(
        std::move(stroke.before), std::move(stroke.after), "Paint tiles",
        [&scene, entityId = stroke.entityId, index = stroke.layerIndex](
            const std::vector<Cell>& cells)
        {
            TilemapComponent* target = findTilemap(scene, entityId);
            if (!target || index >= target->layers.size())
            {
                return;
            }
            for (const Cell& cell : cells)
            {
                target->layers[index].set(cell.col, cell.row, cell.tile);
            }
        }));
}

void TilemapPanel::processPaint(const Ray& ray, bool isHeld, Scene& scene,
                                const Selection& selection, CommandHistory& history)
{
    const std::uint32_t entityId = selection.getPrimaryId();
    TilemapComponent* tilemap = isReadyToPaint() ? findTilemap(scene, entityId) : nullptr;
    const bool canPaint = tilemap && m_activeLayer < tilemap->layers.size();
    if (m_stroke
        && (!isHeld || !canPaint || m_stroke->scene != &scene || m_stroke->entityId != entityId
            || m_stroke->layerIndex != m_activeLayer))
    {
        endStroke(scene, history);
    }
    if (!canPaint)
    {
        return;
    }

    TilemapLayer& layer = tilemap->layers[m_activeLayer];
    const glm::vec3 origin = scene.findEntityById(entityId)->getWorldPosition();
    const float tileSize = tilemap->tileWorldSize;
    outlineCells(origin, tileSize, 0, 0, layer.width, layer.height, glm::vec3(0.0f, 1.0f, 1.0f));
    const auto cell = cellUnderRay(ray, origin, tileSize);
    if (!cell)
    {
        return;
    }
    outlineCells(origin, tileSize, cell->x, cell->y, 1, 1, glm::vec3(1.0f, 1.0f, 0.0f));
    if (!isHeld)
    {
        return;
    }

    if (!m_stroke)
    {
        m_stroke = Stroke{&scene, entityId, m_activeLayer, cell->x, cell->y, {}, {}};
    }
    // A fast drag jumps over cells between two frames: fill the line between.
    const int fromCol = m_stroke->lastCol;
    const int fromRow = m_stroke->lastRow;
    const int steps = std::max(std::abs(cell->x - fromCol), std::abs(cell->y - fromRow));
    for (int i = 0; i <= steps; ++i)
    {
        const float t = steps > 0 ? static_cast<float>(i) / static_cast<float>(steps) : 1.0f;
        const glm::ivec2 at(glm::round(glm::mix(glm::vec2(fromCol, fromRow), glm::vec2(*cell), t)));
        paintInStroke(layer, at.x, at.y);
    }
    m_stroke->lastCol = cell->x;
    m_stroke->lastRow = cell->y;
}

bool TilemapPanel::drawLayerSize(const Scene& scene, TilemapComponent& tilemap,
                                 std::uint32_t entityId)
{
    TilemapLayer& layer = tilemap.layers[m_activeLayer];
    int width = layer.width;
    int height = layer.height;
    ImGui::Separator();
    ImGui::Text("Active: %s  (%d × %d)", layer.name.c_str(), width, height);
    EditTracker tracker;
    tracker.track(ImGui::InputInt("Width", &width));
    tracker.track(ImGui::InputInt("Height", &height));
    if (tracker.changed)
    {
        if (!m_resizeStart)
        {
            m_resizeStart = ResizeStart{&scene, entityId, m_activeLayer, layer};
        }
        // Always from the layer as it was: a button held too long shrinks it,
        // and growing it again must bring the tiles back.
        TilemapLayer resized = m_resizeStart->layer;
        resized.resize(clampLayerDimension(width), clampLayerDimension(height));
        layer = std::move(resized);
    }
    return tracker.anyActive;
}

void TilemapPanel::recordResize(Scene& scene, CommandHistory* history)
{
    const ResizeStart start = std::move(*m_resizeStart);
    m_resizeStart.reset();
    const TilemapComponent* tilemap = findTilemap(scene, start.entityId);
    if (!history || !tilemap || start.layerIndex >= tilemap->layers.size())
    {
        return;
    }
    const TilemapLayer& now = tilemap->layers[start.layerIndex];
    if (now.width == start.layer.width && now.height == start.layer.height)
    {
        return;
    }
    history->execute(std::make_unique<ComponentPropertyCommand<TilemapLayer>>(
        start.layer, now, "Resize tilemap layer",
        [&scene, entityId = start.entityId, index = start.layerIndex](const TilemapLayer& layer)
        {
            TilemapComponent* target = findTilemap(scene, entityId);
            if (target && index < target->layers.size())
            {
                target->layers[index] = layer;
            }
        }));
}

void TilemapPanel::draw(Scene* scene, Selection* selection, CommandHistory* history)
{
    m_hasLayerToPaint = false;
    if (!m_visible)
    {
        m_isPainting = false;
        return;
    }
    if (!beginPanel("Tilemap", &m_visible))
    {
        ImGui::End();
        return;
    }

    const std::uint32_t selectedId = selection ? selection->getPrimaryId() : 0;
    const std::uint32_t entityId = scene ? m_heldField.entityToDraw(*scene, selectedId) : 0;
    TilemapComponent* tilemap = scene ? findTilemap(*scene, entityId) : nullptr;
    if (m_resizeStart && (m_resizeStart->scene != scene || m_resizeStart->entityId != entityId))
    {
        m_resizeStart.reset();  // the panel was not drawn when that edit ended
    }

    if (!tilemap)
    {
        ImGui::TextDisabled("Select an entity with a TilemapComponent.");
        ImGui::End();
        return;
    }

    // --- Layer list ---
    ImGui::Text("Layers (%zu)", tilemap->layers.size());
    for (std::size_t i = 0; i < tilemap->layers.size(); ++i)
    {
        // The id comes from the index, so long names cannot truncate it away.
        ImGui::PushID(static_cast<int>(i));
        const bool selected = (i == m_activeLayer);
        if (ImGui::Selectable(tilemap->layers[i].name.c_str(), selected))
        {
            m_activeLayer = i;
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Add Layer"))
    {
        addLayer(*scene, entityId, tilemap->layers.size(), history);
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Adds a new 16×16 layer. Resize via the "
                          "knobs below.");
    }

    // --- Active layer resize ---
    const bool isSizeHeld = m_activeLayer < tilemap->layers.size()
                            && drawLayerSize(*scene, *tilemap, entityId);
    if (m_resizeStart && !isSizeHeld)
    {
        recordResize(*scene, history);
    }

    // --- Tile palette ---
    ImGui::Separator();
    ImGui::Text("Tile palette");
    if (ImGui::Selectable("Erase", m_activeTileId == kEmptyTile))
    {
        m_activeTileId = kEmptyTile;
    }
    for (std::size_t i = 1; i < tilemap->tileDefs.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        const std::string label = std::to_string(i) + ": "
            + tilemap->tileDefs[i].atlasFrameName;
        const bool selected = (m_activeTileId == static_cast<std::uint16_t>(i));
        if (ImGui::Selectable(label.c_str(), selected))
        {
            m_activeTileId = static_cast<std::uint16_t>(i);
        }
        ImGui::PopID();
    }

    m_heldField.endEntity(entityId);

    // --- Brush ---
    ImGui::Separator();
    m_hasLayerToPaint = m_activeLayer < tilemap->layers.size();
    ImGui::BeginDisabled(!m_hasLayerToPaint);
    ImGui::Checkbox("Paint in the viewport", &m_isPainting);
    ImGui::EndDisabled();
    if (!m_hasLayerToPaint)
    {
        ImGui::TextDisabled("Add a layer and pick it above to paint.");
    }
    else if (m_isPainting)
    {
        ImGui::TextWrapped("Click or drag inside the blue outline to paint the chosen tile. "
                           "Esc stops painting.");
    }

    ImGui::End();
}

} // namespace Vestige
