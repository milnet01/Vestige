// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_renderer_frame_inputs.cpp
/// @brief What the renderer hands its passes in a frame: the eye, the lights
///        and the depth each one reads.
///
/// The tests draw frames through the real Renderer and read the uniforms its
/// programs were left with, because a wrong input often changes a picture too
/// little to see in a small scene.
#include "core/event_bus.h"
#include "gl_test_fixture.h"
#include "renderer/camera.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kRes = 64;
const glm::vec4 kNoClip(0.0f);

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

/// A linked program that uses this uniform, or 0.
GLuint programUsing(const char* uniform)
{
    for (GLuint id = 1; id < 10000; ++id)
    {
        if (glIsProgram(id) == GL_FALSE) continue;
        GLint linked = GL_FALSE;
        glGetProgramiv(id, GL_LINK_STATUS, &linked);
        if (linked == GL_TRUE && glGetUniformLocation(id, uniform) >= 0) return id;
    }
    return 0;
}

glm::vec3 vec3Uniform(const char* name)
{
    glm::vec3 value(-12345.0f);
    const GLuint program = programUsing(name);
    EXPECT_NE(program, 0u) << "no program uses " << name;
    if (program != 0)
    {
        glGetUniformfv(program, glGetUniformLocation(program, name), &value[0]);
    }
    return value;
}

int intUniform(const char* name)
{
    int value = -12345;
    const GLuint program = programUsing(name);
    EXPECT_NE(program, 0u) << "no program uses " << name;
    if (program != 0)
    {
        glGetUniformiv(program, glGetUniformLocation(program, name), &value);
    }
    return value;
}

/// The depth in the middle of a kRes x kRes depth texture; 0 is the far plane.
float centreDepth(GLuint texture)
{
    std::vector<float> depth(static_cast<size_t>(kRes) * kRes, -1.0f);
    glGetTextureImage(texture, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                      static_cast<GLsizei>(depth.size() * sizeof(float)), depth.data());
    return depth[static_cast<size_t>(kRes / 2) * kRes + kRes / 2];
}

/// While alive, counts sky draws (the only 36-vertex array draw of a scene)
/// and how many of them ran with the clip distance enabled.
class ScopedSkyDrawWatch
{
public:
    ScopedSkyDrawWatch()
    {
        s_real = glad_glDrawArrays;
        s_draws = 0;
        s_clipped = 0;
        glad_glDrawArrays = &draw;
    }
    ~ScopedSkyDrawWatch() { glad_glDrawArrays = s_real; }
    ScopedSkyDrawWatch(const ScopedSkyDrawWatch&) = delete;
    ScopedSkyDrawWatch& operator=(const ScopedSkyDrawWatch&) = delete;

    static int draws() { return s_draws; }
    static int clipped() { return s_clipped; }

private:
    static void GLAD_API_PTR draw(GLenum mode, GLint first, GLsizei count)
    {
        if (count == 36)
        {
            ++s_draws;
            s_clipped += glIsEnabled(GL_CLIP_DISTANCE0) == GL_TRUE ? 1 : 0;
        }
        s_real(mode, first, count);
    }

    static inline PFNGLDRAWARRAYSPROC s_real = nullptr;
    static inline int s_draws = 0;
    static inline int s_clipped = 0;
};

/// A lit cube at the origin, seen from eight metres.
class RendererFrameInputsTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(assetDir()));
        m_renderer->initFramebuffers(kRes, kRes, 1);
        m_renderer->setAntiAliasMode(AntiAliasMode::TAA);
        PostProcessAccessibilitySettings settings;
        settings.volumetricFogEnabled = true;
        settings.dynamicGiEnabled = true;
        m_renderer->setPostProcessAccessibility(settings);
        m_cube = std::make_unique<Mesh>(Mesh::createCube());

        m_data.hasDirectionalLight = true;
        m_data.directionalLight.direction = glm::normalize(glm::vec3(0.2f, -1.0f, -0.3f));
        SceneRenderData::RenderItem item{};
        item.mesh = m_cube.get();
        item.material = &m_material;
        item.worldMatrix = glm::mat4(1.0f);
        item.worldBounds = AABB{glm::vec3(-1.0f), glm::vec3(1.0f)};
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
        // The GL context is shared by every test: leave GL's defaults.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_CLIP_DISTANCE0);
    }

    void drawMainPass(const Camera& camera)
    {
        m_renderer->beginFrame();
        m_renderer->renderScene(m_data, camera, 1.0f);
    }

    void drawFrame(const Camera& camera)
    {
        drawMainPass(camera);
        m_renderer->endFrame(1.0f / 60.0f);
    }

    /// A pass of the kind water's reflection uses, into the bound target.
    void drawGeometryOnly(const Camera& camera, const glm::vec4& clipPlane = kNoClip)
    {
        m_renderer->renderScene(m_data, camera, 1.0f, clipPlane, true);
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Mesh> m_cube;
    Material m_material;
    SceneRenderData m_data;
    const Camera m_camera{glm::vec3(0.0f, 0.0f, 8.0f), -90.0f, 0.0f};
};

} // namespace

TEST_F(RendererFrameInputsTest, AReflectionPassLeavesTheEyeTheFogIsMeasuredFrom_1608)
{
    const Camera mirrored(glm::vec3(0.0f, -5.0f, 8.0f), -90.0f, 0.0f);
    drawMainPass(m_camera);
    m_renderer->saveViewState();
    drawGeometryOnly(mirrored);
    m_renderer->restoreViewState();
    m_renderer->endFrame(1.0f / 60.0f);

    EXPECT_EQ(vec3Uniform("u_fogCameraWorldPos"), m_camera.getPosition());
}

TEST_F(RendererFrameInputsTest, AGeometryOnlyPassDoesNotReadTheMainViewsBounceLight_1608)
{
    drawMainPass(m_camera);
    ASSERT_EQ(intUniform("u_dynamicGiEnabled"), 1) << "the main view must read it";

    drawGeometryOnly(m_camera);
    EXPECT_EQ(intUniform("u_dynamicGiEnabled"), 0);
}

TEST_F(RendererFrameInputsTest, TheSkyIsDrawnWithTheClipDistanceOff_1608)
{
    drawMainPass(m_camera);
    glEnable(GL_CLIP_DISTANCE0);
    {
        const ScopedSkyDrawWatch watch;
        drawGeometryOnly(m_camera, glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
        EXPECT_EQ(watch.draws(), 1);
        EXPECT_EQ(watch.clipped(), 0);
    }
    EXPECT_EQ(glIsEnabled(GL_CLIP_DISTANCE0), GL_TRUE)
        << "what the water pass draws after the scene is still clipped";
}

TEST_F(RendererFrameInputsTest, ASceneWithoutASunGetsNoSunlitHaze_1640)
{
    m_data.directionalLight.diffuse = glm::vec3(3.0f);
    m_data.directionalLight.ambient = glm::vec3(0.5f);
    m_renderer->setSunInscatterEnabled(true);
    drawFrame(m_camera);
    ASSERT_GT(vec3Uniform("u_sunRadiance").r, 0.0f) << "a sun must light the haze";
    ASSERT_EQ(vec3Uniform("u_ambient"), glm::vec3(0.5f));
    ASSERT_EQ(intUniform("u_sunInscatterEnabled"), 1);

    m_data.hasDirectionalLight = false;
    drawFrame(m_camera);
    EXPECT_EQ(vec3Uniform("u_sunRadiance"), glm::vec3(0.0f));
    EXPECT_EQ(vec3Uniform("u_ambient"), glm::vec3(0.0f));
    EXPECT_EQ(intUniform("u_sunInscatterEnabled"), 0);
}

TEST_F(RendererFrameInputsTest, SoftParticlesReadThisFramesDepthAfterACameraJump_1613)
{
    for (const AntiAliasMode mode : {AntiAliasMode::TAA, AntiAliasMode::MSAA_4X})
    {
        SCOPED_TRACE(static_cast<int>(mode));
        m_renderer->setAntiAliasMode(mode);
        const Camera facingAway(m_camera.getPosition(), 90.0f, 0.0f);
        drawFrame(facingAway);
        ASSERT_EQ(centreDepth(m_renderer->getResolvedDepthTexture()), 0.0f)
            << "the first view must see only sky";

        drawMainPass(m_camera);
        GLint sceneTarget = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &sceneTarget);
        EXPECT_GT(centreDepth(m_renderer->resolveSceneDepth()), 0.0f)
            << "the cube in view is missing: this is the last view's depth";

        GLint after = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &after);
        EXPECT_EQ(after, sceneTarget) << "particles draw into the scene target";
        m_renderer->endFrame(1.0f / 60.0f);
    }
}

TEST_F(RendererFrameInputsTest, EveryPassUsesTheLampsNearestTheMainCameraAsCasters_1631)
{
    for (const glm::vec3& position : {glm::vec3(0.0f, 0.0f, -50.0f), glm::vec3(0.0f, 2.0f, 0.0f),
                                      glm::vec3(0.0f, 2.0f, 6.0f)})
    {
        PointLight lamp;
        lamp.position = position;
        lamp.castsShadow = true;
        m_data.pointLights.push_back(lamp);
    }

    drawMainPass(m_camera);
    EXPECT_EQ(intUniform("u_pointShadowIndices[0]"), 1);
    EXPECT_EQ(intUniform("u_pointShadowIndices[1]"), 2);

    // Its shadow maps are the main pass's, whatever it is drawn from.
    drawGeometryOnly(Camera(glm::vec3(0.0f, 0.0f, -48.0f), -90.0f, 0.0f));
    EXPECT_EQ(intUniform("u_pointShadowIndices[0]"), 1);
    EXPECT_EQ(intUniform("u_pointShadowIndices[1]"), 2);
}
