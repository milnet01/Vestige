// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll_preset.h
/// @brief Ragdoll preset definitions — body shapes, joint limits, and mass per bone.
#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class Skeleton;

/// @brief Collision shape type for a ragdoll body part.
enum class RagdollShapeType : uint8_t
{
    CAPSULE,
    SPHERE,
    BOX
};

/// @brief Defines the physical properties of a single ragdoll joint/body part.
struct RagdollJointDef
{
    std::string boneName;
    RagdollShapeType shapeType = RagdollShapeType::CAPSULE;

    /// Shape dimensions:
    /// - CAPSULE: (radius, halfHeight, 0), lying along boneAxis
    /// - SPHERE:  (radius, 0, 0)
    /// - BOX:     half extents along (side, boneAxis, frontAxis), where side is
    ///   boneAxis x frontAxis
    glm::vec3 shapeSize = glm::vec3(0.05f, 0.1f, 0.0f);

    /// Offset from the joint, along (side, boneAxis, frontAxis).
    glm::vec3 shapeOffset = glm::vec3(0.0f);

    /// The way the bone runs, in the joint's own space: the twist axis. +Y is
    /// Blender's convention, which its glTF exporter keeps; glTF defines none.
    glm::vec3 boneAxis = glm::vec3(0.0f, 1.0f, 0.0f);

    /// The way a limb faces, in the joint's own space, square to boneAxis. A
    /// joint with a normal cone of 0 is a hinge about boneAxis x frontAxis.
    glm::vec3 frontAxis = glm::vec3(0.0f, 0.0f, 1.0f);

    float mass = 1.0f;

    // SwingTwist constraint limits (radians)
    float normalHalfCone = 0.0f;   ///< Swing limit around the normal axis
    float planeHalfCone = 0.0f;    ///< Swing limit in the plane

    /// Centre of the plane swing range, as a turn of the bone from its create()
    /// pose about boneAxis x frontAxis (radians, positive towards frontAxis):
    /// the range is planeConeOffset +/- planeHalfCone. Jolt's cone is
    /// symmetric, so a one-way hinge such as a knee needs this.
    float planeConeOffset = 0.0f;

    /// The same for the normal swing range: a turn about frontAxis.
    float normalConeOffset = 0.0f;
    float twistMin = 0.0f;         ///< Minimum twist angle
    float twistMax = 0.0f;         ///< Maximum twist angle
    float maxFrictionTorque = 0.0f;
};

/// @brief A named collection of RagdollJointDefs that defines a complete ragdoll.
///
/// Only bones listed in the preset get physics bodies. Parent-child
/// constraint topology follows the skeleton hierarchy.
struct RagdollPreset
{
    std::string name;
    std::vector<RagdollJointDef> joints;

    /// @brief Creates the standard humanoid ragdoll preset, one joint per
    /// HumanoidPart, in that order.
    /// Its bones are named: Hips, Spine, Chest, Head,
    /// LeftUpperArm, LeftLowerArm, LeftHand, RightUpperArm, RightLowerArm,
    /// RightHand, LeftUpperLeg, LeftLowerLeg, LeftFoot, RightUpperLeg,
    /// RightLowerLeg, RightFoot.
    /// Elbows and knees bend one way. The axes are RagdollJointDef's defaults,
    /// so it fits a rig whose limb bones run along local +Y with local +Z to
    /// the character's front; fitToSkeleton() fits any other.
    static RagdollPreset createHumanoid();

    /// @brief Creates a preset that fits a skeleton: bone axes, shapes and
    /// bend directions come from where its joints are.
    ///
    /// A humanoid (findHumanoidRig) gets createHumanoid()'s limits, each knee
    /// and elbow measured from the straight limb, so a rig bound with bent
    /// knees cannot bend them backwards either. Any other skeleton gets a
    /// capsule on each bone, at most MAX_GENERIC_PARTS parts and the longest
    /// bones first, that swings a little every way. The joint they all hang
    /// from always has a part, so that nothing comes loose.
    /// @param jointWorldMatrices Global transform per joint in the bind pose, in
    ///        metres; give create() the same ones.
    /// @param totalMass Shared between the parts (kg).
    /// @return No joints when the skeleton's joints are all in one place.
    static RagdollPreset fitToSkeleton(const Skeleton& skeleton,
                                       const std::vector<glm::mat4>& jointWorldMatrices,
                                       float totalMass);

    static constexpr std::size_t MAX_GENERIC_PARTS = 24;

    /// @brief Creates a minimal ragdoll with uniform capsules (for testing).
    /// @param skeleton The skeleton to create bodies for (all joints get bodies).
    static RagdollPreset createSimple(const Skeleton& skeleton);
};

} // namespace Vestige
