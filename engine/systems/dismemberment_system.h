// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberment_system.h
/// @brief Cuts limbs off characters and clears the limbs up.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "physics/dismemberable_component.h"
#include "physics/strike.h"
#include "systems/expiring_entities.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class EventBus;
class JobSystem;
class PhysicsWorld;
class RagdollSystem;
class SceneManager;

/// @brief Drives DismemberableComponent, only while the scene plays.
///
/// A hit by a moving body wears down the limb it lands on (one that lands on
/// several at once wears down the one it hits hardest); at zero, or on
/// severLimb(), the limb comes off. The cut is worked out on a worker thread
/// and shows a few frames later: the character's meshes lose the limb, which
/// falls as an entity of its own. Limbs are transient (never saved) and go
/// after their lifetime, or sooner when MAX_LIVE_LIMBS is reached. The rest of
/// the character carries on, animated or limp. Leaving Play brings its limbs
/// back with the rest of the scene.
class DismembermentSystem : public ISystem
{
public:
    /// @brief Most severed limbs in the scene at once; the oldest go first.
    static constexpr std::size_t MAX_LIVE_LIMBS = 16;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneUnload(Scene& scene) override;

    /// @brief Cuts a limb off, however healthy. Does nothing while the scene is
    ///        not playing. One that cannot be cut is left, with a warning.
    /// @param limb A joint of the character's skeleton by its name in the file,
    ///        or a DismembermentZone's name ("LeftUpperArm", "Head").
    /// @param impulse The push the limb gets (N*s). One that is not finite is
    ///        refused, with a warning.
    void severLimb(std::uint32_t entityId, const std::string& limb, const glm::vec3& impulse);

    /// @brief Severed limbs now in the scene.
    std::size_t liveLimbCount() const { return m_limbs.size(); }

private:
    struct NamedOrder
    {
        std::uint32_t entityId = 0;
        std::string limb;
        glm::vec3 impulse{0.0f};
    };

    struct FinishedCut
    {
        std::uint32_t entityId = 0;
        DismemberableComponent::Finished cut;
    };

    void onCollision(const CollisionEvent& event);
    void applyHits(Scene& scene);
    void applyOrders(Scene& scene);
    void finishCut(Scene& scene, const FinishedCut& finished);
    void removeLimbFromMeshes(Scene& scene, DismemberableComponent& dismemberable,
                              const DismemberableComponent::Finished& cut, Entity& limb);

    static inline const std::string m_name = "Dismemberment";

    SceneManager* m_scenes = nullptr;
    PhysicsWorld* m_physics = nullptr;
    JobSystem* m_jobs = nullptr;
    EventBus* m_bus = nullptr;
    RagdollSystem* m_ragdolls = nullptr;  ///< Null when the engine has none.
    ScenePlaybackGate m_playbackGate;
    std::uint32_t m_collisionSub = 0;

    std::vector<Strike> m_hits;
    std::vector<NamedOrder> m_orders;
    std::vector<FinishedCut> m_finished;
    ExpiringEntities m_limbs;
};

} // namespace Vestige
