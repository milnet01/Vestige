// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file joint_space.cpp
/// @brief Finds the mesh a skeleton poses, and its place in the character.
#include "scene/joint_space.h"

#include "animation/skeleton_animator.h"
#include "renderer/mesh.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"

namespace Vestige
{

namespace
{

/// Searches until it finds a skinned mesh, and notes the first of any kind.
/// @return The skinned one, or null.
const Entity* findSkinnedMesh(const Entity& entity, const Entity*& firstMesh)
{
    const auto* renderer = entity.getComponent<MeshRenderer>();
    if (renderer && renderer->getMesh())
    {
        if (renderer->getMesh()->isSkinned())
        {
            return &entity;
        }
        if (!firstMesh)
        {
            firstMesh = &entity;
        }
    }
    for (const auto& child : entity.getChildren())
    {
        const auto* animator = child->getComponent<SkeletonAnimator>();
        if (animator && animator->getSkeleton())
        {
            continue;  // a character of its own, such as a rider's horse
        }
        if (const Entity* found = findSkinnedMesh(*child, firstMesh))
        {
            return found;
        }
    }
    return nullptr;
}

} // namespace

const Entity* findPosedMesh(const Entity& character)
{
    const Entity* firstMesh = nullptr;
    const Entity* skinned = findSkinnedMesh(character, firstMesh);
    return skinned ? skinned : firstMesh;
}

Entity* findPosedMesh(Entity& character)
{
    return const_cast<Entity*>(findPosedMesh(static_cast<const Entity&>(character)));
}

glm::mat4 jointSpaceToCharacter(const Entity& character)
{
    glm::mat4 place(1.0f);
    for (const Entity* entity = findPosedMesh(character); entity && entity != &character;
         entity = entity->getParent())
    {
        place = entity->transform.getLocalMatrix() * place;
    }
    return place;
}

} // namespace Vestige
