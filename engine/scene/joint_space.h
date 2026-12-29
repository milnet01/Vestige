// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file joint_space.h
/// @brief Where a character's joints are: the space its skinned mesh is in.
#pragma once

#include <glm/glm.hpp>

namespace Vestige
{

class Entity;

/// @brief The entity whose mesh the joints of @a character's animator pose: the
///        first skinned mesh at or below it, or else the first mesh. Leaves out
///        what has a skeleton of its own. Null when there is none.
///
/// SkeletonAnimator's joints are in this mesh's space, which the nodes of a model
/// file may turn, scale or move from the character's own. All skinned meshes of a
/// model share it.
const Entity* findPosedMesh(const Entity& character);
Entity* findPosedMesh(Entity& character);

/// @brief Takes the joints' space to the space of @a character; identity without
///        a mesh. Its world matrix times this is where the joints are: made from
///        local transforms, so it is right also while the character updates and
///        the world matrices below it are still last frame's.
glm::mat4 jointSpaceToCharacter(const Entity& character);

} // namespace Vestige
