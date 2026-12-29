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
#include "scene/joint_space.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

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

/// The turn in a joint's global transform, fit to be multiplied by the turns of
/// the joints below it. For a mirrored transform that is the turn of its
/// negative: jointRotation() alone puts the mirroring on the x axis, and then
/// parent * child no longer gives the child's turn.
glm::quat turnOf(const glm::mat4& global)
{
    return jointRotation(glm::determinant(glm::mat3(global)) < 0.0f ? -global : global);
}

/// A joint's turn in model space. It comes from its parent and its own local
/// turn, because its own scale, which may be zero or mirrored, does not turn it.
glm::quat posedTurn(const Skeleton& skeleton, const std::vector<glm::mat4>& globals,
                    const std::vector<glm::quat>& locals, size_t joint)
{
    const int parent = skeleton.m_joints[joint].parentIndex;
    return parent >= 0 ? turnOf(globals[static_cast<size_t>(parent)]) * locals[joint]
                       : locals[joint];
}

/// The same turn at rest.
glm::quat bindTurn(const Skeleton& skeleton, int joint)
{
    glm::vec3 position;
    glm::quat rotation;
    glm::vec3 scale;
    decomposeJointTransform(skeleton.m_joints[static_cast<size_t>(joint)].localBindTransform,
                            position, rotation, scale);
    const glm::vec3 ownMirroring(scale.x < 0.0f ? -1.0f : 1.0f, 1.0f, 1.0f);
    return turnOf(jointBindInModelSpace(skeleton, joint)
                  * glm::scale(glm::mat4(1.0f), ownMirroring));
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

    // The solvers work where the joints are.
    const glm::mat4 toCharacter = jointSpaceToCharacter(*owner);
    const glm::mat4 toWorld = owner->getWorldMatrix() * toCharacter;
    if (std::abs(glm::determinant(glm::mat3(toWorld))) < std::numeric_limits<float>::min())
    {
        return false;  // scaled to nothing: the target has no place in there
    }
    const glm::mat3 directionToJoints = glm::inverse(glm::mat3(toCharacter));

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
    const glm::vec3 target = glm::vec3(glm::inverse(toWorld) * glm::vec4(worldTarget, 1.0f));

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
        req.jointGlobalRot = posedTurn(*skeleton, globals, locals, si);
        req.jointLocalRot = locals[si];
        req.target = target;
        // A rig's joints point any way; at rest the character faces its front.
        req.forwardAxis = glm::inverse(bindTurn(*skeleton, start))
                        * glm::normalize(directionToJoints * CHARACTER_FORWARD);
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
    req.startGlobalRot = posedTurn(*skeleton, globals, locals, si);
    req.midGlobalRot = posedTurn(*skeleton, globals, locals, mi);
    req.startLocalRot = locals[si];
    req.midLocalRot = locals[mi];
    req.target = target;
    req.poleVector = directionToJoints * poleVector;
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
