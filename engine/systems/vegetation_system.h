// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file vegetation_system.h
/// @brief Domain system for foliage, trees, and vegetation rendering.
#pragma once

#include "core/i_system.h"
#include "environment/foliage_manager.h"
#include "environment/scatter_palette.h"
#include "renderer/foliage_renderer.h"
#include "renderer/grass_renderer.h"
#include "renderer/tree_renderer.h"

#include <string>
#include <vector>

namespace Vestige
{

/// @brief Manages vegetation placement, LOD, and rendering.
///
/// Owns FoliageManager, ScatterPalette, FoliageRenderer, GrassRenderer and
/// TreeRenderer.
/// Vegetation is environment-based, not entity components.
class VegetationSystem : public ISystem
{
public:
    VegetationSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief Adds the painted scatter objects to this frame's draw list. The
    ///        models load the first time a scene has any.
    void collectScatter(const glm::vec3& cameraPos, SceneRenderData& renderData);

    // -- Accessors --
    FoliageManager& getFoliageManager() { return m_foliageManager; }
    const FoliageManager& getFoliageManager() const { return m_foliageManager; }
    FoliageRenderer& getFoliageRenderer() { return m_foliageRenderer; }
    const FoliageRenderer& getFoliageRenderer() const { return m_foliageRenderer; }
    GrassRenderer& getGrassRenderer() { return m_grassRenderer; }
    const GrassRenderer& getGrassRenderer() const { return m_grassRenderer; }
    TreeRenderer& getTreeRenderer() { return m_treeRenderer; }
    const TreeRenderer& getTreeRenderer() const { return m_treeRenderer; }

private:
    static inline const std::string m_name = "Vegetation";
    Engine* m_engine = nullptr;
    FoliageManager m_foliageManager;
    ScatterPalette m_scatterPalette;
    std::vector<const FoliageChunk*> m_scatterChunks;  ///< Scratch, reused every frame.
    FoliageRenderer m_foliageRenderer;
    GrassRenderer m_grassRenderer;
    TreeRenderer m_treeRenderer;
};

} // namespace Vestige
