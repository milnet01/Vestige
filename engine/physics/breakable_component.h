// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file breakable_component.h
/// @brief Component that lets an object shatter when it is hit hard enough.
#pragma once

#include "physics/fracture_pieces.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace Vestige
{

class JobSystem;
class Material;
class Mesh;

/// @brief A piece ready to spawn: its meshes are on the GPU.
struct BreakablePiece
{
    std::shared_ptr<Mesh> outer;    ///< Null when the piece is all cut faces of another material.
    std::shared_ptr<Mesh> inside;   ///< The cut faces, when they have their own material.
    std::vector<glm::vec3> hull;    ///< Corners, relative to the centroid.
    glm::vec3 centroid{0.0f};       ///< In the object's unrotated space, metres.
    float volume = 0.0f;            ///< Cubic metres.
};

/// @brief Marks an entity as breakable.
///
/// The entity needs a convex mesh and a RigidBody. DestructionSystem keeps its
/// pieces cut ahead of time (on a worker thread), so that breaking costs only
/// the spawning, and shatters it on a hit of breakImpulse or more. A hit before
/// they are ready is ignored.
class BreakableComponent : public Component
{
public:
    BreakableComponent();
    ~BreakableComponent() override;

    std::unique_ptr<Component> clone() const override;

    static constexpr int MIN_PIECES = 2;
    static constexpr int MAX_PIECES = 32;
    static constexpr float MAX_BREAK_IMPULSE = 1.0e6f;
    static constexpr float MIN_LIFETIME = 0.1f;
    static constexpr float MAX_LIFETIME = 600.0f;
    static constexpr float MIN_DENSITY = 1.0f;
    static constexpr float MAX_DENSITY = 30000.0f;

    /// @brief The weakest hit that breaks it (N*s: mass times speed). Its own
    ///        weight, resting, is no hit.
    float breakImpulse = 50.0f;

    /// @brief Pieces to cut it into. A few less can come out.
    int fragmentCount = 8;

    /// @brief Seconds before the pieces are removed.
    float fragmentLifetime = 5.0f;

    /// @brief Weight of the pieces (kg per cubic metre) of an object whose
    ///        body is not dynamic. A dynamic object's pieces share its mass.
    float fragmentMassDensity = 500.0f;

    /// @brief Material of the cut faces; null uses the object's own.
    std::shared_ptr<Material> insideMaterial;

    /// @brief True when a hit of this size breaks it. False for NaN.
    bool breaksUnder(float impulse) const { return impulse >= breakImpulse; }

    /// @brief True once it has shattered.
    bool isFractured() const { return m_fractured; }

    /// @brief Whether the pieces are ready, or why there are none.
    FractureStatus getStatus() const { return m_status; }

    /// @brief The pieces, when the status is Ready.
    const std::vector<BreakablePiece>& getPieces() const { return m_pieces; }

    /// @brief Keeps the pieces in step with the owner's mesh, its size and the
    ///        settings here. Call once per frame, on the GL thread. A change
    ///        reads the mesh back from the GPU and starts a cut on @p jobs; a
    ///        finished cut is uploaded. Both wait for a call with @p mayUseGpu.
    ///        With nothing changed it costs a comparison.
    /// @return True when it used the GPU.
    bool updatePieces(JobSystem& jobs, bool mayUseGpu);

    /// @brief Marks it broken and hands the pieces over.
    std::vector<BreakablePiece> shatter();

    /// @brief How many of these components exist, in any scene.
    static int liveCount() { return s_liveCount.load(std::memory_order_relaxed); }

private:
    /// What the pieces depend on.
    struct Recipe
    {
        std::uint64_t meshContentId = 0;  ///< 0 = no mesh.
        glm::mat3 linear = glm::mat3(1.0f);
        int pieceCount = 0;
        bool separateInside = false;

        bool matches(const Recipe& other) const;
    };

    /// A cut on a worker. The worker shares it, so this component may go
    /// away first.
    struct Cut
    {
        std::atomic<bool> done{false};
        FracturePieces result;
    };

    Recipe currentRecipe() const;
    void startCut(JobSystem& jobs, const Recipe& recipe);
    void finishCut();

    bool m_fractured = false;
    FractureStatus m_status = FractureStatus::NotPrepared;
    Recipe m_recipe;               ///< Of the running or finished cut.
    std::shared_ptr<Cut> m_cut;    ///< Null when none is running.
    std::vector<BreakablePiece> m_pieces;

    static std::atomic<int> s_liveCount;
};

/// @brief Why the entity cannot break yet, in words for the Inspector, or
///        null when it can.
const char* breakableProblem(const Entity& entity);

} // namespace Vestige
