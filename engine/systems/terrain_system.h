// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_system.h
/// @brief Domain system for terrain editing, rendering, and collision.
#pragma once

#include "core/i_system.h"
#include "environment/terrain.h"
#include "renderer/terrain_renderer.h"

#include <string>

namespace Vestige
{

/// @brief Manages heightfield terrain, LOD, splatmap texturing, and rendering.
///
/// Owns the Terrain data and TerrainRenderer. Terrain is global (not an
/// entity component), so this system does not declare owned component types.
/// A frame that finds heights changed publishes TerrainModifiedEvent.
class TerrainSystem : public ISystem
{
public:
    TerrainSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief (Re)creates the default 257x257 rolling field. Start-up uses it, and
    ///        so does a scene replacement that emptied the terrain (3D_E-1067).
    void buildDefaultField();

    /// @brief A scene loaded before the systems started supplies the terrain,
    ///        or has none, so start-up leaves it alone (3D_E-1475).
    void keepLoadedField() { m_keepLoadedField = true; }

    /// @brief What initialize() does to the field: builds the default one,
    ///        unless keepLoadedField() was called.
    void buildStartupField();

    // -- Accessors --
    Terrain& getTerrain() { return m_terrain; }
    const Terrain& getTerrain() const { return m_terrain; }
    TerrainRenderer& getTerrainRenderer() { return m_terrainRenderer; }
    const TerrainRenderer& getTerrainRenderer() const { return m_terrainRenderer; }

private:
    static inline const std::string m_name = "Terrain";
    Terrain m_terrain;
    TerrainRenderer m_terrainRenderer;
    Engine* m_engine = nullptr;
    bool m_keepLoadedField = false;
};

} // namespace Vestige
