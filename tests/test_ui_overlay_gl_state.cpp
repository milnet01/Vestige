// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ui_overlay_gl_state.cpp
/// @brief The UI overlay draws whatever GL state the 3D pass left behind
///        (3D_E-0747), and puts all of that state back afterwards.

#include "gl_test_fixture.h"

#include "ui/sprite_batch_renderer.h"
#include "ui/ui_overlay_gl_state.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <array>
#include <string>

using Vestige::Test::GLTestFixture;

namespace
{

class UIOverlayGlStateTest : public GLTestFixture {};

/// The switches and values the overlay changes, as GL holds them.
struct GlState
{
    GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean blend = glIsEnabled(GL_BLEND);
    GLboolean cull = glIsEnabled(GL_CULL_FACE);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    std::array<GLint, 4> blendFactors = {
        integer(GL_BLEND_SRC_RGB), integer(GL_BLEND_DST_RGB),
        integer(GL_BLEND_SRC_ALPHA), integer(GL_BLEND_DST_ALPHA)};
    std::array<GLint, 4> viewport = viewportNow();

    static GLint integer(GLenum name)
    {
        GLint value = 0;
        glGetIntegerv(name, &value);
        return value;
    }

    static std::array<GLint, 4> viewportNow()
    {
        std::array<GLint, 4> v{};
        glGetIntegerv(GL_VIEWPORT, v.data());
        return v;
    }
};

void setSwitches(bool on)
{
    for (const GLenum cap : {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST})
    {
        if (on)
        {
            glEnable(cap);
        }
        else
        {
            glDisable(cap);
        }
    }
}

} // namespace

TEST_F(UIOverlayGlStateTest, EveryStateItSetsComesBackAfterwards)
{
    const GlState original;
    for (const bool on : {true, false})
    {
        SCOPED_TRACE(on ? "switches on before" : "switches off before");
        setSwitches(on);
        glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE_MINUS_DST_ALPHA);
        glViewport(3, 5, 7, 9);
        const GlState before;
        {
            const Vestige::UIOverlayGlState overlay(32, 24);
            const GlState during;
            EXPECT_EQ(during.depth, GL_FALSE);
            EXPECT_EQ(during.blend, GL_TRUE);
            EXPECT_EQ(during.cull, GL_FALSE);
            EXPECT_EQ(during.scissor, GL_FALSE);
            EXPECT_EQ(during.blendFactors[0], GL_SRC_ALPHA);
            EXPECT_EQ(during.blendFactors[1], GL_ONE_MINUS_SRC_ALPHA);
            EXPECT_EQ(during.viewport, (std::array<GLint, 4>{0, 0, 32, 24}));
        }
        const GlState after;
        EXPECT_EQ(after.depth, before.depth);
        EXPECT_EQ(after.blend, before.blend);
        EXPECT_EQ(after.cull, before.cull);
        EXPECT_EQ(after.scissor, before.scissor);
        EXPECT_EQ(after.blendFactors, before.blendFactors);
        EXPECT_EQ(after.viewport, before.viewport);
    }

    setSwitches(false);
    glBlendFuncSeparate(static_cast<GLenum>(original.blendFactors[0]),
                        static_cast<GLenum>(original.blendFactors[1]),
                        static_cast<GLenum>(original.blendFactors[2]),
                        static_cast<GLenum>(original.blendFactors[3]));
    glViewport(original.viewport[0], original.viewport[1],
               original.viewport[2], original.viewport[3]);
}

TEST_F(UIOverlayGlStateTest, SpriteDrawsWithCullingLeftOn)
{
    constexpr int W = 32;
    constexpr int H = 32;

    Vestige::SpriteBatchRenderer batch;
    ASSERT_TRUE(batch.initialize(std::string(VESTIGE_FONT_DIR) + "/.."));

    GLuint tex = 0;
    GLuint fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    ASSERT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER), GLenum(GL_FRAMEBUFFER_COMPLETE));
    glViewport(0, 0, W, H);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_CULL_FACE);  // as the 3D pass leaves it
    {
        const Vestige::UIOverlayGlState overlay(W, H);
        batch.begin(W, H);
        batch.drawQuad({0.0f, 0.0f}, {static_cast<float>(W), static_cast<float>(H)},
                       glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
        batch.end();
    }

    std::array<unsigned char, 4> px{};
    glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    EXPECT_GT(px[0], 250) << "the quad was culled: the overlay drew nothing";
    EXPECT_LT(px[1], 5);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glDisable(GL_CULL_FACE);
}
