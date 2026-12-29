// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_grass_blade.cpp
/// @brief G1 — Rule-7 parity + invariants for the GL-free grass blade-vertex mirror
///        (design docs/phases/phase_10_meadow_gpu_grass_design.md §5.1/§8).
///
/// `grassBladeVertex` is the CPU hand-mirror of `grass.vert.glsl`'s Bézier-ribbon
/// generator. These tests pin the STATIC blade contract the GLSL must also honour:
/// the strip endpoints sit on the curve (row 0 = root/P0, tip = P2), the width tapers
/// monotonically to ~0 at the tip, the base pair spans the seed width, and the tip is a
/// single point. The last test draws a blade with the shader itself and compares
/// every vertex.

#include "environment/grass_blade.h"
#include "environment/grass_clump.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "shader_parity_helpers.h"

#include <glad/gl.h>

#include <gtest/gtest.h>

#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>

#include <array>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{
// A deliberately non-trivial seed (off-origin root, non-axis facing) so a formula
// divergence in the GLSL can't hide behind a symmetric special case.
GrassBlade makeSeed()
{
    GrassBlade b;
    b.rootPos = glm::vec3(2.0f, 0.5f, -3.0f);
    b.height = 1.2f;
    b.facingAngle = 0.7f;
    b.lean = 0.3f;
    b.width = 0.08f;
    b.hash = 0u;
    return b;
}

constexpr int N = 7;  // near-LOD segment count → 2N+1 = 15 strip verts.

void expectVec3Near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-5f)
{
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}
} // namespace

// The std430 packing contract G1's Verify depends on (design §5.5).
TEST(GrassBlade, SeedIsThirtyTwoBytes_G1)
{
    EXPECT_EQ(sizeof(GrassBlade), 32u);
}

// Bézier passes through its endpoints (P0 at t=0, P2 at t=1) — not P1.
TEST(GrassBlade, BezierHitsEndpointsNotMidControl_G1)
{
    const glm::vec3 p0(0.0f), p1(0.0f, 1.0f, 0.0f), p2(0.3f, 1.0f, 0.0f);
    expectVec3Near(grassBezier(p0, p1, p2, 0.0f), p0);
    expectVec3Near(grassBezier(p0, p1, p2, 1.0f), p2);
    // At t=0.5 the curve is pulled toward P1 but does NOT reach it.
    const glm::vec3 mid = grassBezier(p0, p1, p2, 0.5f);
    EXPECT_GT(glm::length(mid - p1), 0.1f);
}

// Row 0 is the blade base: its left/right midpoint sits exactly on the curve at P0 = root.
TEST(GrassBlade, BaseRowMidpointIsRoot_G1)
{
    const GrassBlade b = makeSeed();
    const glm::vec3 left = grassBladeVertex(b, 0, -1, N);
    const glm::vec3 right = grassBladeVertex(b, 0, +1, N);
    expectVec3Near((left + right) * 0.5f, b.rootPos);
}

// The base pair spans exactly the seed's full width.
TEST(GrassBlade, BaseRowSpansSeedWidth_G1)
{
    const GrassBlade b = makeSeed();
    const glm::vec3 left = grassBladeVertex(b, 0, -1, N);
    const glm::vec3 right = grassBladeVertex(b, 0, +1, N);
    EXPECT_NEAR(glm::length(right - left), b.width, 1e-5f);
}

// The tip row is a single centred point at P2 — `side` must not move it (width→0).
TEST(GrassBlade, TipIsSinglePointAtP2_G1)
{
    const GrassBlade b = makeSeed();
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 dir(std::cos(b.facingAngle), 0.0f, std::sin(b.facingAngle));
    const glm::vec3 p2 = b.rootPos + up * b.height + dir * (b.height * b.lean);

    const glm::vec3 tipL = grassBladeVertex(b, N, -1, N);
    const glm::vec3 tipR = grassBladeVertex(b, N, +1, N);
    expectVec3Near(tipL, tipR);   // side is a no-op at the tip
    expectVec3Near(tipL, p2);     // and it sits on the curve endpoint
}

// Width tapers strictly monotonically down the blade, reaching ~0 at the tip.
TEST(GrassBlade, WidthTapersMonotonicallyToZero_G1)
{
    const GrassBlade b = makeSeed();
    float prev = grassBladeWidth(b.width, 0.0f);
    EXPECT_NEAR(prev, b.width, 1e-6f);
    for (int row = 1; row <= N; ++row)
    {
        const float t = static_cast<float>(row) / static_cast<float>(N);
        const float w = grassBladeWidth(b.width, t);
        EXPECT_LT(w, prev);       // strictly decreasing
        prev = w;
    }
    EXPECT_NEAR(prev, 0.0f, 1e-6f);  // ~0 at the tip
}

// The generator honours the 2N+1 strip layout: rows advance up the curve monotonically
// in height (the blade grows upward from base to tip).
TEST(GrassBlade, RowsAscendFromBaseToTip_G1)
{
    const GrassBlade b = makeSeed();
    float prevY = grassBladeVertex(b, 0, -1, N).y;
    for (int row = 1; row <= N; ++row)
    {
        const float y = grassBladeVertex(b, row, -1, N).y;
        EXPECT_GT(y, prevY);  // upward Bézier with a positive-height P1
        prevY = y;
    }
}

class GrassBladeShaderTest : public Vestige::Test::GLTestFixture
{
protected:
    /// Links grass.vert.glsl alone, keeping the v_worldPos of every vertex.
    static GLuint linkGenerator()
    {
        const std::string source = Vestige::Test::readShaderFile("grass.vert.glsl");
        const char* text = source.c_str();
        const GLuint shader = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(shader, 1, &text, nullptr);
        glCompileShader(shader);
        const GLuint program = glCreateProgram();
        glAttachShader(program, shader);
        const char* kept = "v_worldPos";
        glTransformFeedbackVaryings(program, 1, &kept, GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(program);
        glDeleteShader(shader);
        GLint isLinked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &isLinked);
        EXPECT_EQ(isLinked, GL_TRUE);
        return program;
    }

    template <typename T>
    static GLuint bufferOf(const std::vector<T>& data)
    {
        GLuint buffer = 0;
        glCreateBuffers(1, &buffer);
        glNamedBufferStorage(buffer, static_cast<GLsizeiptr>(data.size() * sizeof(T)), data.data(),
                             0);
        return buffer;
    }
};

// A blade close by, in still air and outside any tussock, is the bare generator.
TEST_F(GrassBladeShaderTest, TheShadersBladeIsTheCpuBlade)
{
    const GLuint program = linkGenerator();
    const auto at = [program](const char* name) { return glGetUniformLocation(program, name); };
    const glm::mat4 identity(1.0f);
    glProgramUniformMatrix4fv(program, at("u_viewProjection"), 1, GL_FALSE, &identity[0][0]);
    glProgramUniformMatrix4fv(program, at("u_view"), 1, GL_FALSE, &identity[0][0]);
    glProgramUniform1i(program, at("u_segments"), N);
    glProgramUniform1ui(program, at("u_baseOffset"), 1u);
    glProgramUniform1f(program, at("u_clumpStrength"), 0.0f);
    glProgramUniform3f(program, at("u_cameraPos"), 0.0f, 1.0f, 0.0f);
    glProgramUniform1f(program, at("u_chunkCount"), 1.0f);
    glProgramUniform1f(program, at("u_lodNearMid"), 20.0f);
    glProgramUniform1f(program, at("u_lodMidFar"), 40.0f);
    glProgramUniform1f(program, at("u_lodBandWidth"), 5.0f);
    glProgramUniform1f(program, at("u_lodNearFrac"), 1.0f);
    glProgramUniform1f(program, at("u_lodMidFrac"), 0.5f);
    glProgramUniform1f(program, at("u_lodFarFrac"), 0.2f);
    glProgramUniform1f(program, at("u_lodCullDist"), 80.0f);
    glProgramUniform1f(program, at("u_lodRankBand"), 0.1f);
    glProgramUniform1f(program, at("u_pixelAngle"), 0.0f);
    glProgramUniform1f(program, at("u_time"), 3.0f);
    glProgramUniform2f(program, at("u_windDir"), 1.0f, 0.0f);
    glProgramUniform1f(program, at("u_windStrength"), 0.0f);

    constexpr int VERTICES = 2 * N + 1;
    const GrassBlade seed = makeSeed();
    const GLuint blades = bufferOf(std::vector<GrassBlade>{GrassBlade{}, seed});
    const GLuint clumps = bufferOf(std::vector<GrassClumpGpu>(2));
    const GLuint captured = bufferOf(std::vector<float>(VERTICES * 3, -1.0f));
    GLuint vao = 0;
    glCreateVertexArrays(1, &vao);

    glUseProgram(program);
    glBindVertexArray(vao);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, blades);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, clumps);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, captured);
    glEnable(GL_RASTERIZER_DISCARD);
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS, 0, VERTICES);
        glEndTransformFeedback();
    }
    glDisable(GL_RASTERIZER_DISCARD);
    std::array<float, VERTICES * 3> drawn{};
    glGetNamedBufferSubData(captured, 0, static_cast<GLsizeiptr>(sizeof(drawn)), drawn.data());

    for (int v = 0; v < VERTICES; ++v)
    {
        SCOPED_TRACE(v);
        const size_t i = static_cast<size_t>(v) * 3;
        const int row = v / 2;  // the odd one out, the tip, is row N
        const int side = v % 2 == 0 ? -1 : 1;
        expectVec3Near(glm::vec3(drawn[i], drawn[i + 1], drawn[i + 2]),
                       grassBladeVertex(seed, row, side, N));
    }

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &captured);
    glDeleteBuffers(1, &clumps);
    glDeleteBuffers(1, &blades);
    glDeleteProgram(program);
}
