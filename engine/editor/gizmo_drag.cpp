// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gizmo_drag.cpp
/// @brief GizmoDrag implementation.
#include "editor/gizmo_drag.h"
#include "editor/command_history.h"
#include "editor/entity_actions.h"
#include "renderer/camera.h"
#include "scene/camera_2d_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "systems/scene_2d_runtime.h"

#include <glm/gtc/matrix_transform.hpp>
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

/// Makes ImGuizmo call no handle held. It lets go by itself only when the
/// operation the drag began with is drawn at the release.
void forgetHandle()
{
    ImGuizmo::Enable(false);
    ImGuizmo::Enable(true);
}

}  // namespace

GizmoView gizmoViewOf(const Scene& scene, const Entity& entity, const Camera& camera,
                      float aspectRatio)
{
    if (isIn2DPart(entity))
    {
        if (const auto view2D = findCamera2DView(scene, aspectRatio))
        {
            // The same picture from far in front: ImGuizmo works from where the
            // eye is, and a 2D camera's is in the plane of what it looks at.
            constexpr float EYE_DISTANCE = 1000.0f;
            const glm::mat4 back = glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, -EYE_DISTANCE});
            const glm::mat4 depth = glm::scale(glm::mat4(1.0f), {1.0f, 1.0f, 1.0f / EYE_DISTANCE});
            return {back * view2D->view, view2D->projection * depth * glm::inverse(back), true};
        }
    }
    // The standard projection: ImGuizmo does not know reverse-Z.
    return {camera.getViewMatrix(), camera.getCullingProjectionMatrix(aspectRatio), false};
}

void GizmoDrag::draw(Scene& scene, Entity& entity, const Camera& camera, const ImVec2& min,
                     const ImVec2& max, ImGuizmo::OPERATION operation, ImGuizmo::MODE mode,
                     const float* snap, CommandHistory& history)
{
    const ImVec2 size(max.x - min.x, max.y - min.y);
    const GizmoView seenIn = gizmoViewOf(scene, entity, camera, size.x / size.y);
    ImGuizmo::SetOrthographic(seenIn.isOrthographic);
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(min.x, min.y, size.x, size.y);
    update(scene, entity, seenIn, operation, mode, snap, history);
}

void GizmoDrag::holdView(Scene& scene)
{
    releaseView();
    scene.forEachEntity([this](Entity& e)
    {
        if (auto* camera = e.getComponent<Camera2DComponent>())
        {
            m_heldCentres.push_back(std::make_shared<const glm::vec2>(camera2DCentre(*camera)));
            camera->heldAt = m_heldCentres.back();
        }
    });
}

void GizmoDrag::releaseView()
{
    m_heldCentres.clear();
}

void GizmoDrag::selectionLost()
{
    releaseView();
    forgetHandle();
}

void GizmoDrag::update(Scene& scene, Entity& entity, const GizmoView& seenIn,
                       ImGuizmo::OPERATION operation, ImGuizmo::MODE mode, const float* snap,
                       CommandHistory& history)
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
    ImGuizmo::Manipulate(glm::value_ptr(seenIn.view), glm::value_ptr(seenIn.projection),
                         operation, mode, glm::value_ptr(model), nullptr, snap);
    context.HoveredWindow = hovered;
    context.IO.MousePos = reported;

    if (ImGuizmo::IsUsing() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        forgetHandle();  // the operation was changed during the drag
    }

    const bool wasDragging = m_isDragging;
    m_isDragging = ImGuizmo::IsUsing();
    const ImVec2 mouse = m_lastMouse;
    if (m_isDragging && !wasDragging)
    {
        m_start = GizmoDragStart::capture(entity);  // before the first change below
        m_pressedAt = mouse;
        m_hasMouseMoved = false;
        if (seenIn.isOrthographic)
        {
            // The object may be the camera, or hold it. If the view went along,
            // the mouse would point further on every frame, and it would run away.
            holdView(scene);
        }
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
        releaseView();
    }
}

} // namespace Vestige
