// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll_preset.cpp
/// @brief Ragdoll preset definitions implementation.

#include "physics/ragdoll_preset.h"
#include "animation/humanoid_rig.h"
#include "animation/skeleton.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

/// The rig height (HumanoidRig::height) createHumanoid()'s sizes suit, metres.
constexpr float STANDARD_RIG_HEIGHT = 1.47f;

glm::vec3 positionOf(const glm::mat4& transform)
{
    return glm::vec3(transform[3]);
}

/// The signed angle that turns @a from onto @a to about the unit axis, both
/// seen along the axis.
float angleAbout(const glm::vec3& axis, const glm::vec3& from, const glm::vec3& to)
{
    const glm::vec3 a = from - axis * glm::dot(from, axis);
    const glm::vec3 b = to - axis * glm::dot(to, axis);
    return std::atan2(glm::dot(axis, glm::cross(a, b)), glm::dot(a, b));
}

/// @a direction made square to the unit vector @a axis; any square direction
/// when the two run together.
glm::vec3 squareTo(const glm::vec3& axis, const glm::vec3& direction)
{
    const glm::vec3 square = direction - axis * glm::dot(direction, axis);
    if (glm::length(square) > 0.1f * glm::length(direction))
    {
        return glm::normalize(square);
    }
    const glm::vec3 other = std::abs(axis.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f)
                                                    : glm::vec3(1.0f, 0.0f, 0.0f);
    return glm::normalize(glm::cross(axis, other));
}

/// One humanoid joint's place in the bind pose, in world space.
struct PosedBone
{
    glm::vec3 direction{0.0f};
    glm::vec3 front{0.0f};  ///< Square to direction.
    float length = 0.0f;
};

PosedBone poseBone(const HumanoidRig& rig, HumanoidPart part, const glm::mat4& joint)
{
    PosedBone bone;
    const glm::vec3 along = rig.boneEnd(part) - positionOf(joint);
    bone.length = glm::length(along);
    bone.direction = bone.length > 1e-4f * rig.height ? along / bone.length : rig.up;
    // A foot runs forward, so its other axis is up.
    const bool isFoot = part == HumanoidPart::LEFT_FOOT || part == HumanoidPart::RIGHT_FOOT;
    bone.front = squareTo(bone.direction, isFoot ? rig.up : rig.front);
    return bone;
}

/// Turns a knee's or elbow's front to the way its limb is bent in the bind
/// pose, when that bend is plain and not backwards, and measures the bend range
/// from the straight limb. @a bendSign is -1 for a knee, 1 for an elbow.
void fitHinge(RagdollJointDef& def, PosedBone& lower, const glm::vec3& upperDirection,
              float bendSign)
{
    constexpr float kPlainBend = 0.17f;  // the sine of 10 degrees
    const glm::vec3 bend = glm::cross(upperDirection, lower.direction) * bendSign;
    const glm::vec3 side = glm::cross(lower.direction, lower.front);
    if (glm::length(bend) > kPlainBend && glm::dot(glm::normalize(bend), side) > 0.5f)
    {
        lower.front = glm::cross(glm::normalize(bend), lower.direction);
    }
    const glm::vec3 hinge = glm::cross(lower.direction, lower.front);
    def.planeConeOffset += angleAbout(hinge, lower.direction, upperDirection);
}

/// Sizes of the parts of a standard humanoid that its bones do not give, as
/// RagdollJointDef::shapeSize and shapeOffset.
void fitShape(RagdollJointDef& def, HumanoidPart part, float length, float scale)
{
    switch (part)
    {
    case HumanoidPart::HIPS:
    case HumanoidPart::SPINE:
    case HumanoidPart::CHEST:
        def.shapeSize *= scale;
        def.shapeSize.y = std::max(length * 0.5f, def.shapeSize.y * 0.6f);
        def.shapeOffset = glm::vec3(0.0f, length * 0.5f, 0.0f);
        return;
    case HumanoidPart::HEAD:
        def.shapeSize *= scale;
        def.shapeOffset = glm::vec3(0.0f, def.shapeSize.x, 0.0f);
        return;
    case HumanoidPart::LEFT_HAND:
    case HumanoidPart::RIGHT_HAND:
        def.shapeSize = glm::vec3(0.02f, 0.08f, 0.045f) * scale;
        def.shapeOffset = glm::vec3(0.0f, def.shapeSize.y, 0.0f);
        return;
    case HumanoidPart::LEFT_FOOT:
    case HumanoidPart::RIGHT_FOOT:
        // The joint is at the ankle, above the sole and near the heel.
        def.shapeSize = glm::vec3(0.045f, 0.12f, 0.035f) * scale;
        def.shapeOffset = glm::vec3(0.0f, 0.06f, -0.035f) * scale;
        return;
    default:
        def.shapeSize.x *= scale;
        def.shapeSize.y = std::max(length * 0.5f - def.shapeSize.x, 0.01f * scale);
        def.shapeOffset = glm::vec3(0.0f, length * 0.5f, 0.0f);
        return;
    }
}

void setAxes(RagdollJointDef& def, const glm::mat4& joint, const glm::vec3& direction,
             const glm::vec3& front)
{
    const glm::quat toJoint = glm::inverse(jointRotation(joint));
    def.boneAxis = toJoint * direction;
    def.frontAxis = toJoint * front;
}

void shareMass(RagdollPreset& preset, float totalMass)
{
    float sum = 0.0f;
    for (const RagdollJointDef& def : preset.joints)
    {
        sum += def.mass;
    }
    for (RagdollJointDef& def : preset.joints)
    {
        def.mass *= totalMass / sum;
    }
}

RagdollPreset fitHumanoid(const Skeleton& skeleton, const HumanoidRig& rig,
                          const std::vector<glm::mat4>& jointWorldMatrices)
{
    const RagdollPreset standard = RagdollPreset::createHumanoid();
    const float scale = rig.height / STANDARD_RIG_HEIGHT;
    const auto placeOf = [&](HumanoidPart part)
    {
        return positionOf(jointWorldMatrices[static_cast<std::size_t>(rig.joint(part))]);
    };

    RagdollPreset preset;
    preset.name = standard.name;
    PosedBone upper;  // of the limb the loop is in
    for (std::size_t i = 0; i < HUMANOID_PART_COUNT; ++i)
    {
        const auto part = static_cast<HumanoidPart>(i);
        const int joint = rig.joints[i];
        if (joint < 0)
        {
            continue;
        }
        const glm::mat4& transform = jointWorldMatrices[static_cast<std::size_t>(joint)];
        PosedBone bone = poseBone(rig, part, transform);
        RagdollJointDef def = standard.joints[i];
        def.boneName = skeleton.m_joints[static_cast<std::size_t>(joint)].name;
        fitShape(def, part, bone.length, scale);

        switch (part)
        {
        case HumanoidPart::LEFT_UPPER_ARM:
        case HumanoidPart::RIGHT_UPPER_ARM:
        {
            // Around halfway down from level, and forward more than back,
            // whether the rig is bound with its arms out or down. Which way
            // is out comes from the other shoulder: a file can have left and
            // right swapped, and a scale of -1 swaps them too.
            const HumanoidPart other = part == HumanoidPart::LEFT_UPPER_ARM
                ? HumanoidPart::RIGHT_UPPER_ARM : HumanoidPart::LEFT_UPPER_ARM;
            const glm::vec3 out = squareTo(rig.up, placeOf(part) - placeOf(other));
            const glm::vec3 centre = glm::normalize(out - rig.up);
            def.normalConeOffset = angleAbout(bone.front, bone.direction, centre);
            def.planeHalfCone = glm::radians(70.0f);
            def.planeConeOffset = glm::radians(30.0f);
            upper = bone;
            break;
        }
        case HumanoidPart::LEFT_UPPER_LEG:
        case HumanoidPart::RIGHT_UPPER_LEG:
            // 25 degrees back to 95 forward of straight down.
            def.normalConeOffset = angleAbout(bone.front, bone.direction, -rig.up);
            def.planeHalfCone = glm::radians(60.0f);
            def.planeConeOffset = glm::radians(35.0f)
                + angleAbout(glm::cross(bone.direction, bone.front), bone.direction, -rig.up);
            upper = bone;
            break;
        case HumanoidPart::LEFT_LOWER_ARM:
        case HumanoidPart::RIGHT_LOWER_ARM:
            fitHinge(def, bone, upper.direction, 1.0f);
            break;
        case HumanoidPart::LEFT_LOWER_LEG:
        case HumanoidPart::RIGHT_LOWER_LEG:
            fitHinge(def, bone, upper.direction, -1.0f);
            break;
        default:
            break;
        }
        setAxes(def, transform, bone.direction, bone.front);
        preset.joints.push_back(def);
    }
    return preset;
}

/// A joint and the bone from it to its furthest child.
struct GenericBone
{
    int joint = -1;
    glm::vec3 along{0.0f};
    float length = 0.0f;
};

const glm::mat4& transformOf(const std::vector<glm::mat4>& transforms, int joint)
{
    return transforms[static_cast<std::size_t>(joint)];
}

/// The skeleton root a joint hangs from.
int rootOf(const Skeleton& skeleton, int joint)
{
    for (int step = jointDepth(skeleton, joint); step > 0; --step)
    {
        joint = skeleton.m_joints[static_cast<std::size_t>(joint)].parentIndex;
    }
    return joint;
}

/// The bones worth a part, longest first. All hang from one root: a bone under
/// another could not be tied to the rest.
std::vector<GenericBone> genericBones(const Skeleton& skeleton,
                                      const std::vector<glm::mat4>& jointWorldMatrices)
{
    std::vector<GenericBone> bones;
    for (int i = 0; i < skeleton.getJointCount(); ++i)
    {
        // A joint with no child (a fingertip) moves with its parent.
        GenericBone bone;
        bone.joint = i;
        for (int c = 0; c < skeleton.getJointCount(); ++c)
        {
            const glm::vec3 along = positionOf(transformOf(jointWorldMatrices, c))
                - positionOf(transformOf(jointWorldMatrices, i));
            if (skeleton.m_joints[static_cast<std::size_t>(c)].parentIndex == i
                && glm::length(along) > bone.length)
            {
                bone.along = along;
                bone.length = glm::length(along);
            }
        }
        if (bone.length > 0.0f)
        {
            bones.push_back(bone);
        }
    }
    if (bones.empty())
    {
        return bones;
    }
    std::stable_sort(bones.begin(), bones.end(),
                     [](const GenericBone& a, const GenericBone& b) { return a.length > b.length; });
    // Next to the longest bone, one this short is a detail: it would only make
    // the constraints shake.
    constexpr float kLeastShare = 0.05f;
    const float leastLength = kLeastShare * bones.front().length;
    const int root = rootOf(skeleton, bones.front().joint);
    bones.erase(std::remove_if(bones.begin(), bones.end(), [&](const GenericBone& bone)
    {
        return bone.length < leastLength || !isJointInBranch(skeleton, bone.joint, root);
    }), bones.end());
    if (bones.size() > RagdollPreset::MAX_GENERIC_PARTS)
    {
        bones.resize(RagdollPreset::MAX_GENERIC_PARTS);
    }
    return bones;
}

/// The joint nearest to the bones that they all hang from, or are.
int commonJoint(const Skeleton& skeleton, const std::vector<GenericBone>& bones)
{
    int joint = bones.front().joint;
    for (int step = jointDepth(skeleton, joint); step > 0; --step)
    {
        if (std::all_of(bones.begin(), bones.end(), [&](const GenericBone& bone)
            { return isJointInBranch(skeleton, bone.joint, joint); }))
        {
            break;
        }
        joint = skeleton.m_joints[static_cast<std::size_t>(joint)].parentIndex;
    }
    return joint;
}

/// Makes a part a ball about its joint that reaches halfway to the bones.
void fitHub(RagdollJointDef& def, int joint, const std::vector<GenericBone>& bones,
            const std::vector<glm::mat4>& jointWorldMatrices)
{
    const glm::mat4& transform = transformOf(jointWorldMatrices, joint);
    float reach = 0.0f;
    for (const GenericBone& bone : bones)
    {
        reach += glm::distance(positionOf(transformOf(jointWorldMatrices, bone.joint)),
                               positionOf(transform)) / static_cast<float>(bones.size());
    }
    const float longest = bones.front().length;
    const float radius = glm::clamp(reach * 0.5f, 0.1f * longest, 0.5f * longest);
    def.shapeType = RagdollShapeType::SPHERE;
    def.shapeSize = glm::vec3(radius, 0.0f, 0.0f);
    def.mass = 2.0f * radius * radius * radius;
    setAxes(def, transform, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
}

/// A capsule on each bone of a skeleton that is no humanoid, the longest
/// bones first.
RagdollPreset fitGeneric(const Skeleton& skeleton, const std::vector<glm::mat4>& jointWorldMatrices)
{
    RagdollPreset preset;
    preset.name = "Fitted";
    std::vector<GenericBone> bones = genericBones(skeleton, jointWorldMatrices);
    if (bones.empty())
    {
        return preset;
    }

    const RagdollPreset simple = RagdollPreset::createSimple(skeleton);
    // A spider's body can have no bone of its own, but without a part there
    // nothing would hold its legs together.
    const int hub = commonJoint(skeleton, bones);
    if (std::none_of(bones.begin(), bones.end(),
                     [hub](const GenericBone& bone) { return bone.joint == hub; }))
    {
        if (bones.size() == RagdollPreset::MAX_GENERIC_PARTS)
        {
            bones.pop_back();
        }
        preset.joints.push_back(simple.joints[static_cast<std::size_t>(hub)]);
        fitHub(preset.joints.back(), hub, bones, jointWorldMatrices);
    }
    for (const GenericBone& bone : bones)
    {
        RagdollJointDef def = simple.joints[static_cast<std::size_t>(bone.joint)];
        const float radius = bone.length * 0.2f;
        def.shapeSize = glm::vec3(radius, bone.length * 0.5f - radius, 0.0f);
        def.shapeOffset = glm::vec3(0.0f, bone.length * 0.5f, 0.0f);
        def.mass = radius * radius * bone.length;
        const glm::vec3 direction = bone.along / bone.length;
        setAxes(def, transformOf(jointWorldMatrices, bone.joint), direction,
                squareTo(direction, glm::vec3(0.0f, 0.0f, 1.0f)));
        preset.joints.push_back(def);
    }
    return preset;
}

} // namespace

RagdollPreset RagdollPreset::fitToSkeleton(const Skeleton& skeleton,
                                           const std::vector<glm::mat4>& jointWorldMatrices,
                                           float totalMass)
{
    RagdollPreset preset;
    if (jointWorldMatrices.size() != skeleton.m_joints.size())
    {
        return preset;
    }
    HumanoidRig rig;
    preset = findHumanoidRig(skeleton, jointWorldMatrices, rig)
        ? fitHumanoid(skeleton, rig, jointWorldMatrices)
        : fitGeneric(skeleton, jointWorldMatrices);
    shareMass(preset, totalMass);
    return preset;
}

RagdollPreset RagdollPreset::createHumanoid()
{
    RagdollPreset preset;
    preset.name = "Humanoid";

    auto deg = [](float d) { return glm::radians(d); };

    // Helper to add a joint definition
    auto addJoint = [&](const std::string& name, RagdollShapeType shape,
                        glm::vec3 size, float mass,
                        float normalCone, float planeCone,
                        float twistMin, float twistMax,
                        float friction = 0.0f,
                        glm::vec3 offset = glm::vec3(0.0f))
    {
        RagdollJointDef def;
        def.boneName = name;
        def.shapeType = shape;
        def.shapeSize = size;
        def.shapeOffset = offset;
        def.mass = mass;
        def.normalHalfCone = deg(normalCone);
        def.planeHalfCone = deg(planeCone);
        def.twistMin = deg(twistMin);
        def.twistMax = deg(twistMax);
        def.maxFrictionTorque = friction;
        preset.joints.push_back(def);
    };

    // Root — Hips
    addJoint("Hips", RagdollShapeType::BOX,
             glm::vec3(0.15f, 0.10f, 0.10f), 15.0f,
             15.0f, 15.0f, -10.0f, 10.0f, 1.0f);

    // Spine
    addJoint("Spine", RagdollShapeType::BOX,
             glm::vec3(0.12f, 0.12f, 0.08f), 10.0f,
             15.0f, 15.0f, -10.0f, 10.0f, 0.5f);

    // Chest
    addJoint("Chest", RagdollShapeType::BOX,
             glm::vec3(0.15f, 0.14f, 0.10f), 12.0f,
             15.0f, 15.0f, -15.0f, 15.0f, 0.5f);

    // Head
    addJoint("Head", RagdollShapeType::SPHERE,
             glm::vec3(0.10f, 0.0f, 0.0f), 5.0f,
             40.0f, 40.0f, -45.0f, 45.0f, 0.2f);

    // Left upper arm
    addJoint("LeftUpperArm", RagdollShapeType::CAPSULE,
             glm::vec3(0.04f, 0.12f, 0.0f), 3.0f,
             80.0f, 45.0f, -45.0f, 45.0f);

    // Left lower arm (hinge-like: 0 normal cone, large plane cone)
    addJoint("LeftLowerArm", RagdollShapeType::CAPSULE,
             glm::vec3(0.035f, 0.12f, 0.0f), 2.0f,
             0.0f, 60.0f, -45.0f, 45.0f);
    preset.joints.back().planeConeOffset = deg(60.0f);  // bends 0 to 120 degrees

    // Left hand
    addJoint("LeftHand", RagdollShapeType::BOX,
             glm::vec3(0.04f, 0.02f, 0.06f), 0.5f,
             30.0f, 30.0f, -20.0f, 20.0f);

    // Right upper arm
    addJoint("RightUpperArm", RagdollShapeType::CAPSULE,
             glm::vec3(0.04f, 0.12f, 0.0f), 3.0f,
             80.0f, 45.0f, -45.0f, 45.0f);

    // Right lower arm
    addJoint("RightLowerArm", RagdollShapeType::CAPSULE,
             glm::vec3(0.035f, 0.12f, 0.0f), 2.0f,
             0.0f, 60.0f, -45.0f, 45.0f);
    preset.joints.back().planeConeOffset = deg(60.0f);  // bends 0 to 120 degrees

    // Right hand
    addJoint("RightHand", RagdollShapeType::BOX,
             glm::vec3(0.04f, 0.02f, 0.06f), 0.5f,
             30.0f, 30.0f, -20.0f, 20.0f);

    // Left upper leg
    addJoint("LeftUpperLeg", RagdollShapeType::CAPSULE,
             glm::vec3(0.06f, 0.18f, 0.0f), 8.0f,
             45.0f, 45.0f, -30.0f, 30.0f);

    // Left lower leg (hinge-like)
    addJoint("LeftLowerLeg", RagdollShapeType::CAPSULE,
             glm::vec3(0.05f, 0.18f, 0.0f), 5.0f,
             0.0f, 65.0f, -15.0f, 15.0f);
    preset.joints.back().planeConeOffset = deg(-65.0f);  // bends 0 to 130 degrees

    // Left foot
    addJoint("LeftFoot", RagdollShapeType::BOX,
             glm::vec3(0.05f, 0.03f, 0.10f), 1.0f,
             25.0f, 25.0f, -10.0f, 10.0f);

    // Right upper leg
    addJoint("RightUpperLeg", RagdollShapeType::CAPSULE,
             glm::vec3(0.06f, 0.18f, 0.0f), 8.0f,
             45.0f, 45.0f, -30.0f, 30.0f);

    // Right lower leg
    addJoint("RightLowerLeg", RagdollShapeType::CAPSULE,
             glm::vec3(0.05f, 0.18f, 0.0f), 5.0f,
             0.0f, 65.0f, -15.0f, 15.0f);
    preset.joints.back().planeConeOffset = deg(-65.0f);  // bends 0 to 130 degrees

    // Right foot
    addJoint("RightFoot", RagdollShapeType::BOX,
             glm::vec3(0.05f, 0.03f, 0.10f), 1.0f,
             25.0f, 25.0f, -10.0f, 10.0f);

    return preset;
}

RagdollPreset RagdollPreset::createSimple(const Skeleton& skeleton)
{
    RagdollPreset preset;
    preset.name = "Simple";

    int jointCount = skeleton.getJointCount();
    for (int i = 0; i < jointCount; ++i)
    {
        RagdollJointDef def;
        def.boneName = skeleton.m_joints[static_cast<size_t>(i)].name;
        def.shapeType = RagdollShapeType::CAPSULE;
        def.shapeSize = glm::vec3(0.05f, 0.08f, 0.0f);
        def.mass = 2.0f;
        def.normalHalfCone = glm::radians(30.0f);
        def.planeHalfCone = glm::radians(30.0f);
        def.twistMin = glm::radians(-20.0f);
        def.twistMax = glm::radians(20.0f);
        preset.joints.push_back(def);
    }

    return preset;
}

} // namespace Vestige
