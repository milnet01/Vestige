// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skeleton_pose.h
/// @brief Whole-skeleton poses: the bind pose, and a blend of two poses.
#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <vector>

namespace Vestige
{

class Skeleton;

/// @brief The bind pose where the mesh's vertices are: one global transform
///        per joint, the inverse of its inverse bind matrix.
void bindPoseInMeshSpace(const Skeleton& skeleton, std::vector<glm::mat4>& outGlobals);

/// @brief The bind pose where SkeletonAnimator::getJointGlobalTransforms is.
///        A skin's bind matrices can carry a scale or turn of nodes above the
///        skeleton that the animator does not have; this takes them out.
void bindPoseInModelSpace(const Skeleton& skeleton, std::vector<glm::mat4>& outGlobals);

/// @brief One joint of bindPoseInModelSpace.
glm::mat4 jointBindInModelSpace(const Skeleton& skeleton, int joint);

/// @brief One joint of a pose of global transforms, in its parent's space. Under
///        a parent scaled to nothing, where that is lost, its bind transform.
glm::mat4 jointInParentSpace(const Skeleton& skeleton, const std::vector<glm::mat4>& globals,
                             std::size_t joint);

/// @brief Blends two poses of global joint transforms, joint by joint in each
///        parent's space, so bones keep their length on the way.
/// @param amount 0 gives @a from, 1 gives @a to.
/// @param outGlobals Must be neither input. Does not allocate once it holds
///        one transform per joint.
void blendPoses(const Skeleton& skeleton, const std::vector<glm::mat4>& from,
                const std::vector<glm::mat4>& to, float amount,
                std::vector<glm::mat4>& outGlobals);

} // namespace Vestige
