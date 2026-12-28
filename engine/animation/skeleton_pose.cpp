// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skeleton_pose.cpp
/// @brief Whole-skeleton pose helpers implementation.
#include "animation/skeleton_pose.h"
#include "animation/skeleton.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace Vestige
{

void bindPoseInMeshSpace(const Skeleton& skeleton, std::vector<glm::mat4>& outGlobals)
{
    outGlobals.clear();
    outGlobals.reserve(skeleton.m_joints.size());
    for (const Joint& joint : skeleton.m_joints)
    {
        outGlobals.push_back(glm::inverse(joint.inverseBindMatrix));
    }
}

/// Mesh space to model space. The root joint is in both: at rest the animator
/// has it at its local transform.
static glm::mat4 meshToModelSpace(const Skeleton& skeleton)
{
    for (const Joint& joint : skeleton.m_joints)
    {
        if (joint.parentIndex < 0)
        {
            return joint.localBindTransform * joint.inverseBindMatrix;
        }
    }
    return glm::mat4(1.0f);
}

void bindPoseInModelSpace(const Skeleton& skeleton, std::vector<glm::mat4>& outGlobals)
{
    bindPoseInMeshSpace(skeleton, outGlobals);
    const glm::mat4 meshToModel = meshToModelSpace(skeleton);
    for (glm::mat4& global : outGlobals)
    {
        global = meshToModel * global;
    }
}

glm::mat4 jointBindInModelSpace(const Skeleton& skeleton, int joint)
{
    return meshToModelSpace(skeleton)
        * glm::inverse(skeleton.m_joints[static_cast<std::size_t>(joint)].inverseBindMatrix);
}

/// Whether a matrix can be inverted, however small its scale is.
static bool isInvertible(const glm::mat4& matrix)
{
    constexpr float LEAST_VOLUME_SHARE = 1e-6f;
    const glm::mat3 axes(matrix);
    const float boxVolume = glm::length(axes[0]) * glm::length(axes[1]) * glm::length(axes[2]);
    // Written so that NaN fails too.
    return std::abs(glm::determinant(axes))
        > std::max(LEAST_VOLUME_SHARE * boxVolume, std::numeric_limits<float>::min());
}

glm::mat4 jointInParentSpace(const Skeleton& skeleton, const std::vector<glm::mat4>& globals,
                             std::size_t joint)
{
    const int parentIndex = skeleton.m_joints[joint].parentIndex;
    if (parentIndex < 0)
    {
        return globals[joint];
    }
    const glm::mat4& parent = globals[static_cast<std::size_t>(parentIndex)];
    return isInvertible(parent) ? glm::inverse(parent) * globals[joint]
                                : skeleton.m_joints[joint].localBindTransform;
}

void blendPoses(const Skeleton& skeleton, const std::vector<glm::mat4>& from,
                const std::vector<glm::mat4>& to, float amount,
                std::vector<glm::mat4>& outGlobals)
{
    const std::size_t count = skeleton.m_joints.size();
    if (from.size() != count || to.size() != count)
    {
        return;
    }
    outGlobals.resize(count);
    for (const int index : skeleton.m_updateOrder)
    {
        const auto joint = static_cast<std::size_t>(index);
        const int parentIndex = skeleton.m_joints[joint].parentIndex;
        const glm::mat4 fromLocal = jointInParentSpace(skeleton, from, joint);
        const glm::mat4 toLocal = jointInParentSpace(skeleton, to, joint);
        const glm::mat4 parent = parentIndex >= 0
            ? outGlobals[static_cast<std::size_t>(parentIndex)] : glm::mat4(1.0f);
        glm::vec3 fromPosition, toPosition, fromScale, toScale;
        glm::quat fromRotation, toRotation;
        decomposeJointTransform(fromLocal, fromPosition, fromRotation, fromScale);
        decomposeJointTransform(toLocal, toPosition, toRotation, toScale);
        outGlobals[joint] = parent
            * glm::translate(glm::mat4(1.0f), glm::mix(fromPosition, toPosition, amount))
            * glm::mat4_cast(glm::slerp(fromRotation, toRotation, amount))
            * glm::scale(glm::mat4(1.0f), glm::mix(fromScale, toScale, amount));
    }
}

} // namespace Vestige
