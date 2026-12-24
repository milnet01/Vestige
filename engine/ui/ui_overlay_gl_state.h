// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_overlay_gl_state.h
/// @brief The GL state the 2D UI overlay draws under, set for one scope and
///        restored after it.
#pragma once

#include "renderer/scoped_blend_state.h"

#include <glad/gl.h>

#include <array>

namespace Vestige
{

/// @brief Sets the overlay's GL state for its lifetime: a viewport covering
///        the screen, no scissor or depth test, alpha blending, and no face
///        culling.
///
/// The overlay places its sprites in screen pixels, so a viewport left smaller
/// by an earlier pass would squeeze them and a scissor box would cut them.
///
/// Culling matters (3D_E-0747): the overlay's top-left-origin projection
/// makes every sprite quad clockwise, so the 3D pass's back-face culling,
/// left enabled, discards the whole overlay. Everything set here goes back to
/// what it was on destruction.
class UIOverlayGlState
{
public:
    /// @param width  Width of the framebuffer the overlay covers, in pixels.
    /// @param height Its height.
    UIOverlayGlState(int width, int height)
        : m_blend(true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)
    {
        glGetBooleanv(GL_DEPTH_TEST, &m_depth);
        glGetBooleanv(GL_CULL_FACE, &m_cull);
        glGetBooleanv(GL_SCISSOR_TEST, &m_scissor);
        glGetIntegerv(GL_VIEWPORT, m_viewport.data());

        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, width, height);
    }

    ~UIOverlayGlState()
    {
        restore(GL_DEPTH_TEST, m_depth);
        restore(GL_CULL_FACE, m_cull);
        restore(GL_SCISSOR_TEST, m_scissor);
        glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
    }

    UIOverlayGlState(const UIOverlayGlState&) = delete;
    UIOverlayGlState& operator=(const UIOverlayGlState&) = delete;
    UIOverlayGlState(UIOverlayGlState&&) = delete;
    UIOverlayGlState& operator=(UIOverlayGlState&&) = delete;

private:
    static void restore(GLenum cap, GLboolean wasEnabled)
    {
        if (wasEnabled == GL_TRUE)
        {
            glEnable(cap);
        }
        else
        {
            glDisable(cap);
        }
    }

    ScopedBlendState m_blend;  ///< Restores the blend switch and all four factors.
    GLboolean m_depth   = GL_FALSE;
    GLboolean m_cull    = GL_FALSE;
    GLboolean m_scissor = GL_FALSE;
    std::array<GLint, 4> m_viewport{};  ///< x, y, width, height
};

} // namespace Vestige
