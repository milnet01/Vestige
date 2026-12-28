// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file humanoid_rig.h
/// @brief Finds the hips, limbs and head of a humanoid skeleton, whatever its
///        exporter named them, and which way it faces.
#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace Vestige
{

class Skeleton;

/// @brief Body parts of a humanoid. RagdollPreset::createHumanoid() lists its
///        joints in this order.
enum class HumanoidPart : int
{
    HIPS,
    SPINE,
    CHEST,
    HEAD,
    LEFT_UPPER_ARM,
    LEFT_LOWER_ARM,
    LEFT_HAND,
    RIGHT_UPPER_ARM,
    RIGHT_LOWER_ARM,
    RIGHT_HAND,
    LEFT_UPPER_LEG,
    LEFT_LOWER_LEG,
    LEFT_FOOT,
    RIGHT_UPPER_LEG,
    RIGHT_LOWER_LEG,
    RIGHT_FOOT,
    COUNT
};

constexpr std::size_t HUMANOID_PART_COUNT = static_cast<std::size_t>(HumanoidPart::COUNT);

/// @brief A humanoid skeleton's parts and its directions in one pose.
struct HumanoidRig
{
    std::array<int, HUMANOID_PART_COUNT> joints{};  ///< Joint index of each part; -1 = none.
    std::array<glm::vec3, HUMANOID_PART_COUNT> boneEnds{};  ///< Far end of each part's bone.
    glm::vec3 up{0.0f, 1.0f, 0.0f};
    glm::vec3 front{0.0f, 0.0f, 1.0f};
    float height = 0.0f;  ///< From the lowest foot (or shin) joint to the top joint.

    int joint(HumanoidPart part) const { return joints[static_cast<std::size_t>(part)]; }
    glm::vec3 boneEnd(HumanoidPart part) const { return boneEnds[static_cast<std::size_t>(part)]; }
};

/// @brief Finds a humanoid's parts from its joint names ("LeftForeArm",
///        "forearm_L", "arm_joint_L_3") and hierarchy, and its up and front
///        from where those joints are: files disagree about which way a
///        character faces and which axis runs along a bone.
/// @param jointTransforms Global transform per joint, in the bind pose.
/// @return False when it lacks hips, or either half of an arm or leg, or when
///         its legs do not carry on the line of its trunk (a four-legged animal).
bool findHumanoidRig(const Skeleton& skeleton, const std::vector<glm::mat4>& jointTransforms,
                     HumanoidRig& outRig);

/// @brief One word of a joint name.
struct JointNameWord
{
    std::string text;       ///< In lower case.
    std::size_t start = 0;  ///< Where it starts in the name; it is as long there.
};

/// @brief The words of a joint name: "LeftForeArm" gives left, fore, arm and
///        "arm_joint_L__4_" gives arm, joint, l, 4.
std::vector<JointNameWord> splitJointName(const std::string& name);

/// @brief The word that says which side of the body a joint is on: l, left, r or
///        right. Null when there is none.
const JointNameWord* findSideWord(const std::vector<JointNameWord>& words);

/// @brief How many joints a joint is below its root.
int jointDepth(const Skeleton& skeleton, int joint);

/// @brief True when @a joint is @a ancestor or hangs from it.
bool isJointInBranch(const Skeleton& skeleton, int joint, int ancestor);

} // namespace Vestige
