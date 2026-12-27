// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll.h
/// @brief Ragdoll system — wraps Jolt's native ragdoll with Vestige skeleton conversion.
#pragma once

#include "physics/ragdoll_preset.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"
#include "animation/skeleton.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Reference.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <Jolt/Skeleton/Skeleton.h>
#include <Jolt/Skeleton/SkeletonPose.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>
#include <vector>

namespace Vestige
{

/// @brief Ragdoll operating state.
enum class RagdollState : uint8_t
{
    INACTIVE,     ///< Not in physics world
    ACTIVE,       ///< Full physics simulation (limp)
    POWERED,      ///< Motors drive toward animation pose
    KINEMATIC     ///< Bodies moved kinematically to match animation exactly
};

/// @brief Manages a Jolt ragdoll instance and converts between Vestige and Jolt skeletons.
///
/// Usage:
/// 1. Call create() with a skeleton, preset, and the bind pose's bone world matrices
/// 2. Call setPose() with the current pose, then activate() to start physics simulation
/// 3. Call getJointWorldMatrices() or getBoneMatrices() each frame for rendering
/// 4. Call driveToPose() for powered or kinematic mode
/// 5. Call deactivate() or destroy() when done
///
/// Steps 3 and 4 allocate nothing once their output holds one matrix per joint.
class Ragdoll
{
public:
    Ragdoll() = default;
    ~Ragdoll();

    // Non-copyable
    Ragdoll(const Ragdoll&) = delete;
    Ragdoll& operator=(const Ragdoll&) = delete;

    /// @brief Creates the ragdoll in the physics world from a skeleton and preset.
    /// @param world The physics world to add bodies to.
    /// @param skeleton The Vestige skeleton (bone hierarchy).
    /// @param preset Defines shapes, masses, and joint limits for each bone.
    /// @param boneWorldMatrices Raw global joint transforms, one per joint. Not the
    ///        skinning matrices that SkeletonAnimator::getBoneMatrices returns.
    ///        The preset's joint limits are measured from this pose.
    /// @return True if creation succeeded. A preset that lists a bone twice is
    ///        refused.
    bool create(PhysicsWorld& world, const Skeleton& skeleton,
                const RagdollPreset& preset,
                const std::vector<glm::mat4>& boneWorldMatrices);

    /// @brief Removes the ragdoll from the physics world and releases resources.
    void destroy();

    /// @brief Places every body on a pose at once, keeping its velocity. Joints
    ///        without a body keep the place this pose gives them next to the
    ///        nearest body above them; those above the root body follow it.
    /// @param worldMatrices As for create(); ignored with fewer than one per joint.
    void setPose(const std::vector<glm::mat4>& worldMatrices);

    /// @brief Names the entity and surface every body reports in collisions.
    void setBodyTags(EntityId entityId, SurfaceMaterial material);

    /// @brief Activates ragdoll for full physics simulation (go limp).
    void activate();

    /// @brief Deactivates ragdoll (removes from physics, returns to INACTIVE).
    /// Turns the motors off and every body dynamic, so a later activate()
    /// starts limp.
    void deactivate();

    /// @brief Drives ragdoll bodies toward target animation matrices.
    /// In KINEMATIC state (setKinematic) the bodies move exactly onto the pose
    /// over deltaTime; otherwise motors drive them toward it and the state
    /// becomes POWERED. Does nothing while INACTIVE or when fewer matrices
    /// than skeleton joints are given.
    /// @param targetWorldMatrices Target bone world matrices (joint * inverseBindMatrix format NOT needed,
    ///        pass raw global joint transforms).
    /// @param deltaTime Physics timestep.
    void driveToPose(const std::vector<glm::mat4>& targetWorldMatrices, float deltaTime);

    /// @brief Switches every body between kinematic and dynamic.
    /// On: bodies turn kinematic, the state becomes KINEMATIC and driveToPose
    /// moves them exactly onto the pose. Off: bodies turn dynamic again and the
    /// state returns to ACTIVE; does nothing unless the state is KINEMATIC.
    /// Does nothing while INACTIVE: call activate() first.
    void setKinematic(bool kinematic);

    /// @brief Sets the motor strength for powered ragdoll mode.
    /// @param strength 0 = completely limp, 1 = full motor tracking.
    void setMotorStrength(float strength);

    /// @brief Gets the current motor strength.
    float getMotorStrength() const { return m_motorStrength; }

    /// @brief Sets a specific body part to dynamic or kinematic for partial ragdoll.
    /// @param jointIndex Index into the Vestige skeleton.
    /// @param dynamic True = physics-driven, false = kinematic (animation-driven).
    void setPartMotionType(int jointIndex, bool dynamic);

    /// @brief Gets the bone matrices for skinned rendering.
    /// Output matches SkeletonAnimator format: globalTransform * inverseBindMatrix.
    /// @param outMatrices Receives one matrix per skeleton joint.
    void getBoneMatrices(std::vector<glm::mat4>& outMatrices) const;

    /// @brief Gets every joint's global transform, in world space.
    /// @param outMatrices Receives one matrix per skeleton joint.
    void getJointWorldMatrices(std::vector<glm::mat4>& outMatrices) const;

    /// @brief Gets the world-space root position of the ragdoll.
    glm::vec3 getRootPosition() const;

    /// @brief Gets the world-space root rotation of the ragdoll.
    glm::quat getRootRotation() const;

    /// @brief Returns the current ragdoll state.
    RagdollState getState() const { return m_state; }

    /// @brief Returns true if the ragdoll has been created.
    bool isCreated() const { return m_joltRagdoll != nullptr; }

    /// @brief The Jolt skeleton of the ragdoll's parts, parents before children.
    /// Null until create() succeeds.
    const JPH::Skeleton* getJoltSkeleton() const { return m_joltSkeleton.GetPtr(); }

    /// @brief Returns true if any ragdoll body is awake.
    bool isPhysicsActive() const;

    /// @brief Gets the number of physics bodies in the ragdoll.
    int getBodyCount() const;

    /// @brief Gets the Jolt body ID for a specific skeleton joint.
    /// @return Invalid BodyID if the joint has no ragdoll body.
    JPH::BodyID getBodyIdForJoint(int jointIndex) const;

    /// @brief The skeleton joint of a body, by its place in the ragdoll
    ///        (0 to getBodyCount() - 1); -1 outside that.
    int getJointOfBody(int bodyIndex) const;

    /// @brief Pushes the ragdoll as a blow would: the part nearest the point
    ///        takes it first, going no faster than the striker, and the whole
    ///        body shares what is left.
    /// @param worldPoint Where the blow lands.
    /// @param impulse World-space impulse (N*s).
    /// @param strikerSpeed How fast it came in (m/s); 0 or less shares all of
    ///        the impulse between the parts by weight.
    void applyBlow(const glm::vec3& worldPoint, const glm::vec3& impulse, float strikerSpeed);

    /// @brief Applies an impulse to a specific ragdoll body.
    /// @param jointIndex Skeleton joint index.
    /// @param impulse World-space impulse.
    /// @param worldPoint World-space application point.
    void applyImpulseToJoint(int jointIndex, const glm::vec3& impulse,
                              const glm::vec3& worldPoint);

    /// @brief Sets initial velocities from animation bone velocities.
    /// Call right after activate() for smooth animation-to-ragdoll transition.
    /// @param boneVelocities Per-joint linear velocities in world space.
    void setInitialVelocities(const std::vector<glm::vec3>& boneVelocities);

private:
    /// @brief Builds RagdollSettings from the preset and skeleton.
    JPH::Ref<JPH::RagdollSettings> buildSettings(
        const JPH::Skeleton* jphSkeleton,
        const Skeleton& skeleton,
        const RagdollPreset& preset,
        const std::vector<glm::mat4>& boneWorldMatrices) const;

    /// @brief Creates a Jolt shape from a RagdollJointDef.
    JPH::Ref<JPH::Shape> createShape(const RagdollJointDef& def) const;

    /// @brief Puts the parts' world matrices in m_pose.
    void fillPose(const std::vector<glm::mat4>& boneWorldMatrices);

    /// @brief Takes the bodies and joints out of the world, and wakes what
    ///        rested on them. Only while they are in it.
    void removeBodies();

    /// @brief Notes where each joint lies on the body that carries it.
    void attachJoints(const std::vector<glm::mat4>& boneWorldMatrices);

    /// @brief A joint and the body that carries it.
    struct JointCarrier
    {
        int part = 0;
        /// The joint in the body's space. It also holds the scale and shear
        /// of the joint's matrix, which the body's rigid transform lacks.
        glm::mat4 fromBody = glm::mat4(1.0f);
    };

    PhysicsWorld* m_world = nullptr;
    const Skeleton* m_skeleton = nullptr;
    RagdollState m_state = RagdollState::INACTIVE;
    float m_motorStrength = 1.0f;

    // Jolt ragdoll objects (ref-counted via JPH::Ref)
    JPH::Ref<JPH::Ragdoll> m_joltRagdoll;
    JPH::Ref<JPH::RagdollSettings> m_settings;
    JPH::Ref<JPH::Skeleton> m_joltSkeleton;

    // Mapping: Vestige joint index -> ragdoll part index (-1 if no body)
    std::vector<int> m_jointToPartIndex;

    // Mapping: ragdoll part index -> Vestige joint index
    std::vector<int> m_partToJointIndex;

    std::vector<JointCarrier> m_carriers;  // one per Vestige joint

    // Reused by the calls made each frame.
    JPH::SkeletonPose m_pose;
    mutable std::vector<JPH::Mat44> m_partMatrices;

    // Collision group counter for ragdoll instances
    static uint32_t s_nextGroupId;
};

} // namespace Vestige
