// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file entity_actions.cpp
/// @brief EntityActions implementation — duplicate, delete, align, distribute, clipboard.
#include "editor/entity_actions.h"
#include "editor/command_history.h"
#include "editor/commands/align_distribute_command.h"
#include "editor/commands/composite_command.h"
#include "editor/commands/delete_entity_command.h"
#include "editor/commands/gizmo_drag_command.h"
#include "editor/commands/group_entities_command.h"
#include "editor/selection.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "core/logger.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Vestige
{

namespace EntityActions
{

std::string generateDuplicateName(const std::string& originalName, const Entity* parent)
{
    // Extract base name: strip trailing " (N)" suffix if present
    std::string baseName = originalName;
    if (originalName.size() > 3 && originalName.back() == ')')
    {
        auto parenOpen = originalName.rfind(" (");
        if (parenOpen != std::string::npos)
        {
            std::string numStr = originalName.substr(
                parenOpen + 2, originalName.size() - parenOpen - 3);
            bool allDigits = !numStr.empty();
            for (char c : numStr)
            {
                if (!std::isdigit(static_cast<unsigned char>(c)))
                {
                    allDigits = false;
                }
            }
            if (allDigits)
            {
                baseName = originalName.substr(0, parenOpen);
            }
        }
    }

    // Find the highest existing suffix number among siblings
    int maxSuffix = 0;
    if (parent)
    {
        for (const auto& child : parent->getChildren())
        {
            const std::string& cn = child->getName();
            if (cn == baseName)
            {
                // Base name without suffix counts as 0
                maxSuffix = std::max(maxSuffix, 0);
                continue;
            }

            // Check if cn matches "baseName (N)"
            if (cn.size() > baseName.size() + 3
                && cn.compare(0, baseName.size(), baseName) == 0
                && cn[baseName.size()] == ' '
                && cn[baseName.size() + 1] == '('
                && cn.back() == ')')
            {
                std::string numStr = cn.substr(
                    baseName.size() + 2, cn.size() - baseName.size() - 3);
                // At most nine digits, so stoi cannot overflow on a long name.
                bool allDigits = !numStr.empty() && numStr.size() <= 9;
                for (char c : numStr)
                {
                    if (!std::isdigit(static_cast<unsigned char>(c)))
                    {
                        allDigits = false;
                    }
                }
                if (allDigits)
                {
                    maxSuffix = std::max(maxSuffix, std::stoi(numStr));
                }
            }
        }
    }

    return baseName + " (" + std::to_string(maxSuffix + 1) + ")";
}

Entity* duplicateEntity(Scene& scene, Selection& selection, uint32_t entityId)
{
    Entity* clone = scene.duplicateEntity(entityId);
    if (!clone)
    {
        return nullptr;
    }

    // Apply Unity-style name based on siblings
    clone->setName(generateDuplicateName(clone->getName(), clone->getParent()));

    // Offset +0.5m on X so it doesn't overlap the original exactly
    setLocalPosition(clone->transform,
                     localPositionOf(clone->transform) + glm::vec3(0.5f, 0.0f, 0.0f));

    // Auto-select the clone
    selection.select(clone->getId());

    Logger::info("Duplicated: " + clone->getName());
    return clone;
}

void deleteSelectedEntities(Scene& scene, Selection& selection)
{
    if (!selection.hasSelection())
    {
        return;
    }

    // Copy IDs (selection will be modified during deletion)
    std::vector<uint32_t> ids = selection.getSelectedIds();
    selection.clearSelection();

    int deleted = 0;
    for (uint32_t id : ids)
    {
        if (scene.removeEntity(id))
        {
            ++deleted;
        }
    }

    if (deleted > 0)
    {
        Logger::info("Deleted " + std::to_string(deleted) + " entity(s)");
    }
}

std::vector<uint32_t> filterToRootEntities(Scene& scene,
                                            const std::vector<uint32_t>& ids)
{
    // Phase 10.9 Slice 12 Ed3 — drop any id whose parent chain contains
    // another id from the same selection. Walks the parent chain via
    // `Entity::getParent` for each candidate; O(N × depth), where depth is
    // typically <10 in real scenes. Preserves relative order so undo replays
    // in the same sequence.
    std::unordered_set<uint32_t> idSet(ids.begin(), ids.end());
    std::vector<uint32_t> roots;
    roots.reserve(ids.size());
    for (uint32_t id : ids)
    {
        Entity* e = scene.findEntityById(id);
        if (!e) continue;  // Stale id — skip silently; was already gone.
        bool covered = false;
        for (Entity* p = e->getParent(); p; p = p->getParent())
        {
            if (idSet.count(p->getId()) > 0)
            {
                covered = true;
                break;
            }
        }
        if (!covered)
        {
            roots.push_back(id);
        }
    }
    return roots;
}

std::unique_ptr<EditorCommand> buildDeleteCommand(
    Scene& scene, const std::vector<uint32_t>& ids)
{
    std::vector<uint32_t> roots = filterToRootEntities(scene, ids);
    if (roots.empty()) return nullptr;
    if (roots.size() == 1)
    {
        return std::make_unique<DeleteEntityCommand>(scene, roots[0]);
    }
    std::vector<std::unique_ptr<EditorCommand>> cmds;
    cmds.reserve(roots.size());
    for (uint32_t id : roots)
    {
        cmds.push_back(std::make_unique<DeleteEntityCommand>(scene, id));
    }
    return std::make_unique<CompositeCommand>(
        "Delete " + std::to_string(roots.size()) + " entities",
        std::move(cmds));
}

std::unique_ptr<EditorCommand> buildGroupCommand(
    Scene& scene, Selection& selection, const std::vector<uint32_t>& ids)
{
    std::vector<uint32_t> roots = filterToRootEntities(scene, ids);
    roots.erase(std::remove_if(roots.begin(), roots.end(),
                               [&scene](uint32_t id)
                               {
                                   const Entity* root = scene.getRoot();
                                   return root && root->getId() == id;
                               }),
                roots.end());
    if (roots.size() < 2)
    {
        return nullptr;
    }
    return std::make_unique<GroupEntitiesCommand>(scene, selection, std::move(roots));
}

void copyTransform(Scene& scene, uint32_t entityId, TransformClipboard& clipboard)
{
    Entity* entity = scene.findEntityById(entityId);
    if (!entity)
    {
        return;
    }

    if (entity->transform.hasMatrixOverride())
    {
        localTransformUnderGroup(entity->transform.getLocalMatrix(), glm::vec3(0.0f),
                                 clipboard.position, clipboard.rotation, clipboard.scale);
    }
    else
    {
        clipboard.position = entity->transform.position;
        clipboard.rotation = entity->transform.rotation;
        clipboard.scale = entity->transform.scale;
    }
    clipboard.hasData = true;

    Logger::info("Copied transform from '" + entity->getName() + "'");
}

void pasteTransform(Scene& scene, CommandHistory& history, uint32_t entityId,
                    const TransformClipboard& clipboard)
{
    if (!clipboard.hasData)
    {
        return;
    }

    Entity* entity = scene.findEntityById(entityId);
    if (!entity)
    {
        return;
    }

    // The same undo step as a gizmo drag: it brings a matrix override back.
    const GizmoDragStart before = GizmoDragStart::capture(*entity);
    entity->transform.position = clipboard.position;
    entity->transform.rotation = clipboard.rotation;
    entity->transform.scale = clipboard.scale;
    entity->transform.clearMatrixOverride();
    history.execute(makeGizmoDragCommand(scene, before));

    Logger::info("Pasted transform to '" + entity->getName() + "'");
}

glm::vec3 localPositionOf(const Transform& transform)
{
    return transform.hasMatrixOverride() ? glm::vec3(transform.getLocalMatrix()[3])
                                         : transform.position;
}

void setLocalPosition(Transform& transform, const glm::vec3& position)
{
    if (!transform.hasMatrixOverride())
    {
        transform.position = position;
        return;
    }
    glm::mat4 matrix = transform.getLocalMatrix();
    matrix[3] = glm::vec4(position, 1.0f);
    transform.setLocalMatrix(matrix);
}

void localTransformUnderGroup(const glm::mat4& world, const glm::vec3& parentPosition,
                              glm::vec3& position, glm::vec3& rotationDegrees,
                              glm::vec3& scale)
{
    position = glm::vec3(world[3]) - parentPosition;

    glm::vec3 axes[3] = {glm::vec3(world[0]), glm::vec3(world[1]), glm::vec3(world[2])};
    scale = glm::vec3(glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]));
    if (glm::determinant(glm::mat3(world)) < 0.0f)
    {
        scale.x = -scale.x;  // a mirror: keep the rotation proper
    }

    glm::mat3 rot(1.0f);
    for (int i = 0; i < 3; ++i)
    {
        if (std::abs(scale[i]) > 1e-8f)
        {
            rot[i] = axes[i] / scale[i];
        }
    }

    // Rotation matrix = Rx(a) * Ry(b) * Rz(c), glm indexing is rot[column][row].
    const float sinB = std::clamp(rot[2][0], -1.0f, 1.0f);
    float a = 0.0f;
    float b = std::asin(sinB);
    float c = 0.0f;
    if (std::abs(sinB) < 0.99999f)
    {
        a = std::atan2(-rot[2][1], rot[2][2]);
        c = std::atan2(-rot[1][0], rot[0][0]);
    }
    else
    {
        a = std::atan2(rot[1][2], rot[1][1]);  // straight up or down: fold roll into a
    }
    rotationDegrees = glm::degrees(glm::vec3(a, b, c));
}

namespace
{

// Turns a matrix override into position, rotation and scale.
void replaceMatrixOverride(Transform& transform)
{
    if (transform.hasMatrixOverride())
    {
        const glm::mat4 imported = transform.getLocalMatrix();
        localTransformUnderGroup(imported, glm::vec3(0.0f), transform.position,
                                 transform.rotation, transform.scale);
        transform.clearMatrixOverride();
    }
}

} // namespace

glm::mat3 nearestRotation(const glm::mat3& basis)
{
    // Polar decomposition by Higham's iteration: averaging a matrix with its
    // inverse transpose leaves the rotation and pulls every stretch to 1.
    glm::dmat3 rotation(basis);
    const double size = std::cbrt(std::abs(glm::determinant(rotation)));
    if (!(size > 0.0) || !std::isfinite(size))
    {
        return glm::mat3(1.0f);  // flattened to a plane: no rotation to read
    }
    rotation /= size;
    double change = 1.0;
    for (int step = 0; step < 100 && change > 1e-9; ++step)
    {
        const glm::dmat3 next = 0.5 * (rotation + glm::transpose(glm::inverse(rotation)));
        change = 0.0;
        for (int column = 0; column < 3; ++column)
        {
            change = std::max(change, glm::length(next[column] - rotation[column]));
        }
        rotation = next;
    }
    return glm::mat3(rotation);
}

glm::mat4 rotationGizmoMatrix(const Transform& transform, const glm::mat4& toWorld,
                              const glm::vec3& worldPosition)
{
    Transform pose = transform;
    replaceMatrixOverride(pose);
    pose.position = glm::vec3(0.0f);
    glm::mat4 matrix = toWorld * pose.getLocalMatrix();
    matrix[3] = glm::vec4(worldPosition, 1.0f);
    return matrix;
}

void applyGizmoMatrix(Transform& transform, const glm::mat4& local, GizmoEdit edit)
{
    replaceMatrixOverride(transform);

    const glm::vec3 mirror(transform.scale.x < 0.0f ? -1.0f : 1.0f,
                           transform.scale.y < 0.0f ? -1.0f : 1.0f,
                           transform.scale.z < 0.0f ? -1.0f : 1.0f);
    switch (edit)
    {
    case GizmoEdit::MOVE:
        transform.position = glm::vec3(local[3]);
        break;
    case GizmoEdit::ROTATE:
    {
        // The mirroring stays in the scale, so it is taken out of the matrix:
        // it would be read as part of the turn.
        glm::vec3 position(0.0f);
        glm::vec3 scale(1.0f);
        localTransformUnderGroup(local * glm::scale(glm::mat4(1.0f), mirror), glm::vec3(0.0f),
                                 position, transform.rotation, scale);
        break;
    }
    case GizmoEdit::SCALE:
        transform.scale = mirror * glm::vec3(glm::length(glm::vec3(local[0])),
                                             glm::length(glm::vec3(local[1])),
                                             glm::length(glm::vec3(local[2])));
        break;
    }
}

Entity* groupEntities(Scene& scene, Selection& selection)
{
    if (!selection.hasSelection())
    {
        return nullptr;
    }

    // A selected child moves with its selected parent; grouping it on its
    // own would pull it out of that parent.
    const std::vector<uint32_t> ids = filterToRootEntities(scene, selection.getSelectedIds());
    if (ids.size() < 2)
    {
        return nullptr;
    }

    // Compute centroid of selected entities' world positions
    glm::vec3 centroid(0.0f);
    int count = 0;
    std::vector<std::pair<uint32_t, glm::mat4>> entityWorlds;

    for (uint32_t id : ids)
    {
        Entity* e = scene.findEntityById(id);
        if (e && e != scene.getRoot())
        {
            glm::vec3 wp = e->getWorldPosition();
            centroid += wp;
            entityWorlds.emplace_back(id, e->getWorldMatrix());
            ++count;
        }
    }

    if (count < 2)
    {
        return nullptr;
    }

    centroid /= static_cast<float>(count);

    // Create group entity at root with position = centroid
    Entity* group = scene.createEntity("Group");
    group->transform.position = centroid;

    // Reparent all selected entities under the group
    for (const auto& [id, worldMatrix] : entityWorlds)
    {
        scene.reparentEntity(id, group->getId());

        // Keep the whole world transform. The group has only a position, so
        // the child's local rotation and scale become its world ones.
        Entity* e = scene.findEntityById(id);
        if (e && !e->transform.hasMatrixOverride())
        {
            localTransformUnderGroup(worldMatrix, centroid, e->transform.position,
                                     e->transform.rotation, e->transform.scale);
        }
        else if (e)
        {
            e->transform.position = glm::vec3(worldMatrix[3]) - centroid;
        }
    }

    selection.select(group->getId());
    Logger::info("Grouped " + std::to_string(count) + " entities");
    return group;
}

namespace
{

float getAxisValue(const glm::vec3& v, AlignAxis axis)
{
    switch (axis)
    {
        case AlignAxis::X: return v.x;
        case AlignAxis::Y: return v.y;
        case AlignAxis::Z: return v.z;
    }
    return 0.0f;
}

void setAxisValue(glm::vec3& v, AlignAxis axis, float value)
{
    switch (axis)
    {
        case AlignAxis::X: v.x = value; break;
        case AlignAxis::Y: v.y = value; break;
        case AlignAxis::Z: v.z = value; break;
    }
}

const char* axisName(AlignAxis axis)
{
    switch (axis)
    {
        case AlignAxis::X: return "X";
        case AlignAxis::Y: return "Y";
        case AlignAxis::Z: return "Z";
    }
    return "?";
}

const char* anchorName(AlignAnchor anchor)
{
    switch (anchor)
    {
        case AlignAnchor::MIN: return "Min";
        case AlignAnchor::CENTER: return "Center";
        case AlignAnchor::MAX: return "Max";
    }
    return "?";
}

} // anonymous namespace

void alignEntities(Scene& scene, const Selection& selection,
                   CommandHistory& history, AlignAxis axis, AlignAnchor anchor)
{
    auto ids = selection.getSelectedIds();
    if (ids.size() < 2) return;

    // Gather positions
    struct EntityInfo
    {
        uint32_t id;
        glm::vec3 position;
    };
    std::vector<EntityInfo> infos;
    for (uint32_t id : ids)
    {
        Entity* e = scene.findEntityById(id);
        if (e) infos.push_back({id, localPositionOf(e->transform)});
    }
    if (infos.size() < 2) return;

    // Compute the target value based on anchor
    float targetValue = 0.0f;
    switch (anchor)
    {
        case AlignAnchor::MIN:
        {
            targetValue = getAxisValue(infos[0].position, axis);
            for (const auto& info : infos)
            {
                targetValue = std::min(targetValue, getAxisValue(info.position, axis));
            }
            break;
        }
        case AlignAnchor::MAX:
        {
            targetValue = getAxisValue(infos[0].position, axis);
            for (const auto& info : infos)
            {
                targetValue = std::max(targetValue, getAxisValue(info.position, axis));
            }
            break;
        }
        case AlignAnchor::CENTER:
        {
            float sum = 0.0f;
            for (const auto& info : infos)
            {
                sum += getAxisValue(info.position, axis);
            }
            targetValue = sum / static_cast<float>(infos.size());
            break;
        }
    }

    // Build command entries
    std::vector<AlignDistributeCommand::Entry> entries;
    for (const auto& info : infos)
    {
        glm::vec3 newPos = info.position;
        setAxisValue(newPos, axis, targetValue);
        if (newPos != info.position)
        {
            entries.push_back({info.id, info.position, newPos});
        }
    }

    if (entries.empty()) return;

    std::string desc = std::string("Align ") + anchorName(anchor) + " " + axisName(axis);
    const size_t count = entries.size();
    history.execute(std::make_unique<AlignDistributeCommand>(scene, desc, std::move(entries)));
    Logger::info(desc + " (" + std::to_string(count) + " entities)");
}

void distributeEntities(Scene& scene, const Selection& selection,
                        CommandHistory& history, AlignAxis axis)
{
    auto ids = selection.getSelectedIds();
    if (ids.size() < 3) return;

    // Gather positions
    struct EntityInfo
    {
        uint32_t id;
        glm::vec3 position;
        float axisVal;
    };
    std::vector<EntityInfo> infos;
    for (uint32_t id : ids)
    {
        Entity* e = scene.findEntityById(id);
        if (e)
        {
            const glm::vec3 position = localPositionOf(e->transform);
            infos.push_back({id, position, getAxisValue(position, axis)});
        }
    }
    if (infos.size() < 3) return;

    // Sort by axis value
    std::sort(infos.begin(), infos.end(),
              [](const EntityInfo& a, const EntityInfo& b) { return a.axisVal < b.axisVal; });

    // Compute even spacing between first and last
    float minVal = infos.front().axisVal;
    float maxVal = infos.back().axisVal;
    float spacing = (maxVal - minVal) / static_cast<float>(infos.size() - 1);

    // Build command entries
    std::vector<AlignDistributeCommand::Entry> entries;
    for (size_t i = 1; i + 1 < infos.size(); ++i)
    {
        float newVal = minVal + spacing * static_cast<float>(i);
        glm::vec3 newPos = infos[i].position;
        setAxisValue(newPos, axis, newVal);
        if (newPos != infos[i].position)
        {
            entries.push_back({infos[i].id, infos[i].position, newPos});
        }
    }

    if (entries.empty()) return;

    std::string desc = std::string("Distribute ") + axisName(axis);
    const size_t count = entries.size();
    history.execute(std::make_unique<AlignDistributeCommand>(scene, desc, std::move(entries)));
    Logger::info(desc + " (" + std::to_string(count) + " entities)");
}

} // namespace EntityActions

} // namespace Vestige
