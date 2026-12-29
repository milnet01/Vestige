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
#include "renderer/particle_renderer.h"
#include "renderer/renderer.h"
#include "renderer/terrain_renderer.h"
#include "renderer/water_renderer.h"
#include "scene/particle_emitter.h"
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
#include <limits>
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
    /// from `left` to 1 and all of y. Its shader writes `value` to all four outputs,
    /// as a driver may for the outputs a one-output shader leaves undefined.
    void drawCover(float left, float depth, float value = 9.0f)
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
                "uniform float u_value;\n"
                "layout(location = 0) out vec4 o0;\n"
                "layout(location = 1) out vec4 o1;\n"
                "layout(location = 2) out vec4 o2;\n"
                "layout(location = 3) out vec4 o3;\n"
                "void main() { o0 = o1 = o2 = o3 = vec4(u_value); }\n");
            glCreateVertexArrays(1, &m_coverVao);
        }
        GLint linked = GL_FALSE;
        glGetProgramiv(m_cover, GL_LINK_STATUS, &linked);
        ASSERT_EQ(linked, GL_TRUE);
        glUseProgram(m_cover);
        glUniform1f(glGetUniformLocation(m_cover, "u_left"), left);
        glUniform1f(glGetUniformLocation(m_cover, "u_depth"), depth);
        glUniform1f(glGetUniformLocation(m_cover, "u_value"), value);
        glBindVertexArray(m_coverVao);
        glDisable(GL_CULL_FACE);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0);
    }

    /// Turns off everything that would change a colour between the scene and the
    /// picture, except what the test switches on itself.
    void showPlainColours()
    {
        m_renderer->setTonemapMode(TonemapMode::None);
        m_renderer->setAutoExposure(false);
        m_renderer->setExposure(1.0f);
        m_renderer->setBloomEnabled(false);
        m_renderer->setSsaoEnabled(false);
        m_renderer->setSkyboxEnabled(false);  // the clear colour is the sky
        m_effects.volumetricFogEnabled = false;  // it would replace the fog a test sets
        m_effects.godRaysEnabled = false;
        m_effects.dynamicGiEnabled = false;  // not in every anti-aliasing mode
        m_renderer->setPostProcessAccessibility(m_effects);
    }

    void setDistanceFog(float colour, float density)
    {
        FogParams fog;
        fog.colour = glm::vec3(colour);
        fog.density = density;
        m_renderer->setFogMode(FogMode::Exponential);
        m_renderer->setFogParams(fog);
    }

    /// Tilts the cube, so its outline crosses pixels, and hides its shading in fog
    /// of one brightness. The sky takes no fog.
    void showCubeAsAFlatShape(float brightness)
    {
        m_data.renderItems[0].worldMatrix =
            glm::rotate(glm::mat4(1.0f), 0.4f, glm::normalize(glm::vec3(0.3f, 0.5f, 1.0f)));
        setDistanceFog(brightness, 5.0f);
    }

    /// Draws frames in one anti-aliasing mode; returns the last one as shown, its
    /// colours made linear again.
    Image drawFrames(AntiAliasMode mode, int frames, float deltaTime = 1.0f / 60.0f)
    {
        m_renderer->setAntiAliasMode(mode);
        for (int i = 0; i < frames; ++i)
        {
            m_renderer->beginFrame();
            m_renderer->renderScene(m_data, m_camera, 1.0f);
            m_renderer->endFrame(deltaTime);
            glFinish();  // the exposure read-back takes only finished copies
        }
        Image shown = readTexture(m_renderer->getOutputTextureId());
        for (glm::vec4& pixel : shown)
        {
            pixel = glm::pow(pixel, glm::vec4(2.2f));
        }
        return shown;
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
    PostProcessAccessibilitySettings m_effects;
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
    m_data.renderItems.clear();
    m_camera = Camera(glm::vec3(0.3f, 2.0f, 2.5f), -90.0f, -40.0f);
    m_renderer->setSkyboxEnabled(false);
    m_renderer->setClearColor(glm::vec3(0.7f, 0.0f, 0.7f));  // no water is this colour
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
    surface.getConfig().width = 2.0f;
    surface.getConfig().depth = 2.0f;
    surface.getConfig().numWaves = 0;  // flat at height 0, so its outline is known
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
    EXPECT_EQ(uniform("u_planarProjection"), camera);
    endFrame();

    // The water writes no depth, so its outline says where it was drawn. Counts the
    // pixels that are water in the picture and not under a view-projection, or the
    // other way round.
    const auto wrongPixels = [&](const Image& picture, const glm::vec4& sky,
                                 const glm::mat4& viewProjection)
    {
        const glm::dmat4 toWorld = glm::inverse(glm::dmat4(viewProjection));
        const auto worldAt = [&](double ndcX, double ndcY, double depth)
        {
            const glm::dvec4 p = toWorld * glm::dvec4(ndcX, ndcY, depth, 1.0);
            return glm::dvec3(p) / p.w;
        };
        int wrong = 0;
        for (int y = 0; y < kRes; ++y)
        {
            for (int x = 0; x < kRes; ++x)
            {
                const double ndcX = (x + 0.5) / kRes * 2.0 - 1.0;
                const double ndcY = (y + 0.5) / kRes * 2.0 - 1.0;
                const glm::dvec3 a = worldAt(ndcX, ndcY, 1.0);
                const glm::dvec3 ray = worldAt(ndcX, ndcY, 0.01) - a;
                const glm::dvec3 hit = a - ray * (a.y / ray.y);
                const bool isWater = ray.y < 0.0 && std::abs(hit.x) < 1.0 && std::abs(hit.z) < 1.0;
                wrong += (isWater != (pixelAt(picture, x, y) != sky)) ? 1 : 0;
            }
        }
        return wrong;
    };
    for (int frame = 0; frame < 4; ++frame)
    {
        SCOPED_TRACE(frame);
        drawOpaqueScene();
        const glm::vec4 sky = pixelAt(readTexture(m_attachments[0]), 0, kRes - 1);
        water.render(items, m_camera, 1.0f, m_renderer->getSceneProjection(), 0.0f,
                     glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f), 0);
        const Image picture = readTexture(m_attachments[0]);
        const int wrongUnshifted = wrongPixels(picture, sky, camera * m_camera.getViewMatrix());
        EXPECT_GT(wrongUnshifted, 20) << "no shift to be seen, so nothing was tested";
        EXPECT_LT(wrongPixels(picture, sky, m_renderer->getSceneViewProjection()) * 4,
                  wrongUnshifted);
        endFrame();
    }
    water.shutdown();

    // Without temporal anti-aliasing nothing is shifted.
    m_renderer->setAntiAliasMode(AntiAliasMode::NONE);
    m_renderer->beginFrame();
    m_renderer->renderScene(m_data, m_camera, 1.0f);
    EXPECT_EQ(m_renderer->getSceneProjection(), camera);
    endFrame();
}

// 3D_E-1801: a particle is drawn where the shifted projection puts it.
TEST_F(SceneAttachmentsTest, ParticlesAreDrawnWithTheSceneProjectionsShift)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    m_data.renderItems.clear();
    m_renderer->setSkyboxEnabled(false);
    m_renderer->setClearColor(glm::vec3(0.0f));
    ParticleRenderer particles;
    ASSERT_TRUE(particles.init(assetDir()));
    ParticleEmitterComponent emitter;
    ParticleEmitterConfig& config = emitter.getConfig();
    config.maxParticles = 1;
    config.emissionRate = 100.0f;
    config.startSpeedMin = config.startSpeedMax = 0.0f;
    config.startSizeMin = config.startSizeMax = 0.5f;
    config.gravity = glm::vec3(0.0f);
    emitter.update(0.1f);
    ASSERT_EQ(emitter.getData().count, 1);
    const glm::vec4 place(emitter.getData().positions[0], 1.0f);
    const auto pixelOf = [&](const glm::mat4& viewProjection)
    {
        const glm::vec4 clip = viewProjection * place;
        return (glm::vec2(clip) / clip.w * 0.5f + 0.5f) * static_cast<float>(kRes);
    };
    const glm::mat4 unshifted = m_camera.getProjectionMatrix(1.0f) * m_camera.getViewMatrix();
    for (int frame = 0; frame < 4; ++frame)
    {
        SCOPED_TRACE(frame);
        drawOpaqueScene();
        particles.render({{&emitter, glm::mat4(1.0f)}}, m_camera,
                         m_renderer->getSceneViewProjection());
        const Image picture = readTexture(m_attachments[0]);
        // The middle of its light: the disc fades out evenly on every side.
        glm::vec2 middle(0.0f);
        float light = 0.0f;
        for (int y = 0; y < kRes; ++y)
        {
            for (int x = 0; x < kRes; ++x)
            {
                const float g = pixelAt(picture, x, y).g;
                middle += g * (glm::vec2(x, y) + 0.5f);
                light += g;
            }
        }
        ASSERT_GT(light, 100.0f) << "no particle in view, so nothing was tested";
        middle /= light;
        constexpr float kTolerance = 0.03f;
        EXPECT_LT(glm::distance(middle, pixelOf(m_renderer->getSceneViewProjection())), kTolerance);
        EXPECT_GT(glm::distance(middle, pixelOf(unshifted)), kTolerance * 2.0f)
            << "no shift, so nothing was tested";
        endFrame();
    }
    particles.shutdown();
}

// 3D_E-1801: fog is worked out per pixel from this frame's shifted depth. Put on
// after the temporal resolve, it switched on and off along edges every frame.
TEST_F(SceneAttachmentsTest, AStillCameraGivesAStillPictureThroughFog)
{
    showPlainColours();
    showCubeAsAFlatShape(0.6f);
    m_renderer->setClearColor(glm::vec3(0.1f));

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

// 3D_E-1801: the effects read from the scene depth go on before TAA's resolve and in
// the last draw of every other mode. Each mode must show them, and once.
TEST_F(SceneAttachmentsTest, EveryAntiAliasingModeShowsTheSceneEffectsOnce)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    showPlainColours();
    const std::pair<AntiAliasMode, const char*> modes[] = {{AntiAliasMode::NONE, "none"},
                                                           {AntiAliasMode::MSAA_4X, "MSAA"},
                                                           {AntiAliasMode::SMAA, "SMAA"},
                                                           {AntiAliasMode::FXAA, "FXAA"},
                                                           {AntiAliasMode::TAA, "TAA"}};
    constexpr int kFrames = 24;       // enough for TAA to settle
    constexpr float kDistance = 1.5f;  // from the camera to the cube's face
    constexpr float kTolerance = 0.01f;
    const auto centre = [&](AntiAliasMode mode)
    { return glm::vec3(pixelAt(drawFrames(mode, kFrames), kRes / 2, kRes / 2)); };
    const auto meanGreen = [&](AntiAliasMode mode)
    {
        const Image picture = drawFrames(mode, kFrames);
        float sum = 0.0f;
        for (const glm::vec4& pixel : picture)
        {
            sum += pixel.g;
        }
        return sum / static_cast<float>(picture.size());
    };
    const auto expectColour = [&](const glm::vec3& got, const glm::vec3& want)
    {
        EXPECT_NEAR(got.r, want.r, kTolerance);
        EXPECT_NEAR(got.g, want.g, kTolerance);
        EXPECT_NEAR(got.b, want.b, kTolerance);
    };

    const glm::vec3 plain = centre(AntiAliasMode::NONE);
    ASSERT_GT(plain.g, 0.05f);
    ASSERT_LT(plain.g, 0.95f);
    for (const auto& [mode, name] : modes)
    {
        SCOPED_TRACE(name);
        expectColour(centre(mode), plain);

        constexpr float kFogColour = 0.9f;
        setDistanceFog(kFogColour, 0.4f);
        expectColour(centre(mode),
                     glm::mix(glm::vec3(kFogColour), plain, std::exp(-0.4f * kDistance)));
        m_renderer->setFogMode(FogMode::None);

        // The tint as waterColumnTint() in screen_quad.frag.glsl works it out.
        const glm::vec3 absorption(0.6f, 0.4f, 0.3f);
        const glm::vec3 murk(0.05f, 0.4f, 0.3f);
        m_renderer->setUnderwater(true, absorption, murk);
        const glm::vec3 through = glm::exp(-absorption * kDistance);
        expectColour(centre(mode), glm::mix(plain * through, murk, 1.0f - through.b));
        m_renderer->setUnderwater(false);
    }

    // Ambient shading: a floor under the cube darkens where the two meet.
    SceneRenderData::RenderItem floorItem = m_data.renderItems[0];
    floorItem.worldMatrix = glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -0.55f, 0.0f)),
                                       glm::vec3(6.0f, 0.1f, 6.0f));
    floorItem.entityId = 2;
    m_data.renderItems.push_back(floorItem);
    const auto leftByAmbientShading = [&](AntiAliasMode mode)
    {
        m_renderer->setSsaoEnabled(false);
        const float without = meanGreen(mode);
        m_renderer->setSsaoEnabled(true);
        const float with = meanGreen(mode);
        m_renderer->setSsaoEnabled(false);
        return with / without;
    };
    const float share = leftByAmbientShading(AntiAliasMode::NONE);
    ASSERT_LT(share, 0.98f) << "no ambient shading to be seen, so nothing was tested";
    for (const auto& [mode, name] : modes)
    {
        SCOPED_TRACE(name);
        EXPECT_NEAR(leftByAmbientShading(mode), share, (1.0f - share) * 0.25f);
    }

    // Light shafts are part of the scene the water tints.
    m_data.renderItems.pop_back();
    m_data.directionalLight.direction = glm::vec3(0.0f, 0.0f, 1.0f);  // the sun is ahead
    m_renderer->setClearColor(glm::vec3(0.8f));
    const float withoutShafts = meanGreen(AntiAliasMode::NONE);
    m_effects.godRaysEnabled = true;
    m_renderer->setPostProcessAccessibility(m_effects);
    ASSERT_GT(meanGreen(AntiAliasMode::NONE), withoutShafts + 0.02f) << "no shafts to dim";
    m_renderer->setUnderwater(true, glm::vec3(2.0f), glm::vec3(0.02f));
    const float dimmed = meanGreen(AntiAliasMode::NONE);
    for (const auto& [mode, name] : modes)
    {
        SCOPED_TRACE(name);
        EXPECT_NEAR(meanGreen(mode), dimmed, 0.003f);
    }
}

// 3D_E-1801: automatic exposure meters the scene before fog and water in every
// mode. Metering murky water would light it up again.
TEST_F(SceneAttachmentsTest, AutomaticExposureDoesNotDependOnTheAntiAliasingMode)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    showPlainColours();
    m_renderer->setClearColor(glm::vec3(0.3f));
    const auto settledExposure = [&](AntiAliasMode mode)
    {
        m_renderer->setAutoExposure(true);
        drawFrames(mode, 40, 0.25f);
        return m_renderer->getExposure();
    };
    const float clear = settledExposure(AntiAliasMode::NONE);
    const float tolerance = clear * 0.01f;
    EXPECT_NEAR(settledExposure(AntiAliasMode::TAA), clear, tolerance);

    setDistanceFog(5.0f, 5.0f);
    EXPECT_NEAR(settledExposure(AntiAliasMode::NONE), clear, tolerance);
    EXPECT_NEAR(settledExposure(AntiAliasMode::TAA), clear, tolerance);
    m_renderer->setFogMode(FogMode::None);

    m_renderer->setUnderwater(true, glm::vec3(2.0f), glm::vec3(0.02f));
    EXPECT_NEAR(settledExposure(AntiAliasMode::NONE), clear, tolerance);
    EXPECT_NEAR(settledExposure(AntiAliasMode::TAA), clear, tolerance);
}

// 3D_E-1801: a colour too bright for its format is Inf. Fog that hides it made NaN of
// it, which the TAA resolve spread to the pixels around it and wrote as black.
TEST_F(SceneAttachmentsTest, FogOverAnOverflowingColourShowsTheFog)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    showPlainColours();
    FogParams fog;
    fog.colour = glm::vec3(0.6f);
    fog.start = 0.0f;
    fog.end = 0.01f;  // nothing in view is nearer, so only fog shows
    m_renderer->setFogMode(FogMode::Linear);
    m_renderer->setFogParams(fog);
    for (const AntiAliasMode mode : {AntiAliasMode::NONE, AntiAliasMode::TAA})
    {
        SCOPED_TRACE(static_cast<int>(mode));
        m_renderer->setAntiAliasMode(mode);
        m_renderer->beginFrame();
        m_renderer->renderScene(m_data, m_camera, 1.0f);
        drawCover(-1.0f, 0.5f, std::numeric_limits<float>::infinity());
        endFrame();
        const Image shown = readTexture(m_renderer->getOutputTextureId());
        EXPECT_NEAR(std::pow(pixelAt(shown, kRes / 2, kRes / 2).g, 2.2f), 0.6f, 0.01f);
    }
}

// 3D_E-1801: the resolve keeps 95% of its history, so the picture from before a cut
// stayed visible along edges for about a second.
TEST_F(SceneAttachmentsTest, NothingOfTheOldPictureShowsAfterACut)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    showPlainColours();
    showCubeAsAFlatShape(0.6f);
    const std::vector<SceneRenderData::RenderItem> cube = m_data.renderItems;
    const Camera here = m_camera;
    // Grey sky and nothing else, then `change`, then one frame of a cube of 0.6 on
    // black. Returns how many of its pixels are neither: the grey showing through.
    const auto pixelsOfTheOldPicture = [&](const Camera& before, const auto& change)
    {
        m_camera = before;
        m_data.renderItems.clear();
        m_renderer->setClearColor(glm::vec3(0.3f));
        drawFrames(AntiAliasMode::TAA, 24);
        change();
        m_camera = here;
        m_data.renderItems = cube;
        m_renderer->setClearColor(glm::vec3(0.0f));
        const Image shown = drawFrames(AntiAliasMode::TAA, 1);
        EXPECT_GT(std::count_if(shown.begin(), shown.end(),
                                [](const glm::vec4& p) { return p.g > 0.55f; }), 1000)
            << "no cube in view, so nothing was tested";
        return std::count_if(shown.begin(), shown.end(),
                             [](const glm::vec4& p) { return p.g > 0.05f && p.g < 0.5f; });
    };
    const auto nothing = [] {};
    ASSERT_GT(pixelsOfTheOldPicture(here, nothing), 50) << "no old picture to be seen";
    EXPECT_EQ(pixelsOfTheOldPicture(here, [&] { m_renderer->dropTemporalHistory(); }), 0)
        << "a scene load";
    EXPECT_EQ(pixelsOfTheOldPicture(here, [&] { drawFrames(AntiAliasMode::NONE, 1); }), 0)
        << "a change of anti-aliasing mode";
    const Camera away(here.getPosition() + glm::vec3(0.0f, 0.0f, 10.0f), -90.0f, 0.0f);
    EXPECT_EQ(pixelsOfTheOldPicture(away, nothing), 0) << "a teleport";
}

// 3D_E-1801: what was behind the previous camera has no place in its picture. It was
// given no motion, so the old picture at the same pixel was kept for it.
TEST_F(SceneAttachmentsTest, WhatWasBehindTheCameraTakesNoHistory)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    drawOpaqueScene();
    endFrame();
    m_camera = Camera(glm::vec3(0.0f, 0.0f, -2.0f), -90.0f, 0.0f);  // past the cube
    drawOpaqueScene();
    endFrame();
    m_camera = Camera(glm::vec3(0.0f, 0.0f, -2.0f), 90.0f, 0.0f);  // turned to it
    drawOpaqueScene();
    endFrame();
    const Image motion = readTexture(m_renderer->getMotionVectorTexture());
    const auto cameFromX = [&](int x, int y)
    { return (static_cast<float>(x) + 0.5f) / kRes - pixelAt(motion, x, y).r; };
    EXPECT_LT(cameFromX(kRes / 2, kRes / 2), 0.0f) << "the cube";
    EXPECT_LT(cameFromX(2, kRes / 2), 0.0f) << "the sky";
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
    ASSERT_NE(draws.find("m_renderer->drawParticles("), std::string::npos)
        << "the draws moved, so nothing was tested";
    EXPECT_EQ(draws.find("m_particleRenderer->render("), std::string::npos)
        << "Renderer::drawParticles() gives particles this frame's depth";
    EXPECT_EQ(draws.find("ProjectionMatrix("), std::string::npos)
        << "a draw between renderScene() and endFrame() uses the camera's projection";
}
