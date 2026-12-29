// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gi_probe_gpu.cpp
/// @brief Phase 13 G1 (world-space GI) — headless GPU verification of the RSM
///        flux attachment. Runs on the GL test fixture's hidden 4.5-core context.
///
/// Covers the G1 gate (design §4 G1, §8):
///   * The shadow shaders that now write flux actually COMPILE + LINK
///     (shadow_depth, point_shadow_depth, foliage_shadow) — the att-0 flux output
///     and the new albedo/light uniforms must not break the depth pass.
///   * Flux readback matches the CPU reference: the production GLSL
///     `giRsmFluxDirectional` is extracted verbatim, and the point shadow
///     fragment shader is run whole; each is pinned against its CPU twin in
///     gi_probe_math.h, so they cannot drift (CLAUDE.md Rule 7).
///   * The CSM + point shadow FBOs are COMPLETE with the RGBA16F flux colour
///     attachment bound (depth + colour) when writeFlux is set, and depth-only
///     with no flux texture by default.

#include "gl_test_fixture.h"
#include "shader_parity_helpers.h"

#include "renderer/cascaded_shadow_map.h"
#include "renderer/gi_probe_math.h"
#include "renderer/point_shadow_map.h"
#include "renderer/shader.h"

#include <gtest/gtest.h>

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <array>
#include <limits>
#include <string>

namespace Vestige::Test
{

class GiProbeGpuTest : public GLTestFixture {};

// -----------------------------------------------------------------------------
// Shader compilation — the flux-writing shadow shaders must compile + link.
// -----------------------------------------------------------------------------

TEST_F(GiProbeGpuTest, ShadowFluxShadersCompileAndLink)
{
    const std::string dir = std::string(VESTIGE_SHADER_DIR) + "/";

    Shader csm;
    EXPECT_TRUE(csm.loadFromFiles(dir + "shadow_depth.vert.glsl",
                                  dir + "shadow_depth.frag.glsl"))
        << "shadow_depth (directional RSM flux) failed to compile/link";

    Shader point;
    EXPECT_TRUE(point.loadFromFiles(dir + "point_shadow_depth.vert.glsl",
                                    dir + "point_shadow_depth.frag.glsl"))
        << "point_shadow_depth (point RSM flux) failed to compile/link";

    Shader foliage;
    EXPECT_TRUE(foliage.loadFromFiles(dir + "foliage_shadow.vert.glsl",
                                      dir + "foliage_shadow.frag.glsl"))
        << "foliage_shadow (foliage RSM flux) failed to compile/link";
}

// -----------------------------------------------------------------------------
// Cut-out shadows (C-034 sibling C-052): the real shadow fragment shaders discard
// cut-out texels. Alpha = u_baseColorAlpha * texture alpha, as in the scene pass.
// -----------------------------------------------------------------------------

namespace
{

GLuint compileStage(GLenum type, const std::string& src)
{
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok == GL_FALSE)
    {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        ADD_FAILURE() << "shader compile failed: " << log;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

/// Supplies every varying the two shadow fragment shaders read.
const char* const kPassThroughVert =
    "#version 450 core\n"
    "out vec3 v_fragPosition;\n"
    "out vec3 v_worldNormal;\n"
    "out vec2 v_texCoord;\n"
    "void main()\n"
    "{\n"
    "    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "    v_fragPosition = vec3(0.0, 0.0, 1.0);\n"
    "    v_worldNormal = vec3(0.0, 0.0, 1.0);\n"
    "    v_texCoord = vec2(0.5);\n"
    "}\n";

struct CutoutCase
{
    float texAlpha;
    float baseAlpha;
    bool mask;
    float cutoff;
};

/// Snapshots the GL state a one-draw pass changes and restores it when it goes
/// out of scope: later tests share this GL context.
struct ScopedPassState
{
    std::array<GLint, 4> viewport{};
    GLint drawFbo = 0;
    GLint readFbo = 0;
    GLint program = 0;
    GLint depthFunc = GL_LESS;
    GLboolean depthMask = GL_TRUE;
    std::array<GLboolean, 4> colorMask{};
    const GLboolean cullFace = glIsEnabled(GL_CULL_FACE);
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean scissorTest = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean depthTest = glIsEnabled(GL_DEPTH_TEST);

    ScopedPassState()
    {
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        glGetBooleanv(GL_COLOR_WRITEMASK, colorMask.data());
    }

    ~ScopedPassState()
    {
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFbo));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFbo));
        glUseProgram(static_cast<GLuint>(program));
        glDepthFunc(static_cast<GLenum>(depthFunc));
        glDepthMask(depthMask);
        glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
        setCap(GL_CULL_FACE, cullFace);
        setCap(GL_BLEND, blend);
        setCap(GL_SCISSOR_TEST, scissorTest);
        setCap(GL_DEPTH_TEST, depthTest);
    }

    ScopedPassState(const ScopedPassState&) = delete;
    ScopedPassState& operator=(const ScopedPassState&) = delete;

    static void setCap(GLenum cap, GLboolean on)
    {
        if (on == GL_TRUE)
        {
            glEnable(cap);
        }
        else
        {
            glDisable(cap);
        }
    }
};

/// Renders one full-target triangle through the real fragment shader and returns
/// the depth at the centre: 1.0 (the clear value) when every fragment discarded.
float renderShadowDepth(const std::string& fragFile, const CutoutCase& c)
{
    constexpr int kSize = 4;
    GLuint prog = 0;
    GLuint vs = compileStage(GL_VERTEX_SHADER, kPassThroughVert);
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, readShaderFile(fragFile));
    if (vs == 0 || fs == 0)
    {
        return -1.0f;
    }
    prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE)
    {
        ADD_FAILURE() << fragFile << " failed to link";
        glDeleteProgram(prog);
        return -1.0f;
    }

    GLuint albedoTex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &albedoTex);
    glTextureStorage2D(albedoTex, 1, GL_RGBA8, 1, 1);
    const unsigned char texel[4] = {255, 255, 255,
        static_cast<unsigned char>(c.texAlpha * 255.0f + 0.5f)};
    glTextureSubImage2D(albedoTex, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glTextureParameteri(albedoTex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(albedoTex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    GLuint depthTex = 0;
    GLuint colorTex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &depthTex);
    glTextureStorage2D(depthTex, 1, GL_DEPTH_COMPONENT32F, kSize, kSize);
    glCreateTextures(GL_TEXTURE_2D, 1, &colorTex);
    glTextureStorage2D(colorTex, 1, GL_RGBA16F, kSize, kSize);
    GLuint fbo = 0;
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_DEPTH_ATTACHMENT, depthTex, 0);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, colorTex, 0);
    const GLenum drawBuf = GL_COLOR_ATTACHMENT0;
    glNamedFramebufferDrawBuffers(fbo, 1, &drawBuf);

    float result = -1.0f;
    if (glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
        const ScopedPassState restore;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, kSize, kSize);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        const float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        const float clearDepth = 1.0f;
        glClearNamedFramebufferfv(fbo, GL_COLOR, 0, clearColor);
        glClearNamedFramebufferfv(fbo, GL_DEPTH, 0, &clearDepth);

        glUseProgram(prog);
        glBindTextureUnit(0, albedoTex);
        glProgramUniform1i(prog, glGetUniformLocation(prog, "u_diffuseTexture"), 0);
        glProgramUniform1i(prog, glGetUniformLocation(prog, "u_hasTexture"), 1);
        glProgramUniform3f(prog, glGetUniformLocation(prog, "u_albedoFactor"), 1.0f, 1.0f, 1.0f);
        glProgramUniform1i(prog, glGetUniformLocation(prog, "u_alphaMask"), c.mask ? 1 : 0);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_alphaCutoff"), c.cutoff);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_baseColorAlpha"), c.baseAlpha);
        glProgramUniform3f(prog, glGetUniformLocation(prog, "u_lightRadiance"), 1.0f, 1.0f, 1.0f);
        glProgramUniform3f(prog, glGetUniformLocation(prog, "u_lightDir"), 0.0f, 0.0f, -1.0f);
        glProgramUniform3f(prog, glGetUniformLocation(prog, "u_lightPos"), 0.0f, 0.0f, 0.0f);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_farPlane"), 4.0f);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_attConstant"), 1.0f);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_attLinear"), 0.0f);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_attQuadratic"), 0.0f);

        GLuint vao = 0;
        glCreateVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glDeleteVertexArrays(1, &vao);

        glNamedFramebufferReadBuffer(fbo, GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glReadPixels(kSize / 2, kSize / 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &result);
    }
    else
    {
        ADD_FAILURE() << "cut-out test FBO incomplete";
    }

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &depthTex);
    glDeleteTextures(1, &colorTex);
    glDeleteTextures(1, &albedoTex);
    glDeleteProgram(prog);
    return result;
}

/// Vertex stage that hands the real point-shadow fragment shader a chosen world
/// position and normal on every fragment.
const char* const kFluxVert =
    "#version 450 core\n"
    "uniform vec3 u_testFragPos;\n"
    "uniform vec3 u_testNormal;\n"
    "out vec3 v_fragPosition;\n"
    "out vec3 v_worldNormal;\n"
    "out vec2 v_texCoord;\n"
    "void main()\n"
    "{\n"
    "    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "    v_fragPosition = u_testFragPos;\n"
    "    v_worldNormal = u_testNormal;\n"
    "    v_texCoord = vec2(0.5);\n"
    "}\n";

struct PointFluxCase
{
    glm::vec3 albedo;
    glm::vec3 radiance;
    glm::vec3 worldPos;
    glm::vec3 normal;
    glm::vec3 lightPos;
    float kc, kl, kq;
};

/// Runs the real point_shadow_depth.frag.glsl on one fragment and returns the flux
/// it writes to colour attachment 0 (NaN on a setup failure).
glm::vec4 renderPointFlux(const PointFluxCase& c)
{
    constexpr int kSize = 4;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    GLuint vs = compileStage(GL_VERTEX_SHADER, kFluxVert);
    GLuint fs = compileStage(GL_FRAGMENT_SHADER,
                             readShaderFile("point_shadow_depth.frag.glsl"));
    if (vs == 0 || fs == 0)
    {
        return glm::vec4(nan);
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE)
    {
        ADD_FAILURE() << "point_shadow_depth.frag.glsl failed to link";
        glDeleteProgram(prog);
        return glm::vec4(nan);
    }

    GLuint colorTex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &colorTex);
    glTextureStorage2D(colorTex, 1, GL_RGBA32F, kSize, kSize);
    GLuint fbo = 0;
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, colorTex, 0);
    const GLenum drawBuf = GL_COLOR_ATTACHMENT0;
    glNamedFramebufferDrawBuffers(fbo, 1, &drawBuf);

    glm::vec4 result(nan);
    if (glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
        const ScopedPassState restore;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, kSize, kSize);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        const float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        glClearNamedFramebufferfv(fbo, GL_COLOR, 0, clearColor);

        glUseProgram(prog);
        glProgramUniform3fv(prog, glGetUniformLocation(prog, "u_testFragPos"), 1, &c.worldPos.x);
        glProgramUniform3fv(prog, glGetUniformLocation(prog, "u_testNormal"), 1, &c.normal.x);
        glProgramUniform1i(prog, glGetUniformLocation(prog, "u_hasTexture"), 0);
        glProgramUniform3fv(prog, glGetUniformLocation(prog, "u_albedoFactor"), 1, &c.albedo.x);
        glProgramUniform1i(prog, glGetUniformLocation(prog, "u_alphaMask"), 0);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_alphaCutoff"), 0.5f);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_baseColorAlpha"), 1.0f);
        glProgramUniform3fv(prog, glGetUniformLocation(prog, "u_lightRadiance"), 1, &c.radiance.x);
        glProgramUniform3fv(prog, glGetUniformLocation(prog, "u_lightPos"), 1, &c.lightPos.x);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_farPlane"), 100.0f);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_attConstant"), c.kc);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_attLinear"), c.kl);
        glProgramUniform1f(prog, glGetUniformLocation(prog, "u_attQuadratic"), c.kq);

        GLuint vao = 0;
        glCreateVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glDeleteVertexArrays(1, &vao);

        glNamedFramebufferReadBuffer(fbo, GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glReadPixels(kSize / 2, kSize / 2, 1, 1, GL_RGBA, GL_FLOAT, &result.x);
    }
    else
    {
        ADD_FAILURE() << "point flux test FBO incomplete";
    }

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &colorTex);
    glDeleteProgram(prog);
    return result;
}

} // namespace

TEST_F(GiProbeGpuTest, ShadowDepthDiscardsCutoutTexels_C052)
{
    for (const char* file : {"shadow_depth.frag.glsl", "point_shadow_depth.frag.glsl"})
    {
        // Texture alpha under the cutoff, MASK: discarded, depth keeps the clear value.
        EXPECT_EQ(renderShadowDepth(file, {0.2f, 1.0f, true, 0.5f}), 1.0f) << file;
        // Same texel, not MASK: depth is written.
        const float opaque = renderShadowDepth(file, {0.2f, 1.0f, false, 0.5f});
        EXPECT_GE(opaque, 0.0f) << file;
        EXPECT_LT(opaque, 1.0f) << file;
        // Opaque texture but material base alpha under the cutoff: discarded.
        EXPECT_EQ(renderShadowDepth(file, {1.0f, 0.3f, true, 0.5f}), 1.0f) << file;
        // Opaque texture and base alpha, MASK: kept.
        const float kept = renderShadowDepth(file, {1.0f, 1.0f, true, 0.5f});
        EXPECT_GE(kept, 0.0f) << file;
        EXPECT_LT(kept, 1.0f) << file;
    }
}

// -----------------------------------------------------------------------------
// Flux parity — the production GLSL giRsmFluxDirectional must equal the CPU twin
// across normals (including back-facing), light directions, and colours.
// -----------------------------------------------------------------------------

TEST_F(GiProbeGpuTest, RsmFluxDirectionalMatchesCpu)
{
    const std::string fn =
        extractGlslFunction(readShaderFile("shadow_depth.frag.glsl"),
                            "giRsmFluxDirectional");
    ASSERT_FALSE(fn.empty()) << "giRsmFluxDirectional not found in shadow_depth.frag.glsl";

    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform vec3 u_albedo;\n"
        "uniform vec3 u_radiance;\n"
        "uniform vec3 u_normal;\n"
        "uniform vec3 u_lightDir;\n"
        + fn +
        "void main() { outColor = giRsmFluxDirectional(u_albedo, u_radiance, u_normal, u_lightDir); }\n");
    ASSERT_TRUE(prog.valid());

    struct Case { glm::vec3 albedo, radiance, normal, lightDir; };
    const std::array<Case, 6> cases = {{
        // Surface facing straight up, sun straight down ⇒ full N·L = 1.
        {{0.8f, 0.8f, 0.8f}, {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        // Back-facing (normal away from the light) ⇒ clamped to zero.
        {{0.8f, 0.8f, 0.8f}, {1.0f, 1.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        // Oblique incidence + coloured albedo and radiance.
        {{0.9f, 0.4f, 0.2f}, {1.2f, 1.1f, 0.9f}, {0.3f, 0.8f, 0.2f}, {-0.2f, -1.0f, -0.3f}},
        // Non-unit normal (must be renormalised inside the function).
        {{0.5f, 0.5f, 0.5f}, {2.0f, 2.0f, 2.0f}, {0.0f, 3.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        // Grazing angle.
        {{1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.05f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        // HDR radiance > 1.
        {{0.6f, 0.7f, 0.8f}, {5.0f, 3.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
    }};

    for (size_t i = 0; i < cases.size(); ++i)
    {
        const Case& c = cases[i];
        glm::vec4 gpu = prog.run({{"u_albedo", c.albedo},
                                  {"u_radiance", c.radiance},
                                  {"u_normal", c.normal},
                                  {"u_lightDir", c.lightDir}});
        glm::vec4 cpu = giRsmFluxDirectional(c.albedo, c.radiance, c.normal, c.lightDir);
        EXPECT_NEAR(gpu.r, cpu.r, 1e-4f) << "case " << i << " R";
        EXPECT_NEAR(gpu.g, cpu.g, 1e-4f) << "case " << i << " G";
        EXPECT_NEAR(gpu.b, cpu.b, 1e-4f) << "case " << i << " B";
        EXPECT_NEAR(gpu.a, cpu.a, 1e-4f) << "case " << i << " A";
    }
}

// -----------------------------------------------------------------------------
// Point flux parity — the point shadow shader writes its flux inline in main(), so
// the real fragment shader runs on one fragment and its colour output is compared
// with the CPU twin giRsmFluxPoint across facing, attenuation and distance.
// -----------------------------------------------------------------------------

TEST_F(GiProbeGpuTest, RsmFluxPointMatchesCpu)
{
    const std::array<PointFluxCase, 6> cases = {{
        // Surface facing the light, constant attenuation only.
        {{0.8f, 0.8f, 0.8f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f},
         {0.0f, 1.0f, 0.0f}, {0.0f, 2.0f, 0.0f}, 1.0f, 0.0f, 0.0f},
        // Back-facing (normal away from the light) clamps to zero.
        {{0.8f, 0.8f, 0.8f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f},
         {0.0f, -1.0f, 0.0f}, {0.0f, 2.0f, 0.0f}, 1.0f, 0.0f, 0.0f},
        // Oblique incidence, coloured albedo and radiance, full attenuation terms.
        {{0.9f, 0.4f, 0.2f}, {1.2f, 1.1f, 0.9f}, {1.0f, 0.5f, -0.5f},
         {0.3f, 0.8f, 0.2f}, {3.0f, 4.0f, 1.0f}, 1.0f, 0.09f, 0.032f},
        // Non-unit normal (renormalised inside the shader).
        {{0.5f, 0.5f, 0.5f}, {2.0f, 2.0f, 2.0f}, {0.0f, 0.0f, 0.0f},
         {0.0f, 3.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, 1.0f, 0.2f, 0.0f},
        // Fragment on the light: direction falls back to zero, so no flux.
        {{1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 2.0f, 3.0f},
         {0.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 3.0f}, 1.0f, 0.1f, 0.1f},
        // HDR radiance with a quadratic falloff.
        {{0.6f, 0.7f, 0.8f}, {5.0f, 3.0f, 1.0f}, {0.0f, 0.0f, 0.0f},
         {0.0f, 1.0f, 0.0f}, {0.0f, 3.0f, 0.0f}, 0.5f, 0.0f, 0.25f},
    }};

    for (size_t i = 0; i < cases.size(); ++i)
    {
        const PointFluxCase& c = cases[i];
        glm::vec4 gpu = renderPointFlux(c);
        glm::vec4 cpu = giRsmFluxPoint(c.albedo, c.radiance, c.worldPos, c.normal,
                                       c.lightPos, c.kc, c.kl, c.kq);
        EXPECT_NEAR(gpu.r, cpu.r, 1e-4f) << "case " << i << " R";
        EXPECT_NEAR(gpu.g, cpu.g, 1e-4f) << "case " << i << " G";
        EXPECT_NEAR(gpu.b, cpu.b, 1e-4f) << "case " << i << " B";
        EXPECT_NEAR(gpu.a, cpu.a, 1e-4f) << "case " << i << " A";
    }
}

// -----------------------------------------------------------------------------
// FBO completeness — both shadow FBOs must stay complete with the flux colour
// attachment bound (depth + RGBA16F colour), and the flux textures must exist.
// -----------------------------------------------------------------------------

TEST_F(GiProbeGpuTest, CascadedShadowFboCompleteWithFlux)
{
    CascadedShadowConfig cfg;
    cfg.resolution = 64;   // small — completeness is format/attachment-driven
    cfg.cascadeCount = 2;
    cfg.writeFlux = true;
    CascadedShadowMap csm(cfg);

    EXPECT_NE(csm.fluxTextureArray(), 0u) << "flux texture array not created";

    // Layer 1: layer 0 is what the constructor attached.
    csm.beginCascade(1);
    EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE)
        << "CSM FBO incomplete with flux attachment";
    GLint texture = 0;
    GLint layer = -1;
    glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &texture);
    glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER, &layer);
    EXPECT_EQ(static_cast<GLuint>(texture), csm.fluxTextureArray());
    EXPECT_EQ(layer, 1) << "the second cascade's flux goes to another cascade's layer";
    csm.endCascade();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

TEST_F(GiProbeGpuTest, PointShadowFboCompleteWithFlux)
{
    PointShadowConfig cfg;
    cfg.resolution = 64;
    cfg.writeFlux = true;
    PointShadowMap psm(cfg);

    EXPECT_NE(psm.fluxCubemap(), 0u) << "flux cubemap not created";

    psm.beginFace(0);      // binds the FBO + attaches depth & flux face 0
    EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE)
        << "point shadow FBO incomplete with flux attachment";
    psm.endFace();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// No pass reads flux while the GI consumer is parked, so the default maps are
// depth-only: no flux texture, and the FBO is still complete.
TEST_F(GiProbeGpuTest, CascadedShadowDepthOnlyByDefault)
{
    CascadedShadowConfig cfg;
    cfg.resolution = 64;
    cfg.cascadeCount = 2;
    CascadedShadowMap csm(cfg);

    EXPECT_EQ(csm.fluxTextureArray(), 0u) << "flux allocated with no consumer";
    csm.beginCascade(1);
    EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE)
        << "depth-only CSM FBO incomplete";
    GLint colourType = -1;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &colourType);
    EXPECT_EQ(colourType, GL_NONE) << "colour attachment bound on a depth-only map";
    csm.endCascade();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

TEST_F(GiProbeGpuTest, PointShadowDepthOnlyByDefault)
{
    PointShadowConfig cfg;
    cfg.resolution = 64;
    PointShadowMap psm(cfg);

    EXPECT_EQ(psm.fluxCubemap(), 0u) << "flux allocated with no consumer";
    psm.beginFace(3);
    EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE)
        << "depth-only point shadow FBO incomplete";
    GLint colourType = -1;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &colourType);
    EXPECT_EQ(colourType, GL_NONE) << "colour attachment bound on a depth-only map";
    psm.endFace();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace Vestige::Test
