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
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/color_grading_lut.h"
#include "renderer/dynamic_mesh.h"
#include "renderer/light_probe_manager.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/particle_renderer.h"
#include "renderer/renderer.h"
#include "renderer/sh_probe_grid.h"
#include "scene/particle_emitter.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/cube_loader.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <system_error>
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

/// While alive, .cube files the project names must lie under this folder.
class ScopedCubeSandbox
{
public:
    explicit ScopedCubeSandbox(const std::filesystem::path& folder)
        : m_before(CubeLoader::getSandboxRoots())
    {
        CubeLoader::setSandboxRoots({folder});
    }
    ~ScopedCubeSandbox() { CubeLoader::setSandboxRoots(m_before); }
    ScopedCubeSandbox(const ScopedCubeSandbox&) = delete;
    ScopedCubeSandbox& operator=(const ScopedCubeSandbox&) = delete;

private:
    std::vector<std::filesystem::path> m_before;
};

/// The texture bound to a unit, or 0.
int boundTexture(int unit, GLenum binding)
{
    GLint active = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    GLint texture = 0;
    glGetIntegerv(binding, &texture);
    glActiveTexture(static_cast<GLenum>(active));
    return texture;
}

/// While alive, counts particle draws and keeps the depth and the target the
/// last one was given.
class ScopedParticleDrawWatch
{
public:
    ScopedParticleDrawWatch()
    {
        s_real = glad_glDrawArraysInstancedBaseInstance;
        s_draws = 0;
        s_depthRead = -1.0f;
        s_target = -1;
        glad_glDrawArraysInstancedBaseInstance = draw;
    }
    ~ScopedParticleDrawWatch() { glad_glDrawArraysInstancedBaseInstance = s_real; }
    ScopedParticleDrawWatch(const ScopedParticleDrawWatch&) = delete;
    ScopedParticleDrawWatch& operator=(const ScopedParticleDrawWatch&) = delete;

    static int draws() { return s_draws; }
    static float depthRead() { return s_depthRead; }
    static GLint target() { return s_target; }

private:
    static void GLAD_API_PTR draw(GLenum mode, GLint first, GLsizei count, GLsizei instances,
                                  GLuint baseInstance)
    {
        ++s_draws;
        // u_depthTexture is unit 1.
        s_depthRead = centreDepth(static_cast<GLuint>(boundTexture(1, GL_TEXTURE_BINDING_2D)));
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s_target);
        s_real(mode, first, count, instances, baseInstance);
    }

    static inline PFNGLDRAWARRAYSINSTANCEDBASEINSTANCEPROC s_real = nullptr;
    static inline int s_draws = 0;
    static inline float s_depthRead = -1.0f;
    static inline GLint s_target = -1;
};

/// While alive, lists the irradiance cube every indexed draw had for its probe.
class ScopedProbeDrawWatch
{
public:
    ScopedProbeDrawWatch()
    {
        s_real = glad_glDrawElements;
        s_probes.clear();
        s_hasProbe.clear();
        glad_glDrawElements = draw;
    }
    ~ScopedProbeDrawWatch() { glad_glDrawElements = s_real; }
    ScopedProbeDrawWatch(const ScopedProbeDrawWatch&) = delete;
    ScopedProbeDrawWatch& operator=(const ScopedProbeDrawWatch&) = delete;

    static const std::vector<int>& probes() { return s_probes; }
    static const std::vector<int>& hasProbe() { return s_hasProbe; }

private:
    static void GLAD_API_PTR draw(GLenum mode, GLsizei count, GLenum type, const void* indices)
    {
        // u_probeIrradianceMap is unit 10.
        s_probes.push_back(boundTexture(10, GL_TEXTURE_BINDING_CUBE_MAP));
        GLint program = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        const GLint place = glGetUniformLocation(static_cast<GLuint>(program), "u_hasProbe");
        int hasProbe = -1;
        if (place >= 0) glGetUniformiv(static_cast<GLuint>(program), place, &hasProbe);
        s_hasProbe.push_back(hasProbe);
        s_real(mode, count, type, indices);
    }

    static inline PFNGLDRAWELEMENTSPROC s_real = nullptr;
    static inline std::vector<int> s_probes;
    static inline std::vector<int> s_hasProbe;
};

/// While alive, counts the indexed draws of many instances at once and of one thing.
class ScopedIndexedDrawWatch
{
public:
    ScopedIndexedDrawWatch()
    {
        s_real = glad_glDrawElements;
        s_realInstanced = glad_glDrawElementsInstanced;
        s_single = 0;
        s_instanceCounts.clear();
        glad_glDrawElements = draw;
        glad_glDrawElementsInstanced = drawInstanced;
    }
    ~ScopedIndexedDrawWatch()
    {
        glad_glDrawElements = s_real;
        glad_glDrawElementsInstanced = s_realInstanced;
    }
    ScopedIndexedDrawWatch(const ScopedIndexedDrawWatch&) = delete;
    ScopedIndexedDrawWatch& operator=(const ScopedIndexedDrawWatch&) = delete;

    static int single() { return s_single; }
    static const std::vector<int>& instanceCounts() { return s_instanceCounts; }

private:
    static void GLAD_API_PTR draw(GLenum mode, GLsizei count, GLenum type, const void* indices)
    {
        ++s_single;
        s_real(mode, count, type, indices);
    }
    static void GLAD_API_PTR drawInstanced(GLenum mode, GLsizei count, GLenum type,
                                           const void* indices, GLsizei instances)
    {
        s_instanceCounts.push_back(instances);
        s_realInstanced(mode, count, type, indices, instances);
    }

    static inline PFNGLDRAWELEMENTSPROC s_real = nullptr;
    static inline PFNGLDRAWELEMENTSINSTANCEDPROC s_realInstanced = nullptr;
    static inline int s_single = 0;
    static inline std::vector<int> s_instanceCounts;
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

    /// Four lamps eight metres apart over a floor, each above a block whose
    /// shadow the floor shows. Only two lamps at a time have a shadow map.
    void addRowOfLamps()
    {
        const auto add = [&](const glm::vec3& place, const glm::vec3& size)
        {
            SceneRenderData::RenderItem item = m_data.renderItems[0];
            item.worldMatrix = glm::scale(glm::translate(glm::mat4(1.0f), place), size);
            item.worldBounds = AABB{place - size * 0.5f, place + size * 0.5f};
            item.entityId = static_cast<uint32_t>(m_data.renderItems.size() + 1);
            m_data.renderItems.push_back(item);
        };
        add(glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(40.0f, 0.1f, 12.0f));
        for (const float x : {-12.0f, -4.0f, 4.0f, 12.0f})
        {
            add(glm::vec3(x, 0.0f, 0.0f), glm::vec3(1.5f));
            PointLight lamp;
            lamp.position = glm::vec3(x, 2.0f, 0.0f);
            lamp.castsShadow = true;
            m_data.pointLights.push_back(lamp);
        }
    }

    /// Probes along that row, one end to the other.
    static SHGridConfig rowGrid()
    {
        SHGridConfig config;
        config.worldMin = glm::vec3(-12.0f, 1.0f, 2.0f);
        config.worldMax = glm::vec3(12.0f, 2.0f, 3.0f);
        config.resolution = glm::ivec3(4, 2, 2);
        return config;
    }

    /// Bakes rowGrid(); returns every probe's coefficients.
    std::vector<glm::vec3> bakeRow(const Camera& camera)
    {
        SHProbeGrid* grid = m_renderer->getSHProbeGrid();
        const SHGridConfig config = rowGrid();
        EXPECT_TRUE(grid->initialize(config));
        constexpr int faceSize = 16;
        m_renderer->captureSHGrid(m_data, camera, 1.0f, faceSize);
        std::vector<glm::vec3> out;
        for (int z = 0; z < config.resolution.z; ++z)
        {
            for (int y = 0; y < config.resolution.y; ++y)
            {
                for (int x = 0; x < config.resolution.x; ++x)
                {
                    glm::vec3 coeffs[9];
                    grid->getProbeIrradiance(x, y, z, coeffs);
                    out.insert(out.end(), coeffs, coeffs + 9);
                }
            }
        }
        return out;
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

// 3D_E-0735: a probe's capture is drawn from the probe, not from the camera.
TEST_F(RendererFrameInputsTest, AViewOverrideDecidesWhatIsDrawn_1724)
{
    const Camera lookingAway(glm::vec3(0.0f, 0.0f, 8.0f), 90.0f, 0.0f);
    for (int frame = 0; frame < Renderer::WARMUP_FRAMES; ++frame)
    {
        drawFrame(lookingAway);  // nothing is culled in the first frames
    }
    ASSERT_FALSE(m_renderer->isWarmingUp());
    drawMainPass(lookingAway);  // sets the depth range the passes share

    GLuint colour = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &colour);
    glTextureStorage2D(colour, 1, GL_RGBA16F, kRes, kRes);
    GLuint depth = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &depth);
    glTextureStorage2D(depth, 1, GL_DEPTH_COMPONENT32F, kRes, kRes);
    GLuint fbo = 0;
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, colour, 0);
    glNamedFramebufferTexture(fbo, GL_DEPTH_ATTACHMENT, depth, 0);
    ASSERT_EQ(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER),
              static_cast<GLenum>(GL_FRAMEBUFFER_COMPLETE));

    const auto depthDrawn = [&](const glm::mat4& view, const glm::mat4& projection)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, kRes, kRes);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        m_renderer->renderScene(m_data, lookingAway, 1.0f, kNoClip, true, view, projection);
        return centreDepth(depth);
    };
    EXPECT_EQ(depthDrawn(glm::mat4(0.0f), glm::mat4(0.0f)), 0.0f)
        << "control: the camera looks away from the cube";
    EXPECT_GT(depthDrawn(m_camera.getViewMatrix(), m_camera.getProjectionMatrix(1.0f)), 0.0f)
        << "the override looks at the cube, and it was not drawn";

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &depth);
    glDeleteTextures(1, &colour);
}

// Two alike are drawn as one instanced draw, one alone is not.
TEST_F(RendererFrameInputsTest, TwoAlikeThingsAreDrawnAtOnce_1724)
{
    drawMainPass(m_camera);
    {
        const ScopedIndexedDrawWatch watch;
        drawGeometryOnly(m_camera);
        EXPECT_EQ(watch.single(), 1);
        EXPECT_TRUE(watch.instanceCounts().empty());
    }
    SceneRenderData::RenderItem second = m_data.renderItems[0];
    second.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(1.5f, 0.0f, 0.0f));
    second.entityId = 2;
    m_data.renderItems.push_back(second);
    {
        const ScopedIndexedDrawWatch watch;
        drawGeometryOnly(m_camera);
        EXPECT_EQ(watch.single(), 0);
        EXPECT_EQ(watch.instanceCounts(), std::vector<int>{2});
    }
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
    // Mist keeps the faint light surfaces get, or it would be black in front of them.
    EXPECT_EQ(vec3Uniform("u_ambient"), glm::vec3(AMBIENT_WITHOUT_SUN));
    EXPECT_EQ(vec3Uniform("u_dirLight_ambient"), glm::vec3(AMBIENT_WITHOUT_SUN));
    EXPECT_EQ(intUniform("u_sunInscatterEnabled"), 0);
}

TEST_F(RendererFrameInputsTest, SoftParticlesReadThisFramesDepthAfterACameraJump_1613)
{
    const Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    ParticleRenderer particles;
    ASSERT_TRUE(particles.init(assetDir()));
    ParticleEmitterComponent emitter;
    emitter.getConfig().maxParticles = 1;
    emitter.getConfig().emissionRate = 100.0f;
    emitter.update(0.1f);
    ASSERT_EQ(emitter.getData().count, 1);
    m_data.particleEmitters.push_back({&emitter, glm::mat4(1.0f)});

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
        const ScopedParticleDrawWatch watch;
        m_renderer->drawParticles(particles, m_data, m_camera);
        ASSERT_EQ(watch.draws(), 1);
        EXPECT_GT(watch.depthRead(), 0.0f)
            << "the cube in view is missing: the particles read the last view's depth";
        EXPECT_EQ(watch.target(), sceneTarget) << "particles draw into the scene target";
        m_renderer->endFrame(1.0f / 60.0f);
    }
    particles.shutdown();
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

TEST_F(RendererFrameInputsTest, ABakeGivesTheSameLightWhereverTheCameraStands_1631)
{
    addRowOfLamps();
    const std::vector<glm::vec3> fromOneEnd = bakeRow(Camera(glm::vec3(-12.0f, 1.0f, 3.0f)));
    const std::vector<glm::vec3> fromTheOther = bakeRow(Camera(glm::vec3(12.0f, 1.0f, 3.0f)));
    ASSERT_EQ(fromOneEnd.size(), fromTheOther.size());
    for (size_t i = 0; i < fromOneEnd.size(); ++i)
    {
        ASSERT_EQ(fromOneEnd[i], fromTheOther[i])
            << "probe " << i / 9 << " coefficient " << i % 9;
    }
}

TEST_F(RendererFrameInputsTest, ACaptureTakesTheShadowsOfTheLampsNearestItsProbe_1631)
{
    addRowOfLamps();
    const Camera camera(glm::vec3(-12.0f, 1.0f, 3.0f));
    const auto lampsWithShadows = []()
    {
        return std::set<int>{intUniform("u_pointShadowIndices[0]"),
                             intUniform("u_pointShadowIndices[1]")};
    };

    bakeRow(camera);  // its last probe stands at the far end
    EXPECT_EQ(lampsWithShadows(), (std::set<int>{2, 3}));

    LightProbeManager* probes = m_renderer->getLightProbeManager();
    const glm::vec3 position(12.0f, 1.0f, 3.0f);
    const int probe = probes->addProbe(position, AABB{position - 1.0f, position + 1.0f});
    drawMainPass(camera);
    ASSERT_EQ(lampsWithShadows(), (std::set<int>{0, 1}));
    m_renderer->endFrame(1.0f / 60.0f);
    m_renderer->captureLightProbe(probe, m_data, camera, 1.0f);
    EXPECT_EQ(lampsWithShadows(), (std::set<int>{2, 3}));
}

TEST_F(RendererFrameInputsTest, ASecondBakeStartsWithATextureOnEverySampler_1652)
{
    addRowOfLamps();
    bakeRow(m_camera);
    drawMainPass(m_camera);  // samples the baked grid, and leaves it bound
    ASSERT_EQ(intUniform("u_hasSHGrid"), 1);

    // Setting the grid up again deletes its textures.
    ASSERT_TRUE(m_renderer->getSHProbeGrid()->initialize(rowGrid()));
    ASSERT_EQ(boundTexture(SHProbeGrid::FIRST_TEXTURE_UNIT, GL_TEXTURE_BINDING_3D), 0);
    drawGeometryOnly(m_camera);
    for (int i = 0; i < SHProbeGrid::SH_TEXTURE_COUNT; ++i)
    {
        EXPECT_NE(boundTexture(SHProbeGrid::FIRST_TEXTURE_UNIT + i, GL_TEXTURE_BINDING_3D), 0)
            << "unit " << SHProbeGrid::FIRST_TEXTURE_UNIT + i;
    }
}

TEST_F(RendererFrameInputsTest, EveryDrawnItemGetsTheProbeThatCoversIt_1610)
{
    LightProbeManager* probes = m_renderer->getLightProbeManager();
    const glm::vec3 left(-8.0f, 0.0f, 0.0f);
    const glm::vec3 right(8.0f, 0.0f, 0.0f);
    GLuint surroundings = 0;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &surroundings);
    glTextureStorage2D(surroundings, 1, GL_RGBA16F, 4, 4);
    for (const glm::vec3& place : {left, right})
    {
        const int probe = probes->addProbe(place, AABB{place - 4.0f, place + 4.0f});
        probes->generateProbe(probe, surroundings);
        ASSERT_TRUE(probes->getProbe(probe)->isReady());
    }
    glDeleteTextures(1, &surroundings);

    m_data.hasDirectionalLight = false;  // no shadow draws among those watched
    const auto itemAt = [&](const glm::vec3& place)
    {
        SceneRenderData::RenderItem item = m_data.renderItems[0];
        item.worldMatrix = glm::translate(glm::mat4(1.0f), place);
        item.worldBounds = AABB{place - 0.5f, place + 0.5f};
        return item;
    };
    m_data.renderItems = {itemAt(right)};
    DynamicMesh cloth;
    std::vector<Vertex> corners(3);
    corners[1].position = glm::vec3(1.0f, 0.0f, 0.0f);
    corners[2].position = glm::vec3(0.0f, 1.0f, 0.0f);
    cloth.create(corners, {0, 1, 2});
    SceneRenderData::ClothRenderItem clothItem{};
    clothItem.mesh = &cloth;
    clothItem.material = &m_material;
    clothItem.worldMatrix = glm::translate(glm::mat4(1.0f), left);
    clothItem.worldBounds = AABB{left, left + 1.0f};
    m_data.clothItems.push_back(clothItem);
    // Drawn back to front: the left one, the right one, then one with no probe.
    m_data.transparentItems = {itemAt(right), itemAt(left - glm::vec3(0.0f, 0.0f, 2.0f)),
                               itemAt(glm::vec3(0.0f, 0.0f, 3.0f))};

    const ScopedProbeDrawWatch watch;
    drawMainPass(Camera(glm::vec3(0.0f, 0.0f, 30.0f), -90.0f, 0.0f));
    const std::vector<int> bound = watch.probes();
    ASSERT_EQ(bound.size(), 5u) << "an opaque item, a cloth and three transparent items";
    ASSERT_NE(bound[0], bound[1]) << "the cloth kept the opaque item's probe";
    EXPECT_EQ(bound[2], bound[1]) << "the left transparent item";
    EXPECT_EQ(bound[3], bound[0]) << "the right transparent item";
    EXPECT_NE(bound[4], bound[0]) << "no probe covers the last item";
    EXPECT_NE(bound[4], bound[1]) << "no probe covers the last item";
    EXPECT_EQ(intUniform("u_hasProbe"), 0);
}

TEST_F(RendererFrameInputsTest, TheFirstSeeThroughItemUsesItsProbeAfterTheSky_1610)
{
    LightProbeManager* probes = m_renderer->getLightProbeManager();
    const glm::vec3 covered(-8.0f, 0.0f, 0.0f);
    GLuint surroundings = 0;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &surroundings);
    glTextureStorage2D(surroundings, 1, GL_RGBA16F, 4, 4);
    const int probe = probes->addProbe(covered, AABB{covered - 4.0f, covered + 4.0f});
    probes->generateProbe(probe, surroundings);
    glDeleteTextures(1, &surroundings);
    ASSERT_TRUE(probes->getProbe(probe)->isReady());

    m_data.hasDirectionalLight = false;  // no shadow draws among those watched
    SceneRenderData::RenderItem glass = m_data.renderItems[0];
    glass.worldMatrix = glm::translate(glm::mat4(1.0f), covered);
    glass.worldBounds = AABB{covered - 0.5f, covered + 0.5f};
    m_data.transparentItems = {glass};  // the opaque cube stands outside the probe

    const ScopedProbeDrawWatch watch;
    drawMainPass(Camera(glm::vec3(0.0f, 0.0f, 30.0f), -90.0f, 0.0f));
    EXPECT_EQ(watch.hasProbe(), (std::vector<int>{0, 1}))
        << "the sky, drawn between the two, left its own shader in use";
}

TEST_F(RendererFrameInputsTest, ALoadedCubeFileGradesThePicture_1609)
{
    // As in the running editor: the engine's own files must lie in the asset
    // folder, and the file the user picks lies somewhere else.
    const ScopedCubeSandbox sandbox(assetDir());
    const std::filesystem::path path = std::filesystem::path(testing::TempDir())
        / ("vestige_one_colour_" + Vestige::Testing::vestigeTestStamp() + ".cube");
    const auto writeCube = [&path](const std::string& header, const std::string& colour)
    {
        std::ofstream out(path);
        out << header << "LUT_3D_SIZE 2\n";
        for (int i = 0; i < 8; ++i)
        {
            out << colour << "\n";
        }
    };
    const auto load = [&](const std::string& file, const std::string& name, CubeFileSource source)
    {
        return m_renderer->loadColorGradingLut(file, name, source);
    };
    writeCube("", "1.0 0.0 0.0");
    const auto middlePixel = [&]()
    {
        drawFrame(m_camera);
        std::vector<unsigned char> pixels(static_cast<size_t>(kRes) * kRes * 4);
        glGetTextureImage(m_renderer->getOutputTextureId(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                          static_cast<GLsizei>(pixels.size()), pixels.data());
        const size_t at = (static_cast<size_t>(kRes / 2) * kRes + kRes / 2) * 4;
        return glm::ivec3(pixels[at], pixels[at + 1], pixels[at + 2]);
    };
    ASSERT_GT(middlePixel().g, 20) << "a grey cube, or the grade could not show";

    EXPECT_EQ(load(path.string() + ".missing", "Missing", CubeFileSource::USER_CHOICE),
              ColorGradeLoad::FAILED);
    EXPECT_EQ(load(path.string(), "All red", CubeFileSource::PROJECT), ColorGradeLoad::FAILED)
        << "a scene or a script may not name a file outside the asset folder";
    EXPECT_FALSE(m_renderer->isColorGradingEnabled()) << "a file that is refused changes nothing";

    ASSERT_EQ(load(path.string(), "All red", CubeFileSource::USER_CHOICE), ColorGradeLoad::LOADED);
    EXPECT_EQ(m_renderer->getColorGradingPresetName(), "All red");
    EXPECT_TRUE(m_renderer->isColorGradingEnabled());
    const glm::ivec3 graded = middlePixel();
    EXPECT_GT(graded.r, 200);
    EXPECT_LT(graded.g, 10);
    EXPECT_LT(graded.b, 10);

    // The same file, changed and named by another road, replaces its look.
    writeCube("LUT_3D_INPUT_RANGE 0.0 4.0\n", "0.0 1.0 0.0");
    const std::filesystem::path samePlace = path.parent_path() / "." / path.filename();
    EXPECT_EQ(load(samePlace.string(), "All green", CubeFileSource::USER_CHOICE),
              ColorGradeLoad::LOADED_OTHER_RANGE);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    EXPECT_EQ(m_renderer->getColorGradingPresetName(), "All green");
    EXPECT_GT(middlePixel().g, 200);
    std::set<std::string> names;
    while (names.insert(m_renderer->getColorGradingPresetName()).second)
    {
        m_renderer->nextColorGradingPreset();
    }
    EXPECT_EQ(names.count("All red"), 0u) << "the file is listed twice";
}

TEST(ColorGradeLoadMessage, SaysWhenTheFilesInputRangeIsNotZeroToOne_1609)
{
    EXPECT_EQ(colorGradeLoadMessage(ColorGradeLoad::LOADED, "Film").find("input range"),
              std::string::npos);
    const std::string offRange = colorGradeLoadMessage(ColorGradeLoad::LOADED_OTHER_RANGE, "Film");
    EXPECT_NE(offRange.find("Film"), std::string::npos);
    EXPECT_NE(offRange.find("input range is not 0 to 1"), std::string::npos);
}
