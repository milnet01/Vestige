// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gradient_editor_widget.h
/// @brief ImGui widget for editing ColorGradient stops.
#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace Vestige
{

struct ColorGradient;

/// @brief Draws an interactive color gradient editor in ImGui.
///
/// Shows a horizontal gradient bar with draggable color stops. Click a stop
/// to select it and edit its color. Double-click the bar to add a new stop.
/// Right-click a stop to remove it.
///
/// @param label ImGui label/ID for the widget.
/// @param gradient The gradient to edit.
/// @param width Widget width (0 = full available width).
/// @param height Gradient bar height in pixels.
/// @return True if the gradient was modified this frame.
bool drawGradientEditor(const char* label, ColorGradient& gradient,
                        float width = 0.0f, float height = 30.0f);

/// @brief Packs a gradient colour into the 32-bit value ImGui draws with
///        (IM_COL32 order). Each channel is clamped to [0, 1] first, so an
///        HDR or out-of-range stop colour cannot bleed into other channels;
///        NaN counts as 0. `opaque` forces alpha to 255 (stop markers).
std::uint32_t gradientColorToU32(const glm::vec4& color, bool opaque = false);

} // namespace Vestige
