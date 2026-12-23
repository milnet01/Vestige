// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file grab_system.h
/// @brief Object grab/carry/throw system.
#pragma once

#include "physics/physics_world.h"
#include "renderer/camera.h"
#include "scene/entity.h"
#include "scene/interactable_component.h"

#include <Jolt/Physics/Body/BodyID.h>

#include <glm/glm.hpp>

namespace Vestige
{

class RigidBody;
class Scene;

/// @brief Manages first-person object interaction: raycasting for look-at detection,
/// picking up objects with a spring constraint, carrying, and throwing.
class GrabSystem
{
public:
    GrabSystem() = default;
    ~GrabSystem();

    // Non-copyable
    GrabSystem(const GrabSystem&) = delete;
    GrabSystem& operator=(const GrabSystem&) = delete;

    /// @brief Per-frame update: moves held object, updates look-at detection.
    /// Lets go of the held object when it is gone, its body was rebuilt, or it
    /// is stuck farther than maxLookDistance from the camera.
    /// @param world The physics world.
    /// @param camera The player camera (for ray origin and direction).
    /// @param scene The current scene (for entity lookup).
    /// @param deltaTime Frame time.
    void update(PhysicsWorld& world, const Camera& camera, Scene& scene, float deltaTime);

    /// @brief Attempts to grab the currently looked-at interactable object.
    /// @return True if an object was grabbed.
    bool tryGrab(PhysicsWorld& world, const Camera& camera, Scene& scene);

    /// @brief Releases the currently held object (drops in place).
    void release(PhysicsWorld& world);

    /// @brief Throws the currently held object in the given direction.
    /// @param world The physics world.
    /// @param direction Throw direction (typically camera forward).
    /// @param forceMultiplier Additional force multiplier (1.0 = use component's throwForce).
    void throwObject(PhysicsWorld& world, const glm::vec3& direction,
                     float forceMultiplier = 1.0f);

    /// @brief Lets go and forgets the scene. Call before the scene unloads or
    ///        play stops; the next update starts afresh.
    void reset();

    /// @brief Returns true if currently holding an object.
    bool isHolding() const { return m_holding; }

    /// @brief Returns the entity currently being held, or nullptr.
    Entity* getHeldEntity() const { return findEntity(m_heldEntityId); }

    /// @brief Returns the entity currently being looked at, or nullptr.
    Entity* getLookedAtEntity() const { return findEntity(m_lookedAtEntityId); }

    /// @brief Returns the distance to the looked-at entity.
    float getLookAtDistance() const { return m_lookAtDistance; }

    /// @brief The entity whose body the last update's look ray hit, whether
    ///        or not it can be grabbed; nullptr for none, and while holding.
    Entity* getRayHitEntity() const { return findEntity(m_rayHitEntityId); }

    /// @brief The held object's body, or an invalid id when holding nothing.
    JPH::BodyID getHeldBodyId() const { return m_heldBodyId; }

    /// @brief The type and reach part of canGrab: an enabled GRAB interactable
    /// within its own grab distance.
    static bool canGrab(const InteractableComponent& interactable, float distance);

    /// @brief The one rule for "this object can be grabbed from here": the
    /// type and reach test above, a dynamic body (static and kinematic ones
    /// do not move under a hold), and one no heavier than the interactable's
    /// maxGrabMass. Look-at highlighting and tryGrab both use it, so the
    /// highlight never promises a grab that tryGrab refuses (or the reverse).
    static bool canGrab(const InteractableComponent& interactable, float distance,
                        const RigidBody& body);

    /// @brief Maximum ray distance for look-at detection.
    float maxLookDistance = InteractableComponent::MAX_REACH;

private:
    /// @brief The entity a look ray from the camera hits, or null. The player
    ///        has no body in the world, so the ray never hits the player.
    /// @param outDistance Metres from the camera to the hit.
    /// @param outBodyId The body hit.
    Entity* castLookRay(const PhysicsWorld& world, const Camera& camera, Scene& scene,
                        float& outDistance, JPH::BodyID& outBodyId) const;

    /// @brief True while the held entity still has the body that was grabbed
    ///        and the hold constraint exists, within reach of the camera.
    bool isHoldIntact(const PhysicsWorld& world, const Camera& camera) const;

    /// @brief Clears the highlight and forgets what was looked at.
    void clearLookAt();

    /// @brief Updates the look-at detection raycast.
    void updateLookAt(PhysicsWorld& world, const Camera& camera, Scene& scene);

    /// @brief Moves the holder body to follow the camera.
    void updateHeldPosition(PhysicsWorld& world, const Camera& camera, float deltaTime);

    /// @brief Cleans up grab state (constraint, holder body).
    void cleanupGrab(PhysicsWorld& world);

    /// @brief Remembers @a world and asks it to call back when it shuts down.
    void bindWorld(PhysicsWorld& world);

    /// @brief The bound world is shutting down: release the grab, drop the pointer.
    void onWorldShutdown();

    /// @brief The entity with this id in the scene last passed in, or null:
    /// the id of an entity deleted since then finds nothing.
    Entity* findEntity(uint32_t id) const;

    // The world and scene last passed in: the world for destructor cleanup,
    // the scene to turn the ids below back into entities.
    PhysicsWorld* m_world = nullptr;
    Scene* m_scene = nullptr;

    // Entities are remembered by id, never by pointer: the scene may delete
    // one between two updates. 0 is no entity (ids start at 1).
    // Held object state
    bool m_holding = false;
    uint32_t m_heldEntityId = 0;
    JPH::BodyID m_heldBodyId;
    JPH::BodyID m_holderBodyId;        ///< Invisible kinematic body at hold position
    ConstraintHandle m_holdConstraint;
    glm::vec3 m_grabPointLocal{0.0f};  ///< Where it was grabbed, in the held body's space.
    float m_holdDistance = 1.5f;        ///< Cached from InteractableComponent
    float m_throwForce = 10.0f;        ///< Cached from InteractableComponent

    // Look-at state
    uint32_t m_lookedAtEntityId = 0;
    uint32_t m_rayHitEntityId = 0;
    float m_lookAtDistance = 0.0f;
};

} // namespace Vestige
