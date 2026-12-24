// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ik_component.cpp
/// @brief IKComponent implementation.
#include "animation/ik_component.h"

#include "animation/feature_vector.h"
#include "animation/ik_solver.h"
#include "animation/skeleton.h"
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "scene/entity.h"

#include <glm/gtc/quaternion.hpp>

#include <memory>

namespace Vestige
{

namespace
{

Entity* findInTree(Entity& node, uint32_t id)
{
    if (node.getId() == id)
    {
        return &node;
    }
    for (const auto& child : node.getChildren())
    {
        if (Entity* hit = findInTree(*child, id))
        {
            return hit;
        }
    }
    return nullptr;
}

glm::quat rotationOf(const glm::mat4& m)
{
    return glm::normalize(glm::quat_cast(glm::mat3(glm::normalize(glm::vec3(m[0])),
                                                   glm::normalize(glm::vec3(m[1])),
                                                   glm::normalize(glm::vec3(m[2])))));
}

} // namespace

bool IKComponent::apply(SkeletonAnimator& animator) const
{
    Entity* owner = animator.getOwner();
    const auto& skeleton = animator.getSkeleton();
    if (!owner || !skeleton || weight <= 0.0f)
    {
        return false;
    }

    // Target in world space, then into the animator entity's model space.
    glm::vec3 worldTarget = targetPosition;
    if (targetEntityId != 0)
    {
        Entity* root = owner;
        while (root->getParent())
        {
            root = root->getParent();
        }
        Entity* target = findInTree(*root, targetEntityId);
        if (!target)
        {
            return false;
        }
        worldTarget = target->getWorldPosition();
    }
    const glm::vec3 target = glm::vec3(glm::inverse(owner->getWorldMatrix()) * glm::vec4(worldTarget, 1.0f));

    const int start = skeleton->findJoint(startJoint);
    if (start < 0)
    {
        return false;
    }
    const auto& globals = animator.getJointGlobalTransforms();
    auto& locals = animator.getLocalRotations();
    const size_t si = static_cast<size_t>(start);
    if (si >= globals.size() || si >= locals.size())
    {
        return false;
    }

    if (mode == Mode::LOOK_AT)
    {
        LookAtIKRequest req;
        req.jointPos = glm::vec3(globals[si][3]);
        req.jointGlobalRot = rotationOf(globals[si]);
        req.jointLocalRot = locals[si];
        req.target = target;
        // A rig's joints point any way; at rest the character faces its front.
        req.forwardAxis = glm::inverse(rotationOf(jointBindInModelSpace(*skeleton, start)))
            * CHARACTER_FORWARD;
        req.maxAngle = glm::radians(maxAngleDeg);
        req.weight = weight;
        locals[si] = solveLookAtIK(req).localRot;
        return true;
    }

    const int mid = skeleton->findJoint(midJoint);
    const int end = skeleton->findJoint(endJoint);
    if (mid < 0 || end < 0)
    {
        return false;
    }
    const size_t mi = static_cast<size_t>(mid);
    const size_t ei = static_cast<size_t>(end);
    if (mi >= globals.size() || ei >= globals.size() || mi >= locals.size())
    {
        return false;
    }

    TwoBoneIKRequest req;
    req.startPos = glm::vec3(globals[si][3]);
    req.midPos = glm::vec3(globals[mi][3]);
    req.endPos = glm::vec3(globals[ei][3]);
    req.startGlobalRot = rotationOf(globals[si]);
    req.midGlobalRot = rotationOf(globals[mi]);
    req.startLocalRot = locals[si];
    req.midLocalRot = locals[mi];
    req.target = target;
    req.poleVector = poleVector;
    req.weight = weight;
    const TwoBoneIKResult result = solveTwoBoneIK(req);
    locals[si] = result.startLocalRot;
    locals[mi] = result.midLocalRot;
    return true;
}

std::unique_ptr<Component> IKComponent::clone() const
{
    auto copy = std::make_unique<IKComponent>();
    copy->mode = mode;
    copy->startJoint = startJoint;
    copy->midJoint = midJoint;
    copy->endJoint = endJoint;
    copy->targetEntityId = targetEntityId;
    copy->targetPosition = targetPosition;
    copy->poleVector = poleVector;
    copy->maxAngleDeg = maxAngleDeg;
    copy->weight = weight;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
