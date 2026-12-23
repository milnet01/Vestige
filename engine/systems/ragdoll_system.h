// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll_system.h
/// @brief Lets animated characters fall limp and get up again.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "physics/strike.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class EventBus;
class PhysicsWorld;
class RagdollComponent;
class SceneManager;
class StaticColliderBodies;

/// @brief Drives RagdollComponent, only while the scene plays.
///
/// A physics hit of the character's knockdownImpulse or more, or goLimp(),
/// makes it fall. Only the other body's own motion towards it counts, so
/// nothing it walks into or lands on knocks it over. It gets up by itself, or on getUp(). Leaving Play stands
/// every character up again with the rest of the scene.
class RagdollSystem : public ISystem
{
public:
    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneUnload(Scene& scene) override;

    /// @brief Makes a character fall in the next update, or pushes one that has
    ///        fallen. Does nothing while the scene is not playing. One that
    ///        cannot fall is left as it is, with a warning in the log.
    /// @param worldPoint Where it is struck.
    /// @param impulse The push (N*s); zero lets it collapse. One that is not
    ///        finite is refused, with a warning.
    void goLimp(std::uint32_t entityId, const glm::vec3& worldPoint, const glm::vec3& impulse);

    /// @brief Makes a fallen character get up in the next update, still or not.
    void getUp(std::uint32_t entityId);

    /// @brief Takes away the bodies of a joint and all that hangs from it, for
    ///        a limb that has just been cut off.
    void severJoint(std::uint32_t entityId, int joint);

private:
    RagdollComponent* findRagdoll(std::uint32_t entityId) const;
    void onCollision(const CollisionEvent& event);
    void applyFalls();

    static inline const std::string m_name = "Ragdoll";

    SceneManager* m_scenes = nullptr;
    PhysicsWorld* m_physics = nullptr;
    StaticColliderBodies* m_staticBoxes = nullptr;
    EventBus* m_bus = nullptr;
    ScenePlaybackGate m_playbackGate;
    std::uint32_t m_collisionSub = 0;

    std::vector<Strike> m_falls;
    std::vector<std::uint32_t> m_risers;
};

} // namespace Vestige
