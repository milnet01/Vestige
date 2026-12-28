// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file rigid_body.h
/// @brief RigidBody component — attaches a Jolt physics body to an entity.
#pragma once

#include "scene/component.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"

#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>
#include <vector>

namespace Vestige
{

/// @brief The rotation in a world matrix, with scale, shear and mirroring
///        removed. Identity when the matrix has no rotation to recover.
glm::quat worldRotationOf(const glm::mat4& matrix);

/// @brief Motion type for a rigid body.
enum class BodyMotionType : uint8_t
{
    STATIC,     ///< Never moves (walls, floors, pillars).
    DYNAMIC,    ///< Driven by forces and gravity.
    KINEMATIC   ///< Scripted movement that still collides (doors, platforms).
};

/// @brief Collision shape type.
enum class CollisionShapeType : uint8_t
{
    BOX,
    SPHERE,
    CAPSULE,
    CONVEX_HULL,  ///< Around collisionVertices, or else the entity's own mesh.
    MESH          ///< Static-only triangles: collisionVertices + collisionIndices, or else the entity's own mesh.
};

/// @brief Component that represents a physics body in the Jolt simulation.
///
/// Attach to any entity that should participate in physics. Dynamic bodies
/// sync physics -> transform each frame, kinematic ones transform -> physics.
/// A static body is moved when its entity is. An edit of the settings below
/// reaches the body at PhysicsSceneSync's next step.
class RigidBody : public Component
{
public:
    RigidBody() = default;
    ~RigidBody() override;

    // --- Configuration ---

    BodyMotionType motionType = BodyMotionType::STATIC;
    CollisionShapeType shapeType = CollisionShapeType::BOX;
    glm::vec3 shapeSize = glm::vec3(0.5f);  ///< Half-extents (box), radius (sphere), or (radius, halfHeight, 0) for capsule.
    float mass = 1.0f;
    float friction = DEFAULT_BODY_FRICTION;
    /// @brief Bounce, 0 to 1; of two touching bodies the larger counts. Unset,
    ///        it follows the motion type (effectiveRestitution).
    std::optional<float> restitution;

    /// @brief The bounce the body gets: `restitution`, or where that is unset
    ///        MOVING_BODY_RESTITUTION for a dynamic body and
    ///        FIXED_BODY_RESTITUTION for any other.
    float effectiveRestitution() const
    {
        return restitution.value_or(motionType == BodyMotionType::DYNAMIC
                                        ? MOVING_BODY_RESTITUTION : FIXED_BODY_RESTITUTION);
    }

    /// @brief Surface material used to pick the procedural footstep / impact
    /// sound bank when this body is struck (AX4 S2). Stored in the Jolt body
    /// user-data; Default = generic dull-thud bank.
    SurfaceMaterial surfaceMaterial = SurfaceMaterial::Default;

    /// @brief A dynamic body cannot pass through something thin in one step
    ///        (see PhysicsWorld::createDynamicBody). Off for debris. Set by
    ///        code only: scenes do not save it.
    bool sweeps = true;

    /// @brief Vertex positions for CONVEX_HULL or MESH shapes, in the entity's
    /// space but at world size. For CONVEX_HULL, only positions are needed
    /// (Jolt builds the hull); for MESH, both vertices and indices are. Left
    /// empty, the shape is that of the entity's own mesh, at its scale. Set by
    /// code only: scenes do not save it.
    std::vector<glm::vec3> collisionVertices;

    /// @brief Triangle indices for MESH shapes (3 indices per triangle, CCW winding).
    std::vector<uint32_t> collisionIndices;

    /// @brief Populates collisionVertices and collisionIndices from mesh vertex data.
    /// Extracts position components from full vertex structs.
    void setCollisionMesh(const glm::vec3* positions, size_t vertexCount,
                          const uint32_t* indices = nullptr, size_t indexCount = 0);

    /// @brief True for a hull or mesh shape that takes the entity's own mesh.
    bool usesOwnMesh() const;

    /// @brief Creates the Jolt body in the physics world, in place of the one
    ///        it has. Must be called after the entity has a valid transform.
    ///        Logs why when no body can be made.
    void createBody(PhysicsWorld& world);

    /// @brief Brings the body in step with the settings: makes it, gives it a
    ///        new surface, or makes it again for a new shape, motion type or
    ///        mass (a moving body keeps its place and speed). Only compares
    ///        when nothing changed. Settings that gave no body are not tried
    ///        again until they change, or until a full world has room.
    /// @return True when it made a body.
    bool refreshBody(PhysicsWorld& world);

    /// @brief Removes the body from the physics world.
    void destroyBody();

    /// @brief Syncs the Jolt body state to/from the entity's transform.
    /// Dynamic: physics -> entity. Static: entity -> physics, when the entity
    /// moved. Kinematic: entity -> physics; with a
    /// @p deltaTime above 0 on a running world the entity's pose becomes the
    /// body's target, reached as the frame's physics steps end (so the body
    /// has the velocity of the move), else the body is placed at once.
    void syncTransform(float deltaTime = 0.0f);

    /// @brief Pushes the body's center with this force (in newtons) for one
    ///        frame (see PhysicsWorld::applyForce). addImpulse() is for a
    ///        single kick.
    void addForce(const glm::vec3& force);

    /// @brief Applies an impulse (instantaneous velocity change).
    void addImpulse(const glm::vec3& impulse);

    /// @brief Returns true if a Jolt body has been created.
    bool hasBody() const { return m_bodyId.IsInvalid() == false; }

    /// @brief Returns the Jolt body ID.
    JPH::BodyID getBodyId() const { return m_bodyId; }

    /// @brief Counts the moves of the body in the editor's Edit mode. A joint
    ///        made before the last one holds the body to its old place.
    uint32_t getEditMoveCount() const { return m_editMoveCount; }

    // --- Component interface ---
    void update(float deltaTime) override;
    void onLeaveScene() override { destroyBody(); }
    std::unique_ptr<Component> clone() const override;

private:
    /// The settings that only a new body can take on.
    struct BodySource
    {
        BodyMotionType motionType = BodyMotionType::STATIC;
        CollisionShapeType shapeType = CollisionShapeType::BOX;
        glm::vec3 shapeSize = glm::vec3(0.0f);
        float mass = 0.0f;
        bool sweeps = true;
        uint32_t collisionMeshRevision = 0;
        size_t collisionVertexCount = 0;
        size_t collisionIndexCount = 0;
        uint64_t ownMeshContent = 0;  ///< Mesh::getContentId(); 0 when it does not count.
        glm::vec3 ownMeshScale = glm::vec3(1.0f);

        /// Scales that differ by round-off only are equal: a tumbling
        /// body's is worked out from its matrix each frame.
        bool operator==(const BodySource& other) const;
    };
    BodySource currentSource() const;

    /// The collision shape for the current settings; null, with the reason in
    /// the log, when they give none.
    JPH::RefConst<JPH::Shape> makeShape();

    /// The hull or triangles of the entity's own mesh, at its scale.
    JPH::RefConst<JPH::Shape> makeOwnMeshShape();

    /// Gives the body friction, restitution and surfaceOfBody().
    void applySurface();

    /// What footsteps and impacts hear. A fixed body takes the place of its
    /// mesh's box, so with no material of its own it has the mesh's.
    SurfaceMaterial surfaceOfBody() const;

    JPH::BodyID m_bodyId;
    PhysicsWorld* m_world = nullptr;

    bool m_isTried = false;    ///< createBody() ran for m_madeFrom, body or not.
    bool m_isRefused = false;  ///< It had a shape, but the world was full.
    BodySource m_madeFrom;
    float m_madeFriction = 0.0f;
    float m_madeRestitution = 0.0f;
    SurfaceMaterial m_madeSurface = SurfaceMaterial::Default;
    glm::mat4 m_placedAt = glm::mat4(1.0f);  ///< Entity's world matrix a static body has.
    uint32_t m_collisionMeshRevision = 0;    ///< Counts setCollisionMesh() calls.
    uint32_t m_editMoveCount = 0;

    /// The entity's own mesh as a shape, before scaling. Kept, because reading
    /// a mesh back from the GPU is too slow for every step of a scale drag.
    JPH::RefConst<JPH::Shape> m_ownMeshShape;
    uint64_t m_ownMeshShapeContent = 0;
    CollisionShapeType m_ownMeshShapeType = CollisionShapeType::BOX;
};

} // namespace Vestige
