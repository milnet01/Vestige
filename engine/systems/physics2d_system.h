// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics2d_system.h
/// @brief Physics2DSystem — 2D rigid-body simulation on top of the shared
/// 3D Jolt PhysicsSystem (Phase 9F-2).
///
/// Shares the Engine's single `PhysicsWorld` so broadphase, contacts, and
/// debug draw stay unified. Per-body `EAllowedDOFs::Plane2D` locks Z
/// translation and X/Y rotation, making each body behave as true 2D even
/// inside the 3D world. Colliders are thin extruded slabs so narrowphase
/// works against both 2D and 3D objects — you can drop a 2D character
/// onto a 3D slab in a mixed scene if you need to.
///
/// 2D contacts arrive on the EventBus as the same `CollisionEvent` as 3D ones
/// (`physics/collision_event.h`, published by `PhysicsWorld::update`): each
/// body is tagged with its entity's id, `isEnter` tells the start of a contact
/// from its end, and `isTrigger` marks a contact with a sensor collider.
#pragma once

#include "core/i_system.h"
#include "scene/collider_2d_component.h"
#include "scene/rigid_body_2d_component.h"

#include <glm/glm.hpp>

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class Entity;
class PhysicsWorld;
class Scene;

class Physics2DSystem : public ISystem
{
public:
    Physics2DSystem() = default;

    // -- ISystem --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneLoad(Scene& scene) override;
    void onSceneUnload(Scene& scene) override;

    /// @brief Ensures a body exists for the entity. Idempotent — safe to
    /// call if the entity already has a live body. Returns the body id
    /// (invalid if creation failed, or while the entity or one of its 2D
    /// components is switched off).
    JPH::BodyID ensureBody(Entity& entity);

    /// @brief Removes the body associated with the entity. Idempotent.
    void removeBody(Entity& entity);

    /// @brief Applies an impulse in the XY plane to the entity's body.
    /// No-op if the body doesn't exist or isn't dynamic.
    void applyImpulse(Entity& entity, const glm::vec2& impulse);

    /// @brief Sets the linear velocity of a dynamic body in the XY plane.
    /// Z component is forced to 0. Angular velocity is left unchanged.
    void setLinearVelocity(Entity& entity, const glm::vec2& velocity);

    /// @brief Returns the linear velocity of a dynamic body in the XY plane.
    /// Returns {0, 0} if the body doesn't exist.
    glm::vec2 getLinearVelocity(const Entity& entity) const;

    /// @brief What an entity's body touches.
    struct SurfaceContacts
    {
        bool ground = false;    ///< It stands on something, level or sloping.
        int wallDirection = 0;  ///< -1 = wall on its left, +1 = on its right, 0 = none.
    };

    /// @brief Looks at where the entity's body is now for solid bodies that
    /// touch it. Sensors and bodies it does not collide with count for nothing,
    /// and a body it is moving away from,
    /// as at the start of a jump, is no ground.
    SurfaceContacts findSurfaceContacts(const Entity& entity) const;

    /// @brief Teleports a body to the given position (XY) and Z-rotation.
    /// For kinematic bodies this is the intended way to move them.
    void setTransform(Entity& entity, const glm::vec2& position,
                      float rotationRadians);

    /// @brief Writes each dynamic or kinematic body's pose to its entity's
    /// transform: position, and rotation about Z. update() calls it for the
    /// active scene. The body is the authority; move one with setTransform.
    void syncTransforms(Scene& scene);

    /// @brief Brings the bodies in line with @a scene: destroys the body of an
    /// entity that has left it, lost its 2D components or been switched off, and
    /// makes one again when that entity is back (the editor's undo) or on
    /// again, or when another entity has taken its id. An edited surface goes to
    /// the body that exists, and so do a new shape and a new scale of the
    /// entity, without ending its contacts; other edited settings make a new
    /// body, which keeps a moving one's place and speed. A static body is moved when its entity is. In the editor's Edit
    /// mode every body is held where its entity is, and an entity that has just
    /// got its 2D components gets a body. update() calls it for the active
    /// scene.
    void syncBodies(Scene& scene);

    // -- Headless (test-facing) --

    /// @brief Whether the underlying PhysicsWorld is initialised. False
    /// in unit-test contexts that don't spin up the engine.
    bool isInitialized() const;

    /// @brief Accessor for the shared PhysicsWorld. May be nullptr in
    /// headless tests.
    PhysicsWorld* getPhysicsWorld() { return m_physicsWorld; }
    const PhysicsWorld* getPhysicsWorld() const { return m_physicsWorld; }

    /// @brief Test seam — point the system at a pre-initialised PhysicsWorld
    /// without going through Engine::initialize.
    void setPhysicsWorldForTesting(PhysicsWorld* world) { m_physicsWorld = world; }

    /// @brief Number of live 2D bodies currently tracked by the system.
    std::size_t liveBodyCount() const;

private:
    /// @brief The settings that only a new body can take on.
    struct BodySource
    {
        BodySource() = default;
        BodySource(const RigidBody2DComponent& rb, const Collider2DComponent& cc);
        bool isStillFor(const RigidBody2DComponent& rb, const Collider2DComponent& cc) const;

        BodyType2D type = BodyType2D::Dynamic;
        float mass = 0.0f;
        float linearDamping = 0.0f;
        float angularDamping = 0.0f;
        float gravityScale = 0.0f;
        bool fixedRotation = false;
        uint32_t categoryBits = 0;
        uint32_t maskBits = 0;
        bool isSensor = false;
        float zOffset = 0.0f;
    };

    /// @brief What a body's shape was made from.
    struct ShapeSource
    {
        ShapeSource() = default;
        ShapeSource(const Collider2DComponent& cc, const glm::vec2& shapeScale);
        /// @brief Whether the collider is as it was; leaves out the scale.
        bool hasSettingsOf(const Collider2DComponent& cc) const;

        ColliderShape2D shape = ColliderShape2D::Box;
        glm::vec2 halfExtents = glm::vec2(0.0f);
        float radius = 0.0f;
        float height = 0.0f;
        std::vector<glm::vec2> vertices;
        float zThickness = 0.0f;
        glm::vec2 scale = glm::vec2(0.0f);  ///< Negative where the shape is mirrored.
    };

    /// @brief The body made for one entity.
    struct TrackedBody
    {
        JPH::BodyID id;  ///< Invalid while there is no body; see isRefused.
        std::weak_ptr<const void> owner;  ///< RigidBody2DComponent::lifeToken.
        BodySource madeFrom;
        ShapeSource shapeFrom;
        glm::vec2 scaleFactors = glm::vec2(0.0f);  ///< All scales down to the entity, multiplied.
        float friction = 0.0f;     ///< What the body has now.
        float restitution = 0.0f;  ///< What the body has now.
        glm::mat4 placedAt = glm::mat4(1.0f);  ///< Entity's world matrix a static body has.
        bool isRefused = false;    ///< The settings give no body; wait for an edit.
    };

    /// @brief Where a body is and how it moves, to give to the one that
    ///        replaces it.
    struct Motion
    {
        glm::vec2 position;
        float rotation = 0.0f;  ///< About Z, radians.
        glm::vec2 velocity;
        float spin = 0.0f;      ///< About Z, radians a second.
    };
    Motion motionOf(JPH::BodyID id) const;

    /// @brief Gives a body its entity's edited shape, size and surface, and its
    ///        entity's place where the entity decides it.
    /// @return False when it takes a new body, or a new try to make one.
    bool updateBody(TrackedBody& tracked, const Entity& entity, const RigidBody2DComponent& rb,
                    const Collider2DComponent& cc);

    /// @brief Gives a body another shape; its contacts go on.
    /// @param scale As ShapeSource::scale.
    /// @return False when the collider cannot be this body's shape.
    bool changeShape(TrackedBody& tracked, const RigidBody2DComponent& rb,
                     const Collider2DComponent& cc, const glm::vec2& scale);

    void followSurface(TrackedBody& tracked, const RigidBody2DComponent& rb);

    /// @param world The entity's world matrix now.
    void followPlace(TrackedBody& tracked, const Entity& entity, const RigidBody2DComponent& rb,
                     const Collider2DComponent& cc, const glm::mat4& world);

    /// @brief Makes bodies for the entities of @a scene that have none yet.
    void makeMissingBodies(Scene& scene);

    /// @brief Destroys the body, if there is one, and invalidates its id.
    void destroyTracked(TrackedBody& tracked);

    /// @brief Destroys every body and forgets every entity.
    void destroyAllBodies();

    static inline const std::string m_name = "Physics2D";
    Engine* m_engine = nullptr;
    PhysicsWorld* m_physicsWorld = nullptr;

    // Body registry keyed by entity id so the system can find the JPH
    // body without storing a raw pointer on the component (bodyId is on
    // the component for fast access from gameplay code).
    std::unordered_map<uint32_t, TrackedBody> m_bodyByEntity;
};

} // namespace Vestige
