// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file group_entities_command.cpp
/// @brief Phase 10.9 Slice 12 Ed7 — implementation.

#include "editor/commands/group_entities_command.h"
#include "core/logger.h"
#include "editor/entity_actions.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

namespace Vestige
{

GroupEntitiesCommand::GroupEntitiesCommand(Scene& scene, Selection& selection,
                                           std::vector<uint32_t> entityIds)
    : m_scene(scene)
    , m_selection(selection)
    , m_entityIds(std::move(entityIds))
{
}

size_t GroupEntitiesCommand::findSiblingIndex(const Entity* parent, const Entity* child)
{
    const auto& children = parent->getChildren();
    for (size_t i = 0; i < children.size(); ++i)
    {
        if (children[i].get() == child)
        {
            return i;
        }
    }
    return children.size();
}

void GroupEntitiesCommand::execute()
{
    if (!m_executedOnce)
    {
        // First execute: do the work + capture state for undo/redo.
        m_oldSelectionPrimary = m_selection.getPrimaryId();

        // Centroid + per-child old state (mirrors EntityActions::groupEntities).
        glm::vec3 centroid(0.0f);
        int count = 0;
        std::vector<glm::mat4> oldWorldMatrices;

        for (uint32_t id : m_entityIds)
        {
            Entity* e = m_scene.findEntityById(id);
            if (!e || e == m_scene.getRoot()) continue;

            ChildState s;
            s.id = id;
            Entity* parent = e->getParent();
            s.oldParentId = parent ? parent->getId() : 0;
            s.oldSiblingIndex = parent ? findSiblingIndex(parent, e) : 0;
            s.oldLocalPosition = e->transform.position;
            s.oldLocalRotation = e->transform.rotation;
            s.oldLocalScale = e->transform.scale;
            s.hadOverride = e->transform.hasMatrixOverride();
            if (s.hadOverride)
            {
                s.oldOverride = e->transform.getLocalMatrix();
            }

            glm::vec3 wp = e->getWorldPosition();
            centroid += wp;
            oldWorldMatrices.push_back(e->getWorldMatrix());
            m_childStates.push_back(s);
            ++count;
        }

        if (count < 2)
        {
            // Nothing to do — leave m_executedOnce false so a re-execute
            // doesn't treat this as a redo of an empty op.
            m_childStates.clear();
            return;
        }

        centroid /= static_cast<float>(count);
        m_centroid = centroid;

        // Create the group at scene root with the centroid position.
        Entity* group = m_scene.createEntity("Group");
        group->transform.position = centroid;
        m_groupId = group->getId();

        // Reparent each child + adjust its local transform so the whole world
        // transform is preserved (3D_E-0855). The group has only a position,
        // so the child's local rotation and scale become its world ones.
        for (size_t i = 0; i < m_childStates.size(); ++i)
        {
            ChildState& s = m_childStates[i];
            m_scene.reparentEntity(s.id, m_groupId);
            Entity* e = m_scene.findEntityById(s.id);
            if (e)
            {
                if (s.hadOverride)
                {
                    // An explicit matrix ignores position, rotation and scale,
                    // so re-express the matrix under the group (at the
                    // centroid) to keep the world placement (3D_E-1106).
                    const glm::mat4 groupWorld = glm::translate(glm::mat4(1.0f), centroid);
                    s.newOverride = glm::inverse(groupWorld) * oldWorldMatrices[i];
                    s.newLocalPosition = e->transform.position;
                    s.newLocalRotation = e->transform.rotation;
                    s.newLocalScale = e->transform.scale;
                    e->transform.setLocalMatrix(s.newOverride);
                    continue;
                }
                else
                {
                    EntityActions::localTransformUnderGroup(
                        oldWorldMatrices[i], centroid, s.newLocalPosition,
                        s.newLocalRotation, s.newLocalScale);
                }
                e->transform.position = s.newLocalPosition;
                e->transform.rotation = s.newLocalRotation;
                e->transform.scale = s.newLocalScale;
            }
        }

        m_selection.select(m_groupId);
        m_executedOnce = true;
        Logger::info("Grouped " + std::to_string(count) + " entities");
        return;
    }

    // Redo path: re-insert the previously detached group, then reparent
    // children + restore their group-local positions.
    if (m_ownedGroup)
    {
        Entity* root = m_scene.getRoot();
        if (root)
        {
            Entity* ptr = root->addChild(std::move(m_ownedGroup));
            m_scene.registerEntityRecursive(ptr);
        }
    }

    for (const ChildState& s : m_childStates)
    {
        m_scene.reparentEntity(s.id, m_groupId);
        Entity* e = m_scene.findEntityById(s.id);
        if (e)
        {
            e->transform.position = s.newLocalPosition;
            e->transform.rotation = s.newLocalRotation;
            e->transform.scale = s.newLocalScale;
            if (s.hadOverride)
            {
                e->transform.setLocalMatrix(s.newOverride);
            }
        }
    }

    m_selection.select(m_groupId);
}

void GroupEntitiesCommand::undo()
{
    if (!m_executedOnce || m_groupId == 0) return;

    // Restore each child to its original parent, sibling index and local
    // transform. The indices were recorded before any child moved, so insert
    // in ascending index order: each insert then lands where it was, whatever
    // order the selection listed them in (3D_E-1105).
    std::vector<const ChildState*> byIndex;
    for (const ChildState& s : m_childStates)
    {
        byIndex.push_back(&s);
    }
    std::stable_sort(byIndex.begin(), byIndex.end(),
                     [](const ChildState* a, const ChildState* b)
                     { return a->oldSiblingIndex < b->oldSiblingIndex; });
    for (const ChildState* state : byIndex)
    {
        const ChildState& s = *state;
        Entity* e = m_scene.findEntityById(s.id);
        if (!e) continue;

        // reparentEntity appends to the new parent's children; we
        // need the original sibling index, so do it manually here:
        // remove + insert at index.
        Entity* curParent = e->getParent();
        Entity* targetParent = (s.oldParentId == 0)
            ? m_scene.getRoot()
            : m_scene.findEntityById(s.oldParentId);
        if (!targetParent) targetParent = m_scene.getRoot();
        if (!curParent || !targetParent) continue;

        auto owned = curParent->removeChild(e);
        if (owned)
        {
            // insertChild clamps oldSiblingIndex if children resized.
            targetParent->insertChild(std::move(owned), s.oldSiblingIndex);
            Entity* refound = m_scene.findEntityById(s.id);
            if (refound)
            {
                refound->transform.position = s.oldLocalPosition;
                refound->transform.rotation = s.oldLocalRotation;
                refound->transform.scale = s.oldLocalScale;
                if (s.hadOverride)
                {
                    refound->transform.setLocalMatrix(s.oldOverride);
                }
            }
        }
    }

    // Detach the group entity from root and stash it for redo.
    Entity* group = m_scene.findEntityById(m_groupId);
    if (group)
    {
        Entity* root = m_scene.getRoot();
        if (root)
        {
            m_scene.unregisterEntityRecursive(group);
            m_ownedGroup = root->removeChild(group);
        }
    }

    // Restore the prior selection so the user sees what they had before
    // hitting Ctrl+G. clearSelection if there was none.
    if (m_oldSelectionPrimary != 0)
    {
        m_selection.select(m_oldSelectionPrimary);
    }
    else
    {
        m_selection.clearSelection();
    }
}

std::string GroupEntitiesCommand::getDescription() const
{
    return "Group " + std::to_string(m_childStates.size()) + " entities";
}

}  // namespace Vestige
