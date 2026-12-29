// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tilemap_panel.h
/// @brief TilemapPanel — editor UI for painting tiles and managing
/// layers on the selected TilemapComponent (Phase 9F-6).
///
/// Phase-9F-6 scope:
///   - layer list (pick active layer, add/remove)
///   - tile palette (pick active tile id from tileDefs, or Erase)
///   - viewport paint: with "Paint in the viewport" on, a click or a drag
///     sets the cells under the cursor; one stroke is one undo step
///   - simple resize knob for the active layer
/// Auto-tiling and multi-tile brushes are Phase 18 polish.
#pragma once

#include "editor/panels/held_field.h"
#include "scene/tilemap_component.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace Vestige
{

class CommandHistory;
struct Ray;
class Scene;
class Selection;

class TilemapPanel
{
public:
    TilemapPanel() = default;

    void toggleVisible() { m_visible = !m_visible; }
    bool isVisible() const { return m_visible; }
    void setVisible(bool v) { m_visible = v; }

    /// @brief Draws the panel. Every argument may be null.
    /// @param history Each edit of the layers is an undo step in it; null
    ///        records nothing.
    void draw(Scene* scene, Selection* selection, CommandHistory* history = nullptr);

    // Test accessors — let tests drive the panel state without ImGui.
    std::size_t getActiveLayer() const { return m_activeLayer; }
    void setActiveLayer(std::size_t i) { m_activeLayer = i; }
    std::uint16_t getActiveTileId() const { return m_activeTileId; }
    void setActiveTileId(std::uint16_t id) { m_activeTileId = id; }

    /// @brief Paints a single cell on the bound tilemap's active layer.
    /// Safe to call with no selection — returns false.
    bool paintCell(TilemapComponent& tilemap, int col, int row);

    /// @brief Erases a single cell on the active layer.
    bool eraseCell(TilemapComponent& tilemap, int col, int row);

    /// @brief Whether the brush is on. Closing the panel turns it off.
    bool isPainting() const { return m_visible && m_isPainting; }
    void setPainting(bool isOn) { m_isPainting = isOn; }

    /// @brief Whether a click in the viewport paints: the brush is on, and the
    ///        selected entity has a tilemap with a layer to paint.
    bool isReadyToPaint() const { return isPainting() && m_hasLayerToPaint; }

    /// @brief Runs the brush for one frame, and outlines the layer and the cell
    ///        under the cursor.
    /// @param ray From the camera through the mouse cursor.
    /// @param isHeld Whether the mouse button is down for the tool. Letting go
    ///        ends the stroke, which becomes one undo step.
    void processPaint(const Ray& ray, bool isHeld, Scene& scene, const Selection& selection,
                      CommandHistory& history);

    /// Largest width or height the panel's resize fields accept. Bigger
    /// layers are one allocation of width x height cells and can stall
    /// or exhaust memory.
    static constexpr int MAX_LAYER_DIMENSION = 4096;

    /// @brief A typed layer width or height, clamped to [0, MAX_LAYER_DIMENSION].
    static int clampLayerDimension(int cells);

private:
    /// @brief Draws the active layer's size fields and applies what they give.
    /// @return True while one of them is in use.
    bool drawLayerSize(const Scene& scene, TilemapComponent& tilemap, std::uint32_t entityId);

    /// @brief Ends the edit of a layer's size, as one undo step.
    void recordResize(Scene& scene, CommandHistory* history);

    /// A layer as it was before the size edit in progress.
    struct ResizeStart
    {
        const Scene* scene = nullptr;  ///< Only compared, never used.
        std::uint32_t entityId = 0;
        std::size_t layerIndex = 0;
        TilemapLayer layer;
    };

    /// One cell and what is in it.
    struct Cell
    {
        int col = 0;
        int row = 0;
        TileId tile = kEmptyTile;
    };

    /// The cells painted since the mouse button went down.
    struct Stroke
    {
        const Scene* scene = nullptr;  ///< Only compared, never used.
        std::uint32_t entityId = 0;
        std::size_t layerIndex = 0;
        int lastCol = 0;
        int lastRow = 0;
        std::vector<Cell> before;  ///< What each painted cell held.
        std::vector<Cell> after;   ///< The same cells now.
    };

    /// @brief Paints one cell with the active tile and notes it in the stroke.
    void paintInStroke(TilemapLayer& layer, int col, int row);

    /// @brief Ends the stroke, as one undo step if it changed anything.
    void endStroke(Scene& scene, CommandHistory& history);

    std::optional<Stroke> m_stroke;
    bool m_isPainting = false;
    bool m_hasLayerToPaint = false;  ///< As the panel was last drawn.
    std::optional<ResizeStart> m_resizeStart;
    HeldField m_heldField;
    bool m_visible = false;
    std::size_t m_activeLayer = 0;
    std::uint16_t m_activeTileId = 1;
};

} // namespace Vestige
