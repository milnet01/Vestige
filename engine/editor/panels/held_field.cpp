// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file held_field.cpp
/// @brief HeldField implementation.
#include "editor/panels/held_field.h"

#include "scene/scene.h"

#include <imgui_internal.h>

#include <utility>

namespace Vestige
{

std::uint32_t HeldField::entityToDraw(Scene& scene, std::uint32_t selectedId)
{
    const ImGuiID field = std::exchange(m_field, 0);
    m_isFinishing = field != 0 && m_entityId != selectedId
                    && scene.findEntityById(m_entityId) != nullptr;
    if (!m_isFinishing)
    {
        return selectedId;
    }
    if (ImGui::GetActiveID() == field)
    {
        ImGui::ClearActiveID();  // selected without a click, so nothing left the field
    }
    return m_entityId;
}

void HeldField::endEntity(std::uint32_t drawnId)
{
    const ImGuiContext& context = *ImGui::GetCurrentContext();
    const bool isFieldHere = context.ActiveId != 0 && context.ActiveIdWindow != nullptr
                             && context.ActiveIdWindow->RootWindow
                                    == ImGui::GetCurrentWindow()->RootWindow;
    m_entityId = drawnId;
    m_field = isFieldHere && !m_isFinishing ? context.ActiveId : 0;
}

} // namespace Vestige
