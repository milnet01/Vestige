// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file breakable_component.h
/// @brief Component marking entities as destructible with Voronoi fracture.
#pragma once

#include "scene/component.h"
#include "experimental/physics/fracture.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class PhysicsWorld;

/// @brief Component that marks an entity as destructible.
///
/// An impact at or above breakImpulse breaks it: its mesh (given to
/// precomputeFragments) is cut into Voronoi fragments around the impact
/// point. The system that spawns the fragment bodies reads them from
/// getFragments().
class BreakableComponent : public Component
{
public:
    BreakableComponent() = default;
    ~BreakableComponent() override = default;

    void update(float deltaTime) override;
    std::unique_ptr<Component> clone() const override;

    /// @brief Minimum impact impulse required to fracture (N*s).
    float breakImpulse = 50.0f;

    /// @brief Number of Voronoi fragments to generate.
    int fragmentCount = 8;

    /// @brief Seconds before fragment cleanup.
    float fragmentLifetime = 5.0f;

    /// @brief Mass density for fragments (kg/m^3).
    float fragmentMassDensity = 500.0f;

    /// @brief Material name for interior (cut) faces.
    std::string interiorMaterial;

    /// @brief Returns true if this entity has been fractured.
    bool isFractured() const { return m_fractured; }

    /// @brief Breaks the object if the impulse is at least breakImpulse.
    ///
    /// Breaking re-cuts the mesh given to precomputeFragments with seeds
    /// biased toward the impact point (the owner's world transform takes it
    /// into mesh space), keeping the setup fragments if the re-cut fails.
    /// @param impactPoint World-space point of impact.
    /// @param impulse World-space impulse vector.
    /// @return True if this call broke it; false if too weak, already broken,
    ///         or there are no fragments to break into (no mesh, or a refused one).
    bool fracture(const glm::vec3& impactPoint, const glm::vec3& impulse);

    /// @brief Keeps the mesh for fracture() and cuts fragments around its
    /// centre, so fragments exist before any impact. A concave mesh is refused
    /// (logged, no fragments): the fracture cuts convex meshes only.
    /// @param vertices Source mesh vertices (positions only, mesh space).
    /// @param indices Source mesh triangle indices.
    void precomputeFragments(const std::vector<glm::vec3>& vertices,
                             const std::vector<uint32_t>& indices);

    /// @brief Returns true if fragments have been pre-computed.
    bool hasPrecomputedFragments() const { return !m_fragments.empty(); }

    /// @brief Access pre-computed fragments.
    const std::vector<FractureFragment>& getFragments() const { return m_fragments; }

    /// @brief The seed precomputeFragments derived from the mesh (0 before it runs).
    uint32_t getFractureSeed() const { return m_fractureSeed; }

private:
    bool m_fractured = false;
    std::vector<FractureFragment> m_fragments;
    std::vector<glm::vec3> m_sourceVertices;
    std::vector<uint32_t> m_sourceIndices;
    uint32_t m_fractureSeed = 0;
};

} // namespace Vestige
