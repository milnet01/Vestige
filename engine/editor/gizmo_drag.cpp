// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gizmo_drag.cpp
/// @brief GizmoDrag implementation.
#include "editor/gizmo_drag.h"
#include "editor/command_history.h"
#include "editor/entity_actions.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui_internal.h>  // HoveredWindow, GetCurrentWindow

#include <utility>

namespace Vestige
{

namespace
{

EntityActions::GizmoEdit editOf(ImGuizmo::OPERATION operation)
{
    switch (operation)
    {
        case ImGuizmo::ROTATE: return EntityActions::GizmoEdit::ROTATE;
        case ImGuizmo::SCALE:  return EntityActions::GizmoEdit::SCALE;
        default:               return EntityActions::GizmoEdit::MOVE;
    }
}

}  // namespace

void GizmoDrag::update(Scene& scene, Entity& entity, const glm::mat4& view,
                       const glm::mat4& projection, ImGuizmo::OPERATION operation,
                       ImGuizmo::MODE mode, const float* snap, CommandHistory& history)
{
    const EntityActions::GizmoEdit edit = editOf(operation);
    const Entity* parent = entity.getParent();
    glm::mat4 toWorld = parent ? parent->getWorldMatrix() : glm::mat4(1.0f);
    glm::mat4 model = entity.getWorldMatrix();
    if (edit == EntityActions::GizmoEdit::ROTATE)
    {
        // Under a stretched parent the world matrix is skewed, and a turn read
        // back from it would bend a little more every frame. So a turn works on
        // the entity's own rotation, seen through the parent's rotation alone.
        toWorld = glm::mat4(EntityActions::nearestRotation(glm::mat3(toWorld)));
        model = EntityActions::rotationGizmoMatrix(entity.transform, toWorld, glm::vec3(model[3]));
    }

    // ImGuizmo passes over a turn or a scale, its release included, while the
    // mouse is not over this window; a drag begun here may go anywhere. And
    // ImGui puts the mouse at -FLT_MAX when the program's window loses it or
    // the focus; a drag then stays where the mouse was last seen.
    ImGuiContext& context = *ImGui::GetCurrentContext();
    ImGuiWindow* const hovered = context.HoveredWindow;
    const ImVec2 reported = context.IO.MousePos;
    if (ImGui::IsMousePosValid())
    {
        m_lastMouse = reported;
    }
    if (m_isDragging)
    {
        context.HoveredWindow = ImGui::GetCurrentWindow();
        context.IO.MousePos = m_lastMouse;
    }
    ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation, mode,
                         glm::value_ptr(model), nullptr, snap);
    context.HoveredWindow = hovered;
    context.IO.MousePos = reported;

    const bool wasDragging = m_isDragging;
    m_isDragging = ImGuizmo::IsUsing();
    const ImVec2 mouse = m_lastMouse;
    if (m_isDragging && !wasDragging)
    {
        m_start = GizmoDragStart::capture(entity);  // before the first change below
        m_pressedAt = mouse;
        m_hasMouseMoved = false;
    }

    // ImGuizmo moves the matrix in the frame of the release too, though it no
    // longer calls itself in use then. Until the mouse has moved it only adds
    // rounding, which would make an undo step of a plain click.
    m_hasMouseMoved = m_hasMouseMoved || mouse.x != m_pressedAt.x || mouse.y != m_pressedAt.y;
    if ((m_isDragging || wasDragging) && m_hasMouseMoved && entity.getId() == m_start.entityId)
    {
        EntityActions::applyGizmoMatrix(entity.transform, glm::inverse(toWorld) * model, edit);
    }

    if (wasDragging && !m_isDragging)
    {
        if (auto step = makeGizmoDragCommand(scene, m_start))
        {
            history.execute(std::move(step));
        }
        m_start = {};
    }
}

} // namespace Vestige
