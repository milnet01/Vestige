// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gizmo_drag_command.h
/// @brief The undo step one gizmo drag records.
#pragma once

#include "editor/commands/clear_matrix_override_command.h"
#include "editor/commands/composite_command.h"
#include "editor/commands/transform_command.h"
#include "scene/scene.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Vestige
{

/// @brief What an entity held when a gizmo drag began.
struct GizmoDragStart
{
    std::uint32_t entityId = 0;
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f};
    glm::vec3 scale{1.0f};
    /// Set when the entity had a matrix override (every imported glTF node).
    /// The drag clears it, so undo must put it back.
    std::optional<glm::mat4> matrixOverride;

    static GizmoDragStart capture(const Entity& entity)
    {
        GizmoDragStart start;
        start.entityId = entity.getId();
        start.position = entity.transform.position;
        start.rotation = entity.transform.rotation;
        start.scale = entity.transform.scale;
        if (entity.transform.hasMatrixOverride())
        {
            start.matrixOverride = entity.transform.getLocalMatrix();
        }
        return start;
    }
};

/// @brief Builds the undo step for a finished drag, or null when the drag
///        changed nothing. With a matrix override the step is the override's
///        removal plus the new position, rotation and scale, so undo restores
///        the matrix rather than the stale values behind it.
inline std::unique_ptr<EditorCommand> makeGizmoDragCommand(Scene& scene, const GizmoDragStart& start)
{
    const Entity* target = scene.findEntityById(start.entityId);
    if (!target)
    {
        return nullptr;
    }
    const auto& now = target->transform;
    auto move = std::make_unique<TransformCommand>(
        scene, start.entityId, start.position, start.rotation, start.scale,
        now.position, now.rotation, now.scale);
    if (!start.matrixOverride)
    {
        const bool changed = now.position != start.position
                          || now.rotation != start.rotation
                          || now.scale != start.scale;
        return changed ? std::move(move) : nullptr;
    }
    std::vector<std::unique_ptr<EditorCommand>> steps;
    steps.push_back(std::make_unique<ClearMatrixOverrideCommand>(
        scene, start.entityId, *start.matrixOverride));
    steps.push_back(std::move(move));
    return std::make_unique<CompositeCommand>("Transform '" + target->getName() + "'",
                                              std::move(steps));
}

} // namespace Vestige
