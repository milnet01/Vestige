// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skeleton_pose.cpp
/// @brief Whole-skeleton pose helpers implementation.
#include "animation/skeleton_pose.h"
#include "animation/skeleton.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstddef>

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
        glm::mat4 fromLocal = from[joint];
        glm::mat4 toLocal = to[joint];
        glm::mat4 parent(1.0f);
        if (parentIndex >= 0)
        {
            const auto p = static_cast<std::size_t>(parentIndex);
            fromLocal = glm::inverse(from[p]) * fromLocal;
            toLocal = glm::inverse(to[p]) * toLocal;
            parent = outGlobals[p];
        }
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
