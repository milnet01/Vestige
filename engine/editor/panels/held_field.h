// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file held_field.h
/// @brief Lets a panel finish the edit of one entity when another is selected.
#pragma once

#include <imgui.h>

#include <cstdint>

namespace Vestige
{

class Scene;

/// @brief Tells a panel that shows the selected entity which one to draw.
///
/// ImGui gives a field its typed value in the first frame the field is drawn
/// after it was left, and knows the field by an id that every entity shares.
/// A click on another entity leaves the field and changes the selection at
/// once, so the panel must draw the old entity for that one frame, or the value
/// goes to the new one.
class HeldField
{
public:
    /// @brief Call first in the panel's window.
    /// @param selectedId The selected entity; 0 for none.
    /// @return The entity to draw: @a selectedId, or for one frame the entity
    ///         drawn last when one of its fields was still in use.
    std::uint32_t entityToDraw(Scene& scene, std::uint32_t selectedId);

    /// @brief Call last in the same window, once the entity is drawn.
    void endEntity(std::uint32_t drawnId);

private:
    ImGuiID m_field = 0;  ///< The field in use when the panel was last drawn.
    std::uint32_t m_entityId = 0;
    bool m_isFinishing = false;
};

} // namespace Vestige
