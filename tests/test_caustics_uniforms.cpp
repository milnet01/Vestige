// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_caustics_uniforms.cpp
/// @brief applyCausticsUniforms, and the scene and terrain shaders receiving
///        the same caustics uniforms from one CausticsParams.
///
/// The renderer test draws a frame through the real Renderer and
/// TerrainRenderer, then reads each caustics uniform back from both shaders.
/// Each test puts back the GL state it changes, so later tests in the binary
/// start from the state they had.
#include "core/event_bus.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "renderer/camera.h"
#include "renderer/caustics_params.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "renderer/shader.h"
#include "renderer/terrain_renderer.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <array>
#include <string>
#include <utility>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

/// Saves the GL state a frame of the Renderer or TerrainRenderer changes and
/// puts it back on destruction.
class GlStateRestore
{
public:
    GlStateRestore()
    {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFbo);
        glGetIntegerv(GL_VIEWPORT, m_viewport.data());
        glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vao);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &m_activeTexture);
        for (size_t i = 0; i < kUnits.size(); ++i)
        {
            glGetIntegeri_v(GL_TEXTURE_BINDING_2D, kUnits[i], &m_unitTextures[i]);
        }
        for (size_t i = 0; i < kCaps.size(); ++i)
        {
            m_capsOn[i] = glIsEnabled(kCaps[i]);
        }
        glGetBooleanv(GL_DEPTH_WRITEMASK, &m_depthMask);
        glGetBooleanv(GL_COLOR_WRITEMASK, m_colorMask.data());
        glGetIntegerv(GL_DEPTH_FUNC, &m_depthFunc);
        glGetDoublev(GL_DEPTH_CLEAR_VALUE, &m_clearDepth);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, m_clearColor.data());
        glGetIntegerv(GL_CLIP_ORIGIN, &m_clipOrigin);
        glGetIntegerv(GL_CLIP_DEPTH_MODE, &m_clipDepthMode);
        glGetIntegerv(GL_CULL_FACE_MODE, &m_cullFaceMode);
        glGetIntegerv(GL_FRONT_FACE, &m_frontFace);
        glGetIntegerv(GL_BLEND_SRC_RGB, &m_blendSrcRgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &m_blendDstRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_blendSrcAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &m_blendDstAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &m_blendEqRgb);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &m_blendEqAlpha);
    }

    ~GlStateRestore()
    {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(m_drawFbo));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_readFbo));
        glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
        glUseProgram(static_cast<GLuint>(m_program));
        glBindVertexArray(static_cast<GLuint>(m_vao));
        for (size_t i = 0; i < kUnits.size(); ++i)
        {
            glBindTextureUnit(kUnits[i], static_cast<GLuint>(m_unitTextures[i]));
        }
        glActiveTexture(static_cast<GLenum>(m_activeTexture));
        for (size_t i = 0; i < kCaps.size(); ++i)
        {
            if (m_capsOn[i])
            {
                glEnable(kCaps[i]);
            }
            else
            {
                glDisable(kCaps[i]);
            }
        }
        glDepthMask(m_depthMask);
        glColorMask(m_colorMask[0], m_colorMask[1], m_colorMask[2], m_colorMask[3]);
        glDepthFunc(static_cast<GLenum>(m_depthFunc));
        glClearDepth(m_clearDepth);
        glClearColor(m_clearColor[0], m_clearColor[1], m_clearColor[2], m_clearColor[3]);
        glClipControl(static_cast<GLenum>(m_clipOrigin), static_cast<GLenum>(m_clipDepthMode));
        glCullFace(static_cast<GLenum>(m_cullFaceMode));
        glFrontFace(static_cast<GLenum>(m_frontFace));
        glBlendFuncSeparate(static_cast<GLenum>(m_blendSrcRgb), static_cast<GLenum>(m_blendDstRgb),
                            static_cast<GLenum>(m_blendSrcAlpha),
                            static_cast<GLenum>(m_blendDstAlpha));
        glBlendEquationSeparate(static_cast<GLenum>(m_blendEqRgb),
                                static_cast<GLenum>(m_blendEqAlpha));
    }

    GlStateRestore(const GlStateRestore&) = delete;
    GlStateRestore& operator=(const GlStateRestore&) = delete;

private:
    static constexpr std::array<GLuint, 2> kUnits = {5, 9};  // terrain and scene caustics
    static constexpr std::array<GLenum, 11> kCaps = {
        GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_STENCIL_TEST, GL_SCISSOR_TEST,
        GL_CLIP_DISTANCE0, GL_FRAMEBUFFER_SRGB, GL_POLYGON_OFFSET_FILL, GL_DEPTH_CLAMP,
        GL_TEXTURE_CUBE_MAP_SEAMLESS, GL_MULTISAMPLE};

    GLint m_drawFbo = 0;
    GLint m_readFbo = 0;
    std::array<GLint, 4> m_viewport{};
    GLint m_program = 0;
    GLint m_vao = 0;
    GLint m_activeTexture = GL_TEXTURE0;
    std::array<GLint, kUnits.size()> m_unitTextures{};
    std::array<GLboolean, kCaps.size()> m_capsOn{};
    GLboolean m_depthMask = GL_TRUE;
    std::array<GLboolean, 4> m_colorMask{};
    GLint m_depthFunc = GL_LESS;
    GLdouble m_clearDepth = 1.0;
    std::array<GLfloat, 4> m_clearColor{};
    GLint m_clipOrigin = GL_LOWER_LEFT;
    GLint m_clipDepthMode = GL_NEGATIVE_ONE_TO_ONE;
    GLint m_cullFaceMode = GL_BACK;
    GLint m_frontFace = GL_CCW;
    GLint m_blendSrcRgb = GL_ONE;
    GLint m_blendDstRgb = GL_ZERO;
    GLint m_blendSrcAlpha = GL_ONE;
    GLint m_blendDstAlpha = GL_ZERO;
    GLint m_blendEqRgb = GL_FUNC_ADD;
    GLint m_blendEqAlpha = GL_FUNC_ADD;
};

int uniformInt(const Shader& shader, const char* name)
{
    const GLuint program = shader.getId();
    const GLint location = glGetUniformLocation(program, name);
    EXPECT_GE(location, 0) << name << " is not an active uniform";
    GLint value = -1;
    glGetUniformiv(program, location, &value);
    return value;
}

float uniformFloat(const Shader& shader, const char* name)
{
    const GLuint program = shader.getId();
    const GLint location = glGetUniformLocation(program, name);
    EXPECT_GE(location, 0) << name << " is not an active uniform";
    GLfloat value = -1.0f;
    glGetUniformfv(program, location, &value);
    return value;
}

glm::vec2 uniformVec2(const Shader& shader, const char* name)
{
    const GLuint program = shader.getId();
    const GLint location = glGetUniformLocation(program, name);
    EXPECT_GE(location, 0) << name << " is not an active uniform";
    GLfloat value[2] = {-1.0f, -1.0f};
    glGetUniformfv(program, location, value);
    return {value[0], value[1]};
}

GLuint textureOnUnit(GLuint unit)
{
    GLint texture = -1;
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, unit, &texture);
    return static_cast<GLuint>(texture);
}

/// A 1x1 RGBA8 texture.
GLuint makeTexture()
{
    GLuint texture = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glTextureStorage2D(texture, 1, GL_RGBA8, 1, 1);
    return texture;
}

// Distinct values, so a field sent to the wrong uniform shows.
constexpr float kWaterY = 1.5f;
constexpr float kTime = 2.25f;
const glm::vec2 kCenter(3.0f, -4.0f);
const glm::vec2 kHalfExtent(5.0f, 6.0f);
constexpr float kIntensity = 0.35f;
constexpr float kScale = 0.07f;
constexpr int kQuality = 1;

CausticsParams onParams()
{
    CausticsParams caustics;
    caustics.enabled = true;
    caustics.waterY = kWaterY;
    caustics.time = kTime;
    caustics.center = kCenter;
    caustics.halfExtent = kHalfExtent;
    caustics.intensity = kIntensity;
    caustics.scale = kScale;
    caustics.quality = kQuality;
    return caustics;
}

/// Checks every caustics uniform of @p shader against the values above.
void expectCausticsUniforms(const Shader& shader, int unit)
{
    EXPECT_EQ(uniformInt(shader, "u_causticsEnabled"), 1);
    EXPECT_EQ(uniformInt(shader, "u_causticsTex"), unit);
    EXPECT_FLOAT_EQ(uniformFloat(shader, "u_causticsScale"), kScale);
    EXPECT_FLOAT_EQ(uniformFloat(shader, "u_causticsIntensity"), kIntensity);
    EXPECT_FLOAT_EQ(uniformFloat(shader, "u_causticsTime"), kTime);
    EXPECT_FLOAT_EQ(uniformFloat(shader, "u_waterY"), kWaterY);
    EXPECT_EQ(uniformVec2(shader, "u_waterCenter"), kCenter);
    EXPECT_EQ(uniformVec2(shader, "u_waterHalfExtent"), kHalfExtent);
    EXPECT_EQ(uniformInt(shader, "u_causticsQuality"), kQuality);
}

class CausticsUniformsTest : public GLTestFixture {};

} // namespace

// On: the caustics texture goes on the unit. Off, or with no caustics
// texture: caustics read as off and the off texture goes on the unit, so the
// declared sampler stays valid.
TEST_F(CausticsUniformsTest, OnBindsTheTextureOffBindsTheOffTexture)
{
    const GlStateRestore restore;
    Shader shader;
    ASSERT_TRUE(shader.loadFromFiles(assetDir() + "/shaders/terrain.vert.glsl",
                                     assetDir() + "/shaders/terrain.frag.glsl"));
    shader.use();
    const GLuint caustics = makeTexture();
    const GLuint off = makeTexture();
    constexpr int unit = 5;

    applyCausticsUniforms(shader, onParams(), unit, caustics, off);
    expectCausticsUniforms(shader, unit);
    EXPECT_EQ(textureOnUnit(unit), caustics);

    CausticsParams disabled = onParams();
    disabled.enabled = false;
    applyCausticsUniforms(shader, disabled, unit, caustics, off);
    EXPECT_EQ(uniformInt(shader, "u_causticsEnabled"), 0);
    EXPECT_EQ(uniformInt(shader, "u_causticsTex"), unit);
    EXPECT_EQ(textureOnUnit(unit), off);

    // Caustics asked for, but there is no texture to draw them with.
    applyCausticsUniforms(shader, onParams(), unit, /*texture=*/0, off);
    EXPECT_EQ(uniformInt(shader, "u_causticsEnabled"), 0);
    EXPECT_EQ(uniformInt(shader, "u_causticsTex"), unit);
    EXPECT_EQ(textureOnUnit(unit), off);

    glDeleteTextures(1, &caustics);
    glDeleteTextures(1, &off);
}

TEST_F(CausticsUniformsTest, SceneAndTerrainShadersGetTheSameValues)
{
    const GlStateRestore restore;

    EventBus bus;
    Renderer renderer(bus);
    ASSERT_TRUE(renderer.loadShaders(assetDir()));
    renderer.initFramebuffers(256, 256, 1);
    ASSERT_NE(renderer.getCausticsTexture(), 0u);

    TerrainConfig config;
    config.width = 65;
    config.depth = 65;
    config.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(config));
    TerrainRenderer terrainRenderer;
    ASSERT_TRUE(terrainRenderer.init(assetDir()));

    Mesh plane = Mesh::createPlane(1.0f);
    Material material;
    SceneRenderData data;
    SceneRenderData::RenderItem item{};
    item.mesh = &plane;
    item.material = &material;
    item.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -2.0f, 0.0f));
    item.worldBounds = AABB{glm::vec3(-0.5f, -2.1f, -0.5f), glm::vec3(0.5f, -1.9f, 0.5f)};
    item.entityId = 1;
    data.renderItems.push_back(item);
    data.hasDirectionalLight = true;
    data.directionalLight.direction = glm::normalize(glm::vec3(0.3f, -1.0f, 0.2f));

    // One frame as the engine sets it up: the terrain takes the Renderer's
    // values and texture.
    const auto frame = [&](const CausticsParams& caustics)
    {
        renderer.setCaustics(caustics);
        terrainRenderer.setCaustics(renderer.getCaustics(), renderer.getCausticsTexture());
        renderer.renderScene(data, Camera(glm::vec3(0.0f, 3.0f, 3.0f), -90.0f, -45.0f), 1.0f);
        const Camera above(glm::vec3(32.0f, 40.0f, 32.0f), -90.0f, -60.0f);
        terrainRenderer.render(terrain, above, 1.0f, above.getProjectionMatrix(1.0f), data,
                               /*csm=*/nullptr);
    };

    frame(onParams());
    ASSERT_GT(terrainRenderer.getLastDrawCallCount(), 0) << "the terrain pass drew nothing";
    {
        SCOPED_TRACE("scene shader");
        expectCausticsUniforms(renderer.getSceneShader(), 9);
    }
    {
        SCOPED_TRACE("terrain shader");
        expectCausticsUniforms(terrainRenderer.getTerrainShader(), 5);
    }

    frame(CausticsParams{});
    EXPECT_EQ(uniformInt(renderer.getSceneShader(), "u_causticsEnabled"), 0);
    EXPECT_EQ(uniformInt(terrainRenderer.getTerrainShader(), "u_causticsEnabled"), 0);

    terrainRenderer.shutdown();
    terrain.shutdown();
}
