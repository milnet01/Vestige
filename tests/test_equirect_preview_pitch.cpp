// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_equirect_preview_pitch.cpp
/// @brief The editor's HDRI preview (equirect_preview.frag.glsl) tilts the
///        panorama by rotating the view direction, not by shifting latitude
///        and clamping at the pole (review 2026-12-03, C-369).
///
/// Renders the shipped vertex + fragment shaders over a 4 x 4 equirect map
/// whose red channel names the latitude row and green the longitude column,
/// then reads single pixels back.
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "shader_parity_helpers.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

namespace Vestige::Test
{

namespace
{

constexpr int kMapSize = 4;     // equirect map: 4 longitude columns x 4 latitude rows
constexpr int kTarget = 16;     // preview image, kTarget x kTarget
constexpr float kPi = 3.14159265359f;

GLuint compileStage(GLenum stage, const std::string& src)
{
    GLuint sh = glCreateShader(stage);
    const char* p = src.c_str();
    glShaderSource(sh, 1, &p, nullptr);
    glCompileShader(sh);
    GLint ok = GL_FALSE;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[2048] = {0};
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        ADD_FAILURE() << "shader compile failed:\n" << log;
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

GLuint linkPreviewProgram()
{
    GLuint vs = compileStage(GL_VERTEX_SHADER, readShaderFile("equirect_preview.vert.glsl"));
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, readShaderFile("equirect_preview.frag.glsl"));
    if (!vs || !fs)
    {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        ADD_FAILURE() << "program link failed";
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

/// The preview's tonemap (Reinhard then gamma 2.2) at exposure 0.
float tonemap(float v)
{
    return std::pow(v / (v + 1.0f), 1.0f / 2.2f);
}

/// Which texel value (1..kMapSize) a tonemapped channel came from.
int texelIndexFrom(float channel)
{
    int best = 0;
    float bestErr = 1.0e9f;
    for (int i = 1; i <= kMapSize; ++i)
    {
        const float err = std::abs(tonemap(static_cast<float>(i)) - channel);
        if (err < bestErr)
        {
            bestErr = err;
            best = i;
        }
    }
    return best;
}

/// Renders the preview with the given yaw and pitch; returns the RGBA pixels,
/// bottom row first.
std::vector<glm::vec4> renderPreview(GLuint prog, float yaw, float pitch)
{
    // Texel (column c, row r) = (c + 1, r + 1); row 0 is the south pole band.
    std::vector<float> texels;
    for (int r = 0; r < kMapSize; ++r)
    {
        for (int c = 0; c < kMapSize; ++c)
        {
            texels.push_back(static_cast<float>(c + 1));
            texels.push_back(static_cast<float>(r + 1));
            texels.push_back(0.0f);
            texels.push_back(1.0f);
        }
    }

    ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT

    GLuint map = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &map);
    glTextureStorage2D(map, 1, GL_RGBA32F, kMapSize, kMapSize);
    glTextureSubImage2D(map, 0, 0, 0, kMapSize, kMapSize, GL_RGBA, GL_FLOAT, texels.data());
    glTextureParameteri(map, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(map, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(map, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(map, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    GLuint target = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &target);
    glTextureStorage2D(target, 1, GL_RGBA32F, kTarget, kTarget);
    GLuint fbo = 0;
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, target, 0);
    GLuint vao = 0;
    glCreateVertexArrays(1, &vao);

    std::vector<glm::vec4> out;
    if (glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, kTarget, kTarget);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glUseProgram(prog);
        glBindTextureUnit(0, map);
        glUniform1i(glGetUniformLocation(prog, "u_equirectMap"), 0);
        glUniform1f(glGetUniformLocation(prog, "u_exposure"), 0.0f);
        glUniform1f(glGetUniformLocation(prog, "u_yaw"), yaw);
        glUniform1f(glGetUniformLocation(prog, "u_pitch"), pitch);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        out.resize(static_cast<size_t>(kTarget) * kTarget);
        glReadPixels(0, 0, kTarget, kTarget, GL_RGBA, GL_FLOAT, out.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
    }

    glDeleteVertexArrays(1, &vao);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &target);
    glDeleteTextures(1, &map);
    return out;
}

glm::vec4 pixelAt(const std::vector<glm::vec4>& img, int x, int y)
{
    return img[static_cast<size_t>(y) * kTarget + static_cast<size_t>(x)];
}

}  // namespace

class EquirectPreviewPitchTest : public GLTestFixture {};

// Tilting up by 60 degrees turns the view over the north pole: a pixel near
// the top of the preview, about 84 degrees up, now looks about 36 degrees up
// on the far side of the pole. The old latitude shift clamped it to the pole
// band (row 4), smearing the top of the preview.
TEST_F(EquirectPreviewPitchTest, PitchRotatesOverThePoleInsteadOfClamping)
{
    GLuint prog = linkPreviewProgram();
    ASSERT_NE(prog, 0u);
    const auto img = renderPreview(prog, 0.0f, kPi / 3.0f);
    glDeleteProgram(prog);
    ASSERT_EQ(img.size(), static_cast<size_t>(kTarget) * kTarget);

    const glm::vec4 top = pixelAt(img, kTarget / 2, kTarget - 1);
    EXPECT_EQ(texelIndexFrom(top.g), 3) << "latitude row (1 = south pole band, 4 = north)";

    // The centre pixel looks 60 degrees up: the north band either way.
    EXPECT_EQ(texelIndexFrom(pixelAt(img, kTarget / 2, kTarget / 2).g), 4);
}

// No tilt: the preview is the map itself, row for row.
TEST_F(EquirectPreviewPitchTest, ZeroPitchShowsTheMapUnchanged)
{
    GLuint prog = linkPreviewProgram();
    ASSERT_NE(prog, 0u);
    const auto img = renderPreview(prog, 0.0f, 0.0f);
    glDeleteProgram(prog);
    ASSERT_EQ(img.size(), static_cast<size_t>(kTarget) * kTarget);

    for (int y = 0; y < kTarget; ++y)
    {
        const int expectedRow = y * kMapSize / kTarget + 1;
        EXPECT_EQ(texelIndexFrom(pixelAt(img, 1, y).g), expectedRow) << "y=" << y;
    }
}

// Yaw still turns the panorama: the centre pixel looks about 11 degrees east
// of the map's middle, in the third column, and a quarter turn moves it on by one.
TEST_F(EquirectPreviewPitchTest, YawTurnsThePanorama)
{
    GLuint prog = linkPreviewProgram();
    ASSERT_NE(prog, 0u);
    const auto still = renderPreview(prog, 0.0f, 0.0f);
    const auto turned = renderPreview(prog, kPi / 2.0f, 0.0f);
    glDeleteProgram(prog);
    ASSERT_EQ(still.size(), static_cast<size_t>(kTarget) * kTarget);
    ASSERT_EQ(turned.size(), still.size());

    EXPECT_EQ(texelIndexFrom(pixelAt(still, kTarget / 2, kTarget / 2).r), 3);
    EXPECT_EQ(texelIndexFrom(pixelAt(turned, kTarget / 2, kTarget / 2).r), 4);
}

}  // namespace Vestige::Test
