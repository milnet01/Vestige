// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_design_canvas.h
/// @brief How the menu screens' fixed 1920x1080 canvas maps to the window.
#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

namespace Vestige
{

/// @brief The size every menu screen is laid out on, whatever the window.
constexpr int kDesignCanvasWidth  = 1920;
constexpr int kDesignCanvasHeight = 1080;

/// @brief The largest text scale a menu is laid out at: above it Settings has
///        no room for its sidebar, its footer and two rows of controls.
constexpr float kLargestMenuTextScale = 3.4f;

/// @brief Places the design canvas in a window: as large as fits, keeping its
///        shape, centred. Drawing (`projection`) and mouse input (`toCanvas`)
///        both go through it, so a click lands on what is drawn there.
///
/// Default-constructed it changes nothing: one canvas pixel per window pixel.
struct UIDesignMapping
{
    float     scale = 1.0f;          ///< Window pixels per canvas pixel.
    glm::vec2 offset{0.0f, 0.0f};    ///< Window position of the canvas's top-left corner.

    static UIDesignMapping forWindow(int windowWidth, int windowHeight)
    {
        UIDesignMapping m;
        if (windowWidth <= 0 || windowHeight <= 0)
        {
            return m;  // minimised: nothing is drawn or clicked
        }
        const glm::vec2 window(windowWidth, windowHeight);
        const glm::vec2 canvas(kDesignCanvasWidth, kDesignCanvasHeight);
        m.scale  = std::min(window.x / canvas.x, window.y / canvas.y);
        m.offset = (window - canvas * m.scale) * 0.5f;
        return m;
    }

    glm::vec2 toCanvas(const glm::vec2& windowPoint) const { return (windowPoint - offset) / scale; }
    glm::vec2 toWindow(const glm::vec2& canvasPoint) const { return canvasPoint * scale + offset; }

    /// @brief Draws canvas coordinates into a viewport covering the whole
    ///        window. What lies outside the canvas still shows, in the bars
    ///        beside it.
    glm::mat4 projection(int windowWidth, int windowHeight) const
    {
        const glm::vec2 topLeft     = toCanvas({0.0f, 0.0f});
        const glm::vec2 bottomRight = toCanvas({windowWidth, windowHeight});
        return glm::ortho(topLeft.x, bottomRight.x, bottomRight.y, topLeft.y, -1.0f, 1.0f);
    }

    /// @brief What a menu's theme is enlarged by, on top of the player's
    ///        interface scale @a textScale, so that text on a canvas shrunk
    ///        into a small window keeps the size it has at 1920x1080. Stops at
    ///        `kLargestMenuTextScale`; past that the text shrinks with the window.
    float textEnlargement(float textScale) const
    {
        if (scale >= 1.0f)
        {
            return 1.0f;
        }
        return std::max(1.0f, std::min(1.0f / scale, kLargestMenuTextScale / textScale));
    }
};

} // namespace Vestige
