// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mesh_renderer.h
/// @brief Component that makes an entity visible by attaching a mesh and material.
#pragma once

#include "scene/component.h"
#include "renderer/mesh.h"
#include "renderer/material.h"
#include "physics/surface_material.h"
#include "utils/aabb.h"

#include <memory>
#include <string>
#include <utility>

namespace Vestige
{

/// @brief Renders a mesh with a material at the entity's transform.
class MeshRenderer : public Component
{
public:
    MeshRenderer() = default;
    MeshRenderer(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material);

    /// @brief Sets the mesh to render, and the bounds to the mesh's local bounds.
    void setMesh(std::shared_ptr<Mesh> mesh);

    /// @brief Sets the material to use.
    void setMaterial(std::shared_ptr<Material> material);

    /// @brief Notes the saved key of a mesh that could not be loaded, so that
    ///        saving the scene again keeps it (3D_E-1425). Nothing is drawn.
    ///        setMesh() forgets it.
    void setMissingMesh(std::string key) { m_missingMesh = std::move(key); }

    /// @brief The key setMissingMesh() was given; empty when no mesh is missing.
    const std::string& getMissingMesh() const { return m_missingMesh; }

    /// @brief Gets the mesh.
    const std::shared_ptr<Mesh>& getMesh() const;

    /// @brief Gets the material.
    const std::shared_ptr<Material>& getMaterial() const;

    /// @brief Gets the local-space bounding box for collision.
    const AABB& getBounds() const;

    /// @brief Sets the local-space bounding box (used for both collision and frustum culling).
    void setBounds(const AABB& bounds);

    /// @brief Gets the frustum-culling bounds (falls back to collision bounds if not set).
    const AABB& getCullingBounds() const;

    /// @brief Sets separate frustum-culling bounds (independent of collision bounds).
    void setCullingBounds(const AABB& bounds);

    /// @brief Sets whether this mesh casts shadows into shadow maps.
    /// Disable for surfaces that only receive shadows (e.g. ground planes).
    void setCastsShadow(bool casts);

    /// @brief Checks if this mesh casts shadows.
    bool castsShadow() const;

    /// @brief Sets whether this mesh blocks the camera / player (collision).
    /// Turn off for things not worth bumping into at the scene's scale —
    /// lily pads, flowers, ground cover. Which things those are depends on
    /// the scene (a pebble matters to a rat), so it is per object, not a size rule.
    void setBlocksMovement(bool blocks) { m_blocksMovement = blocks; }

    /// @brief Checks if this mesh blocks the camera / player.
    bool blocksMovement() const { return m_blocksMovement; }

    /// @brief Sets what this mesh is made of when walked on or struck. Its
    ///        collider carries it, for footsteps, impact sounds and sound
    ///        occlusion.
    void setSurfaceMaterial(SurfaceMaterial material) { m_surfaceMaterial = material; }

    /// @brief What this mesh is made of when walked on or struck.
    SurfaceMaterial surfaceMaterial() const { return m_surfaceMaterial; }

    /// @brief Switches the mesh off because, in Play, all of it was cut off with
    ///        a limb. A saved scene still holds it switched on.
    void hideCutAway();

    /// @brief True while the mesh is switched off by hideCutAway().
    bool isCutAway() const { return m_isCutAway && !isEnabled(); }

    /// @brief Clones this MeshRenderer (shares Mesh/Material pointers).
    std::unique_ptr<Component> clone() const override;

private:
    std::shared_ptr<Mesh> m_mesh;
    std::string m_missingMesh;
    std::shared_ptr<Material> m_material;
    AABB m_bounds;
    AABB m_cullingBounds;
    bool m_hasCullingBounds = false;
    bool m_castsShadow = true;
    bool m_blocksMovement = true;
    bool m_isCutAway = false;
    SurfaceMaterial m_surfaceMaterial = SurfaceMaterial::Default;
};

} // namespace Vestige
