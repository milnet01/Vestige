// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file destruction_system.h
/// @brief Shatters breakable objects and clears up their pieces.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class BreakableComponent;
class Entity;
class EventBus;
class JobSystem;
class PhysicsWorld;
class SceneManager;
class StaticColliderBodies;
struct CollisionEvent;

/// @brief Drives BreakableComponent.
///
/// In Edit and Play alike it keeps each object's pieces cut and uploaded, so
/// the Inspector can say why one will not break. While the scene plays, a
/// physics hit of the object's breakImpulse or more (or breakEntity) replaces
/// it with its pieces: entities with a mesh and a rigid body, which carry on
/// with the object's motion plus the hit. They are transient (never saved) and
/// go after their lifetime, or sooner when MAX_LIVE_PIECES is reached.
///
/// While an object's pieces are still being cut (a fraction of a second after
/// loading or resizing it), a hit is ignored, so that it does not fall apart
/// later with nothing touching it. breakEntity is an order, and waits.
///
/// The broken entity stays, with its mesh and body switched off, so its
/// children, sounds and scripts live on. Leaving Play brings it back with the
/// rest of the scene.
class DestructionSystem : public ISystem
{
public:
    DestructionSystem() = default;

    /// @brief Most pieces in the scene at once; the oldest go first.
    static constexpr std::size_t MAX_LIVE_PIECES = 128;

    /// @brief Most pieces made in one frame. The physics hulls of 32 take up
    ///        to about 1.5 ms on the dev machine, a tenth of a 60 FPS frame.
    ///        Objects past it break in the next frames, in the order they were
    ///        hit. One object always fits (BreakableComponent::MAX_PIECES).
    static constexpr std::size_t MAX_PIECES_PER_FRAME = 32;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneUnload(Scene& scene) override;

    /// @brief Breaks an entity in the next update, however strong it is. Does
    ///        nothing while the scene is not playing. An entity that cannot
    ///        break is left as it is, with a warning in the log. One whose
    ///        pieces are still being cut breaks when they are ready.
    /// @param worldPoint Where it is struck; pieces near here fly fastest.
    /// @param impulse The push the pieces get, shared between them (N*s). No
    ///        piece gets faster than the physics engine lets a body move
    ///        (500 m/s). A point or impulse that is not finite is refused,
    ///        with a warning.
    void breakEntity(std::uint32_t entityId, const glm::vec3& worldPoint,
                     const glm::vec3& impulse);

    /// @brief Pieces now in the scene.
    std::size_t livePieceCount() const { return m_livePieces.size(); }

private:
    struct BreakRequest
    {
        std::uint32_t entityId = 0;
        glm::vec3 point{0.0f};
        glm::vec3 impulse{0.0f};
        /// How fast the striker came in; 0 for breakEntity.
        float approachSpeed = 0.0f;
        bool fromHit = false;  ///< A physics hit, not breakEntity.
    };

    struct LivePiece
    {
        std::uint32_t entityId = 0;
        float secondsLeft = 0.0f;
    };

    void onCollision(const CollisionEvent& event);
    void updatePieces(Scene& scene);
    void applyBreaks(Scene& scene);
    void shatter(Scene& scene, Entity& entity, BreakableComponent& breakable,
                 const BreakRequest& request);
    void removeExpiredPieces(Scene& scene, float deltaTime);
    void removeOldestPieces(Scene& scene, std::size_t count);

    static inline const std::string m_name = "Destruction";

    SceneManager* m_scenes = nullptr;
    PhysicsWorld* m_physics = nullptr;
    StaticColliderBodies* m_staticBoxes = nullptr;
    JobSystem* m_jobs = nullptr;
    EventBus* m_bus = nullptr;
    ScenePlaybackGate m_playbackGate;
    std::uint32_t m_collisionSub = 0;

    std::vector<BreakRequest> m_requests;
    std::vector<LivePiece> m_livePieces;  ///< Oldest first.
};

} // namespace Vestige
