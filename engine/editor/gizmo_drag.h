// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gizmo_drag.h
/// @brief Lets the mouse move, turn or scale an entity by its gizmo handles.
#pragma once

#include "editor/commands/gizmo_drag_command.h"

#include <glm/glm.hpp>
#include <imgui.h>
#include <ImGuizmo.h>

namespace Vestige
{

class Camera;
class CommandHistory;
class Entity;
class Scene;

/// @brief The picture a gizmo is drawn into.
struct GizmoView
{
    glm::mat4 view;
    glm::mat4 projection;
    bool isOrthographic = false;  ///< For ImGuizmo::SetOrthographic().
};

/// @brief The view @a entity is seen in: the 2D camera's when it belongs to the
///        2D part of the scene and there is such a camera, else @a camera's.
GizmoView gizmoViewOf(const Scene& scene, const Entity& entity, const Camera& camera,
                      float aspectRatio);

/// @brief One gizmo and the drag that is under way on it. A drag is one undo
///        step, and a click that moves nothing is none.
class GizmoDrag
{
public:
    /// @brief Draws the gizmo on @a entity and applies what the mouse does to
    ///        it. Call once per frame, in the window ImGuizmo draws in, after its
    ///        rectangle is set.
    /// @param snap Three step sizes, or null for a free drag.
    void update(Scene& scene, Entity& entity, const glm::mat4& view, const glm::mat4& projection,
                ImGuizmo::OPERATION operation, ImGuizmo::MODE mode, const float* snap,
                CommandHistory& history);

    /// @brief True while a handle is held, as of the last update().
    bool isDragging() const { return m_isDragging; }

private:
    bool m_isDragging = false;
    bool m_hasMouseMoved = false;  ///< Since the handle was pressed.
    ImVec2 m_pressedAt;
    ImVec2 m_lastMouse;            ///< The last place ImGui gave for the mouse.
    GizmoDragStart m_start;        ///< What the entity held at the press.
};

} // namespace Vestige
