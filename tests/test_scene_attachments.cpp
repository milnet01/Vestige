// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_attachments.cpp
/// @brief 3D_E-1636, 3D_E-1637, 3D_E-1801: what reaches the motion, normal and
///        light-bounce attachments of the scene target, the motion the
///        temporal anti-aliasing reads from them, and the sub-pixel shift every
///        draw into the target shares.
///
/// Only opaque scene objects write those three attachments. Terrain, water,
/// foliage and particles draw into the same target with shaders that have one
/// output, which leaves the other attachments' values undefined by the GL
/// specification. The tests draw them, and a stand-in that writes all four
/// outputs the way a driver may, between renderScene() and endFrame().
#include "core/event_bus.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/debug_draw.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/motion_vector_math.h"
#include "renderer/renderer.h"
#include "renderer/terrain_renderer.h"
#include "renderer/water_renderer.h"
#include "scene/scene.h"
#include "scene/water_surface.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kRes = 256;
using Image = std::vector<glm::vec4>;

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

Image readTexture(GLuint texture)
{
    Image pixels(static_cast<size_t>(kRes) * kRes);
    glGetTextureImage(texture, 0, GL_RGBA, GL_FLOAT,
                      static_cast<GLsizei>(pixels.size() * sizeof(glm::vec4)), pixels.data());
    return pixels;
}

const glm::vec4& pixelAt(const Image& image, int x, int y)
{
    return image[static_cast<size_t>(y) * kRes + static_cast<size_t>(x)];
}

int differingPixels(const Image& a, const Image& b)
{
    int count = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (a[i] != b[i]) ++count;
    }
    return count;
}

GLuint linkProgram(const char* vertexSource, const char* fragmentSource)
{
    const GLuint program = glCreateProgram();
    const std::pair<GLenum, const char*> stages[] = {{GL_VERTEX_SHADER, vertexSource},
                                                     {GL_FRAGMENT_SHADER, fragmentSource}};
    for (const auto& [type, source] : stages)
    {
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);  // freed with the program
    }
    glLinkProgram(program);
    return program;
}

class SceneAttachmentsTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        // Lines an earlier test queued and never drew must not reach this test.
        DebugDraw().flush(glm::mat4(1.0f));
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(assetDir()));
        m_renderer->initFramebuffers(kRes, kRes, 1);
        m_renderer->setAntiAliasMode(AntiAliasMode::TAA);
        m_cube = std::make_unique<Mesh>(Mesh::createCube());

        m_data.hasDirectionalLight = true;
        m_data.directionalLight.direction = glm::normalize(glm::vec3(0.2f, -1.0f, -0.3f));
        SceneRenderData::RenderItem item{};
        item.mesh = m_cube.get();
        item.material = &m_material;
        item.worldMatrix = glm::mat4(1.0f);
        item.worldBounds = AABB{glm::vec3(-3.0f), glm::vec3(3.0f)};
        item.entityId = 1;
        m_data.renderItems.push_back(item);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        m_cube.reset();
        m_renderer.reset();
        if (m_cover != 0) glDeleteProgram(m_cover);
        if (m_coverVao != 0) glDeleteVertexArrays(1, &m_coverVao);
        // The GL context is shared by every test: leave GL's defaults.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
    }

    /// Clears the scene target and draws the opaque scene; the target stays bound.
    void drawOpaqueScene()
    {
        m_renderer->beginFrame();
        m_renderer->renderScene(m_data, m_camera, 1.0f);
        GLint fbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
        for (GLenum i = 0; i < 4; ++i)
        {
            GLint name = 0;
            glGetNamedFramebufferAttachmentParameteriv(
                static_cast<GLuint>(fbo), GL_COLOR_ATTACHMENT0 + i,
                GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
            m_attachments[i] = static_cast<GLuint>(name);
            ASSERT_NE(name, 0) << "scene target attachment " << i;
        }
    }

    void endFrame() { m_renderer->endFrame(1.0f / 60.0f); }

    /// Draws a rectangle over the scene target at one depth, covering clip x
    /// from `left` to 1 and all of y. Its shader writes 9 to all four outputs,
    /// as a driver may for the outputs a one-output shader leaves undefined.
    void drawCover(float left, float depth)
    {
        if (m_cover == 0)
        {
            m_cover = linkProgram(
                "#version 450 core\n"
                "uniform float u_left;\n"
                "uniform float u_depth;\n"
                "void main() {\n"
                "    float x = (gl_VertexID & 1) == 0 ? u_left : 1.0;\n"
                "    float y = (gl_VertexID & 2) == 0 ? -1.0 : 1.0;\n"
                "    gl_Position = vec4(x, y, u_depth, 1.0);\n"
                "}\n",
                "#version 450 core\n"
                "layout(location = 0) out vec4 o0;\n"
                "layout(location = 1) out vec4 o1;\n"
                "layout(location = 2) out vec4 o2;\n"
                "layout(location = 3) out vec4 o3;\n"
                "void main() { o0 = o1 = o2 = o3 = vec4(9.0); }\n");
            glCreateVertexArrays(1, &m_coverVao);
        }
        GLint linked = GL_FALSE;
        glGetProgramiv(m_cover, GL_LINK_STATUS, &linked);
        ASSERT_EQ(linked, GL_TRUE);
        glUseProgram(m_cover);
        glUniform1f(glGetUniformLocation(m_cover, "u_left"), left);
        glUniform1f(glGetUniformLocation(m_cover, "u_depth"), depth);
        glBindVertexArray(m_coverVao);
        glDisable(GL_CULL_FACE);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0);
    }

    /// The motion, normal and light-bounce attachments.
    std::array<Image, 3> readGeometryAttachments() const
    {
        return {readTexture(m_attachments[1]), readTexture(m_attachments[2]),
                readTexture(m_attachments[3])};
    }

    void expectGeometryAttachments(const std::array<Image, 3>& before, const char* drawn) const
    {
        const std::array<Image, 3> after = readGeometryAttachments();
        const char* names[] = {"motion", "normal", "light-bounce"};
        for (size_t i = 0; i < 3; ++i)
        {
            EXPECT_EQ(differingPixels(before[i], after[i]), 0)
                << drawn << " wrote the " << names[i] << " attachment";
        }
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Mesh> m_cube;
    Material m_material;
    SceneRenderData m_data;
    // In front of the cube, looking along -z at its centre.
    Camera m_camera{glm::vec3(0.0f, 0.0f, 2.0f), -90.0f, 0.0f};
    std::array<GLuint, 4> m_attachments{};
    GLuint m_cover = 0;
    GLuint m_coverVao = 0;
};

} // namespace

// 3D_E-1636: attachments 1-3 stayed writable after the opaque scene, so every
// later draw into the scene target could overwrite them.
TEST_F(SceneAttachmentsTest, LaterDrawsLeaveMotionNormalAndBounceAlone)
{
    // llvmpipe keeps process-lifetime pipe state from the first draw: not ours.
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    drawOpaqueScene();
    const std::array<Image, 3> opaque = readGeometryAttachments();
    // The cube covers the centre: it wrote its coverage flag and a normal.
    ASSERT_GT(pixelAt(opaque[0], kRes / 2, kRes / 2).b, 0.5f);
    ASSERT_GT(glm::length(glm::vec3(pixelAt(opaque[1], kRes / 2, kRes / 2))), 0.5f);

    TerrainConfig config;
    config.width = 65;
    config.depth = 65;
    config.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(config));
    TerrainRenderer terrainRenderer;
    ASSERT_TRUE(terrainRenderer.init(assetDir()));
    const Camera above(glm::vec3(32.0f, 40.0f, 32.0f), -90.0f, -60.0f);
    const Image colourBefore = readTexture(m_attachments[0]);
    terrainRenderer.render(terrain, above, 1.0f, above.getProjectionMatrix(1.0f), m_data,
                           m_renderer->getCascadedShadowMap());
    ASSERT_GT(differingPixels(colourBefore, readTexture(m_attachments[0])), 0)
        << "the terrain drew nothing, so nothing was tested";
    expectGeometryAttachments(opaque, "terrain");

    WaterRenderer water;
    ASSERT_TRUE(water.init(assetDir()));
    WaterSurfaceComponent surface;
    const std::vector<WaterRenderItem> items = {{&surface, glm::mat4(1.0f)}};
    const Camera overWater(glm::vec3(0.0f, 3.0f, 4.0f), -90.0f, -40.0f);
    water.render(items, overWater, 1.0f, overWater.getProjectionMatrix(1.0f), 0.0f,
                 glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f), 0);
    expectGeometryAttachments(opaque, "water");

    drawCover(-1.0f, 1.0f);
    EXPECT_EQ(pixelAt(readTexture(m_attachments[0]), kRes / 2, kRes / 2), glm::vec4(9.0f))
        << "the stand-in drew nothing, so nothing was tested";
    expectGeometryAttachments(opaque, "a shader that writes every output");

    // The next frame clears and writes the three attachments again.
    endFrame();
    m_data.renderItems.clear();
    drawOpaqueScene();
    for (const Image& image : readGeometryAttachments())
    {
        EXPECT_EQ(std::count(image.begin(), image.end(), glm::vec4(0.0f)),
                  static_cast<std::ptrdiff_t>(image.size()))
            << "an attachment was not cleared at the start of the frame";
    }

    water.shutdown();
    terrainRenderer.shutdown();
    terrain.shutdown();
}

// 3D_E-1636: grass, a tree or terrain drawn over a moving object leaves that
// object's motion in the attachment. The picture there is the nearer, still
// surface, so its motion must be the camera's, here none.
TEST_F(SceneAttachmentsTest, SurfaceDrawnOverAMovingObjectTakesCameraMotion)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    // Two frames, so the second knows where the cube was; it moves in x.
    drawOpaqueScene();
    endFrame();
    m_data.renderItems[0].worldMatrix =
        glm::translate(glm::mat4(1.0f), glm::vec3(0.3f, 0.0f, 0.0f));
    drawOpaqueScene();
    // Nearer than the cube (reversed depth: 1 is nearest), right half only.
    drawCover(0.0f, 0.5f);
    endFrame();

    const Image motion = readTexture(m_renderer->getMotionVectorTexture());
    // Left of the centre the cube shows; its motion is much larger than jitter.
    const glm::vec4 visible = pixelAt(motion, kRes / 2 - 20, kRes / 2);
    ASSERT_GT(visible.r, 0.05f) << "the cube's own motion is missing, so nothing was tested";
    const glm::vec4 covered = pixelAt(motion, kRes / 2 + 20, kRes / 2);
    EXPECT_LT(std::abs(covered.r), 0.01f)
        << "the surface in front took the motion of the cube behind it";
}

// 3D_E-1637: motion was the difference of two jittered positions, so a still
// picture moved by the change in jitter, up to a pixel, on every frame.
TEST_F(SceneAttachmentsTest, StillCameraAndSceneGiveNoMotionWhileJitterChanges)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    constexpr float kTolerance = 0.02f / static_cast<float>(kRes);  // 2% of a pixel
    drawOpaqueScene();
    drawCover(0.0f, 0.02f);
    endFrame();  // the first frame has no previous camera to compare with
    for (int frame = 1; frame <= 5; ++frame)
    {
        SCOPED_TRACE(frame);
        drawOpaqueScene();
        // A surface that writes no motion of its own, on the right half.
        drawCover(0.0f, 0.06f);
        endFrame();
        const Image motion = readTexture(m_renderer->getMotionVectorTexture());
        float largest = 0.0f;
        for (const glm::vec4& m : motion)
        {
            largest = std::max({largest, std::abs(m.r), std::abs(m.g)});
        }
        EXPECT_LE(largest, kTolerance) << "largest motion, in pixels: " << largest * kRes;
        const Image scene = readTexture(m_attachments[1]);
        EXPECT_GT(pixelAt(scene, kRes / 2 - 20, kRes / 2).b, 0.5f) << "the cube did not draw";
    }
}

// A moving camera still gives the full motion, for the object and for a
// surface that writes none: both must match the camera without jitter.
TEST_F(SceneAttachmentsTest, MovingCameraMotionMatchesTheUnjitteredCamera)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    drawOpaqueScene();
    endFrame();
    const glm::mat4 previous = m_camera.getProjectionMatrix(1.0f) * m_camera.getViewMatrix();
    m_camera.setPosition(glm::vec3(0.1f, 0.0f, 2.0f));
    const glm::mat4 current = m_camera.getProjectionMatrix(1.0f) * m_camera.getViewMatrix();
    drawOpaqueScene();
    constexpr float kCoverDepth = 0.1f;
    drawCover(0.0f, kCoverDepth);
    endFrame();
    const Image motion = readTexture(m_renderer->getMotionVectorTexture());

    // The point on the plane of clip depth `depth` that the pixel shows.
    const auto expected = [&](int x, float depth)
    {
        const glm::vec2 uv((static_cast<float>(x) + 0.5f) / kRes, (kRes / 2 + 0.5f) / kRes);
        const glm::vec4 world = glm::inverse(current) * glm::vec4(uv * 2.0f - 1.0f, depth, 1.0f);
        return computeMotionVectorUV(glm::mat4(1.0f), glm::mat4(1.0f), current, previous,
                                     glm::vec3(world) / world.w);
    };
    // The cube's front face is at z = 0.5.
    const glm::vec4 face = current * glm::vec4(0.0f, 0.0f, 0.5f, 1.0f);
    constexpr float kTolerance = 0.05f / static_cast<float>(kRes);
    const glm::vec2 cube = expected(kRes / 2 - 20, face.z / face.w);
    ASSERT_GT(std::abs(cube.x), 1.0f / kRes);
    EXPECT_NEAR(pixelAt(motion, kRes / 2 - 20, kRes / 2).r, cube.x, kTolerance);
    EXPECT_NEAR(pixelAt(motion, kRes / 2 + 20, kRes / 2).r, expected(kRes / 2 + 20, kCoverDepth).x,
                kTolerance);
}

// 3D_E-1637: the sky's motion was always zero, so it smeared when the camera
// turned. It is infinitely far: turning moves it, walking does not.
TEST_F(SceneAttachmentsTest, SkyMovesWhenTheCameraTurnsAndNotWhenItWalks)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    m_data.renderItems.clear();
    drawOpaqueScene();
    endFrame();
    m_camera.setPosition(glm::vec3(1.0f, 0.5f, 2.0f));
    drawOpaqueScene();
    endFrame();
    constexpr float kTolerance = 0.05f / static_cast<float>(kRes);
    const Image walked = readTexture(m_renderer->getMotionVectorTexture());
    EXPECT_NEAR(pixelAt(walked, 60, 200).r, 0.0f, kTolerance);
    EXPECT_NEAR(pixelAt(walked, 60, 200).g, 0.0f, kTolerance);

    const glm::mat4 previous = m_camera.getProjectionMatrix(1.0f) * m_camera.getViewMatrix();
    m_camera.setYaw(-88.0f);
    const glm::mat4 current = m_camera.getProjectionMatrix(1.0f) * m_camera.getViewMatrix();
    drawOpaqueScene();
    endFrame();
    const Image turned = readTexture(m_renderer->getMotionVectorTexture());
    const glm::vec2 uv(60.5f / kRes, 200.5f / kRes);
    const glm::vec4 direction = glm::inverse(current) * glm::vec4(uv * 2.0f - 1.0f, 0.0f, 1.0f);
    const glm::vec4 before = previous * glm::vec4(glm::vec3(direction), 0.0f);
    const glm::vec2 expected = uv - (glm::vec2(before) / before.w * 0.5f + 0.5f);
    ASSERT_GT(std::abs(expected.x), 2.0f / kRes);
    EXPECT_NEAR(pixelAt(turned, 60, 200).r, expected.x, kTolerance);
    EXPECT_NEAR(pixelAt(turned, 60, 200).g, expected.y, kTolerance);
}

// 3D_E-1645 part 2: the depth buffer of the picture shown on screen was never
// cleared, so sprites and the editor's lines were tested against what an
// earlier frame, or unused memory, had left there.
TEST_F(SceneAttachmentsTest, ThePicturesOwnDepthIsClearedEveryFrame)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    m_renderer->bindOutputFbo();
    glDepthMask(GL_TRUE);
    glClearDepth(1.0);  // nearest: hides everything drawn after it
    glClear(GL_DEPTH_BUFFER_BIT);
    glClearDepth(0.0);  // the renderer's own value
    drawOpaqueScene();
    endFrame();
    m_renderer->bindOutputFbo();
    std::vector<float> depth(static_cast<size_t>(kRes) * kRes, -1.0f);
    glReadPixels(0, 0, kRes, kRes, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    EXPECT_EQ(*std::max_element(depth.begin(), depth.end()), 0.0f);
    EXPECT_EQ(*std::min_element(depth.begin(), depth.end()), 0.0f);
}

// 3D_E-1801: terrain was drawn without the anti-aliasing's shift. It was never
// smoothed, and near-coplanar ground beside it flickered. The depth of flat ground
// says where each pixel looked: with the matrix it was drawn with, every pixel is at
// height 0.
TEST_F(SceneAttachmentsTest, TerrainIsDrawnWithTheSceneProjectionsShift)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    m_data.renderItems.clear();
    TerrainConfig config;
    config.width = 65;
    config.depth = 65;
    config.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(config));
    TerrainRenderer terrainRenderer;
    ASSERT_TRUE(terrainRenderer.init(assetDir()));
    m_camera = Camera(glm::vec3(32.0f, 2.0f, 60.0f), -90.0f, -5.0f);
    const glm::mat4 unshifted = m_camera.getProjectionMatrix(1.0f) * m_camera.getViewMatrix();

    std::vector<float> depth(static_cast<size_t>(kRes) * kRes);
    int covered = 0;
    // The largest height any ground pixel gets under a view-projection.
    const auto worstHeight = [&](const glm::mat4& viewProjection)
    {
        const glm::dmat4 toWorld = glm::inverse(glm::dmat4(viewProjection));
        double worst = 0.0;
        covered = 0;
        for (int i = 0; i < kRes * kRes; ++i)
        {
            const double z = depth[static_cast<size_t>(i)];
            if (z <= 0.0)
            {
                continue;  // sky
            }
            ++covered;
            const glm::dvec4 world = toWorld * glm::dvec4((i % kRes + 0.5) / kRes * 2.0 - 1.0,
                                                          (i / kRes + 0.5) / kRes * 2.0 - 1.0, z, 1.0);
            worst = std::max(worst, std::abs(world.y / world.w));
        }
        return worst;
    };
    constexpr double kTolerance = 0.01;
    for (int frame = 0; frame < 4; ++frame)
    {
        SCOPED_TRACE(frame);
        drawOpaqueScene();
        terrainRenderer.render(terrain, m_camera, 1.0f, m_renderer->getSceneProjection(), m_data,
                               m_renderer->getCascadedShadowMap());
        glReadPixels(0, 0, kRes, kRes, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        EXPECT_LT(worstHeight(m_renderer->getSceneViewProjection()), kTolerance);
        EXPECT_GT(covered, kRes * kRes / 4);
        EXPECT_GT(worstHeight(unshifted), kTolerance) << "no shift, so nothing was tested";
        endFrame();
    }
    terrainRenderer.shutdown();
    terrain.shutdown();
}

// 3D_E-1801: the water surface takes the shift too. It finds its place in the
// reflection and refraction pictures without it, as they are drawn without it.
TEST_F(SceneAttachmentsTest, WaterTakesTheShiftAndItsPlanarPicturesDoNot)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    const glm::mat4 camera = m_camera.getProjectionMatrix(1.0f);
    drawOpaqueScene();
    const glm::mat4 shifted = m_renderer->getSceneProjection();
    ASSERT_NE(shifted, camera) << "no shift, so nothing was tested";

    // As the engine draws them: a geometry-only pass between save and restore.
    m_renderer->saveViewState();
    m_renderer->renderScene(m_data, m_camera, 1.0f, glm::vec4(0.0f), /*geometryOnly=*/true);
    EXPECT_EQ(m_renderer->getSceneProjection(), camera);
    m_renderer->restoreViewState();
    m_renderer->rebindSceneFbo();
    EXPECT_EQ(m_renderer->getSceneProjection(), shifted);

    WaterRenderer water;
    ASSERT_TRUE(water.init(assetDir()));
    WaterSurfaceComponent surface;
    const std::vector<WaterRenderItem> items = {{&surface, glm::mat4(1.0f)}};
    water.render(items, m_camera, 1.0f, m_renderer->getSceneProjection(), 0.0f,
                 glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f), 0);
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    const auto uniform = [&](const char* name)
    {
        glm::mat4 value(0.0f);
        const GLint location = glGetUniformLocation(static_cast<GLuint>(program), name);
        EXPECT_GE(location, 0) << name;
        glGetUniformfv(static_cast<GLuint>(program), location, &value[0][0]);
        return value;
    };
    EXPECT_EQ(uniform("u_projection"), shifted);
    EXPECT_EQ(uniform("u_planarProjection"), camera);
    water.shutdown();
    endFrame();

    // Without temporal anti-aliasing nothing is shifted.
    m_renderer->setAntiAliasMode(AntiAliasMode::NONE);
    m_renderer->beginFrame();
    m_renderer->renderScene(m_data, m_camera, 1.0f);
    EXPECT_EQ(m_renderer->getSceneProjection(), camera);
    endFrame();
}

// 3D_E-1801: fog is worked out per pixel from this frame's shifted depth. Put on
// after the temporal resolve, it switched on and off along edges every frame.
TEST_F(SceneAttachmentsTest, AStillCameraGivesAStillPictureThroughFog)
{
    // A cube hidden by bright fog, in front of a dark sky that takes no fog.
    m_data.renderItems[0].worldMatrix =
        glm::rotate(glm::mat4(1.0f), 0.4f, glm::normalize(glm::vec3(0.3f, 0.5f, 1.0f)));
    m_renderer->setClearColor(glm::vec3(0.1f));
    m_renderer->setAutoExposure(false);
    m_renderer->setBloomEnabled(false);
    PostProcessAccessibilitySettings effects;
    effects.volumetricFogEnabled = false;  // it would replace the fog set here
    m_renderer->setPostProcessAccessibility(effects);
    FogParams fog;
    fog.colour = glm::vec3(0.6f);
    fog.density = 5.0f;  // hides the cube's own shading
    m_renderer->setFogMode(FogMode::Exponential);
    m_renderer->setFogParams(fog);

    constexpr int kSettleFrames = 48;
    constexpr int kShiftCycle = 16;  // Taa's jitter sequence length
    Image darkest;
    Image brightest;
    for (int frame = 0; frame < kSettleFrames + kShiftCycle; ++frame)
    {
        drawOpaqueScene();
        endFrame();
        if (frame < kSettleFrames)
        {
            continue;
        }
        const Image shown = readTexture(m_renderer->getOutputTextureId());
        if (darkest.empty())
        {
            darkest = brightest = shown;
        }
        for (size_t i = 0; i < shown.size(); ++i)
        {
            darkest[i] = glm::min(darkest[i], shown[i]);
            brightest[i] = glm::max(brightest[i], shown[i]);
        }
    }
    float widest = 0.0f;
    float brightestPixel = 0.0f;
    // Not the outermost pixels: the resolve compares a pixel with its neighbours,
    // and those have none on one side.
    for (int y = 1; y < kRes - 1; ++y)
    {
        for (int x = 1; x < kRes - 1; ++x)
        {
            const float most = pixelAt(brightest, x, y).g;
            widest = std::max(widest, most - pixelAt(darkest, x, y).g);
            brightestPixel = std::max(brightestPixel, most);
        }
    }
    EXPECT_GT(brightestPixel, 0.5f) << "no fogged cube in view, so nothing was tested";
    EXPECT_LT(widest, 0.1f) << "a pixel changed by this share of full brightness";
}

// 3D_E-1801: Engine::run draws terrain, foliage, trees, grass, water and particles
// into the scene target after renderScene(). It opens a window, so this reads its
// source: a projection taken from the camera there would lack the shift.
TEST(EngineSceneDraws, TakeTheirProjectionFromTheRenderer)
{
    const auto path = std::filesystem::path(VESTIGE_ROOT_CMAKELISTS).parent_path()
                      / "engine/core/engine.cpp";
    std::ifstream in(path);
    ASSERT_TRUE(in.is_open()) << path;
    const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const size_t begin = source.find("m_renderer->renderScene(m_renderData, *m_camera, aspectRatio);");
    const size_t end = source.find("m_renderer->endFrame(");
    ASSERT_NE(begin, std::string::npos);
    ASSERT_NE(end, std::string::npos);
    ASSERT_LT(begin, end);
    const std::string draws = source.substr(begin, end - begin);
    ASSERT_NE(draws.find("m_particleRenderer->render("), std::string::npos)
        << "the draws moved, so nothing was tested";
    EXPECT_EQ(draws.find("ProjectionMatrix("), std::string::npos)
        << "a draw between renderScene() and endFrame() uses the camera's projection";
}
