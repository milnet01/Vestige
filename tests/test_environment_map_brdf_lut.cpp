// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_environment_map_brdf_lut.cpp
/// @brief Regenerating the environment maps: 3D_E-1285 (C-297) — the BRDF
///        lookup table is built once and kept; 3D_E-1287 (C-501) — a failed
///        regeneration keeps the maps that worked.
///
/// The table depends only on the BRDF, not on the sky, but every
/// EnvironmentMap::generate deleted and re-rendered it: once at renderer
/// start-up and again for each scene HDRI.

#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "test_helpers.h"

#include "core/event_bus.h"
#include "renderer/camera.h"
#include "renderer/environment_map.h"
#include "renderer/fullscreen_quad.h"
#include "renderer/renderer.h"
#include "renderer/shader.h"
#include "scene/scene.h"

#include <gtest/gtest.h>

#include <glad/gl.h>

#include <stb_image_write.h>

#include <string>
#include <vector>

namespace Vestige::Test
{

namespace
{

constexpr int kLutUnit = 7;

GLuint boundBrdfLut(const EnvironmentMap& envMap)
{
    envMap.bindBrdfLut(kLutUnit);
    glActiveTexture(GL_TEXTURE0 + kLutUnit);
    GLint lut = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lut);
    glBindTextureUnit(kLutUnit, 0);
    glActiveTexture(GL_TEXTURE0);
    return static_cast<GLuint>(lut);
}

GLuint boundIrradiance(const EnvironmentMap& envMap)
{
    envMap.bindIrradiance(kLutUnit);
    glActiveTexture(GL_TEXTURE0 + kLutUnit);
    GLint map = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &map);
    glBindTextureUnit(kLutUnit, 0);
    glActiveTexture(GL_TEXTURE0);
    return static_cast<GLuint>(map);
}

}  // namespace

/// While it lives, the BRDF table gets no storage, so building it fails: only
/// the table is a 512 x 512 GL_RG16F texture here.
class ScopedBrdfTableFailure
{
public:
    ScopedBrdfTableFailure()
    {
        s_real = glad_glTextureStorage2D;
        glad_glTextureStorage2D = &storageExceptTheTable;
    }
    ~ScopedBrdfTableFailure() { glad_glTextureStorage2D = s_real; }
    ScopedBrdfTableFailure(const ScopedBrdfTableFailure&) = delete;
    ScopedBrdfTableFailure& operator=(const ScopedBrdfTableFailure&) = delete;

private:
    static void GLAD_API_PTR storageExceptTheTable(GLuint texture, GLsizei levels, GLenum format,
                                                   GLsizei width, GLsizei height)
    {
        const bool isTable = format == GL_RG16F && width == 512 && height == 512;
        s_real(texture, levels, isTable ? GL_NONE : format, width, height);
    }
    static inline PFNGLTEXTURESTORAGE2DPROC s_real = nullptr;
};

class EnvironmentMapBrdfLutTest : public GLTestFixture {};

TEST_F(EnvironmentMapBrdfLutTest, RegeneratingTheMapsKeepsTheBrdfTable)
{
    EnvironmentMap envMap;
    ASSERT_TRUE(envMap.initialize(std::string(VESTIGE_SHADER_DIR) + "/.."));
    FullscreenQuad quad;
    Shader unusedSkyboxShader;
    envMap.generate(0, false, quad, unusedSkyboxShader);
    const GLuint firstLut = boundBrdfLut(envMap);
    ASSERT_NE(firstLut, 0u);

    // Mark the table with a value the BRDF integral never produces (it stays
    // in [0, 1]); a rebuild would overwrite it.
    const float marker[2] = {7.0f, 7.0f};
    glClearTexImage(firstLut, 0, GL_RG, GL_FLOAT, marker);

    envMap.generate(0, false, quad, unusedSkyboxShader);
    const GLuint secondLut = boundBrdfLut(envMap);
    EXPECT_EQ(secondLut, firstLut);

    float texel[2] = {0.0f, 0.0f};
    glGetTextureSubImage(secondLut, 0, 256, 256, 0, 1, 1, 1, GL_RG, GL_FLOAT,
                         sizeof(texel), texel);
    EXPECT_FLOAT_EQ(texel[0], 7.0f) << "the BRDF table was rebuilt";
    EXPECT_FLOAT_EQ(texel[1], 7.0f) << "the BRDF table was rebuilt";
}

// A regeneration whose capture pass fails (here an incomplete framebuffer)
// keeps the maps from the last one that worked: the scene keeps its sky
// lighting.
TEST_F(EnvironmentMapBrdfLutTest, FailedRegenerationKeepsTheWorkingMaps)
{
    EnvironmentMap envMap;
    ASSERT_TRUE(envMap.initialize(std::string(VESTIGE_SHADER_DIR) + "/.."));
    FullscreenQuad quad;
    Shader unusedSkyboxShader;
    envMap.generate(0, false, quad, unusedSkyboxShader);
    ASSERT_TRUE(envMap.isReady());
    const GLuint irradiance = boundIrradiance(envMap);
    ASSERT_NE(irradiance, 0u);

    // A layered colour attachment beside the single-layer one each pass
    // attaches makes the capture framebuffer incomplete.
    const GLuint fbo = envMap.captureFramebufferForTesting();
    GLuint layered = 0;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &layered);
    glTextureStorage2D(layered, 1, GL_RGBA8, 4, 4);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT1, layered, 0);
    ASSERT_NE(glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER),
              static_cast<GLenum>(GL_FRAMEBUFFER_COMPLETE));

    envMap.generate(0, false, quad, unusedSkyboxShader);
    EXPECT_TRUE(envMap.isReady()) << "a failed regeneration turned the sky lighting off";
    EXPECT_EQ(boundIrradiance(envMap), irradiance) << "the working irradiance map was replaced";
    EXPECT_TRUE(glIsTexture(irradiance)) << "the working irradiance map was deleted";

    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT1, 0, 0);
    glDeleteTextures(1, &layered);
    while (glGetError() != GL_NO_ERROR) {}
}

// 3D_E-1375: without its table the maps are not ready, or the scene reads
// texture 0 for it and loses its sky reflections. The next generate retries.
TEST_F(EnvironmentMapBrdfLutTest, MapsWithoutTheBrdfTableAreNotReady)
{
    EnvironmentMap envMap;
    ASSERT_TRUE(envMap.initialize(std::string(VESTIGE_SHADER_DIR) + "/.."));
    while (glGetError() != GL_NO_ERROR) {}

    const FullscreenQuad quad;
    Shader unusedSkyboxShader;
    {
        const ScopedBrdfTableFailure noTable;
        envMap.generate(0, false, quad, unusedSkyboxShader);
    }
    ASSERT_NE(boundIrradiance(envMap), 0u) << "the other maps should have been built";
    ASSERT_EQ(boundBrdfLut(envMap), 0u);
    EXPECT_FALSE(envMap.isReady());

    envMap.generate(0, false, quad, unusedSkyboxShader);
    EXPECT_NE(boundBrdfLut(envMap), 0u);
    EXPECT_TRUE(envMap.isReady());
}

// 3D_E-1375: the renderer generated for a new sky only while the maps were
// ready, so one early failure kept sky lighting off for the whole session.
TEST_F(EnvironmentMapBrdfLutTest, TheNextSkyTurnsSkyLightingOnAfterAFailedStart)
{
    ScopedLeakCheckDisable noLeakTracking;
    const Testing::ScopedTempDir dir("sky_after_failure");
    const std::string sky = (dir.path() / "sky.hdr").string();
    const std::vector<float> pixels(32 * 16 * 3, 1.0f);
    ASSERT_NE(stbi_write_hdr(sky.c_str(), 32, 16, 3, pixels.data()), 0);

    EventBus bus;
    Renderer renderer(bus);
    ASSERT_TRUE(renderer.loadShaders(std::string(VESTIGE_SHADER_DIR) + "/.."));
    {
        const ScopedBrdfTableFailure noTable;
        renderer.initFramebuffers(64, 64, 1);
    }
    const SceneRenderData noObjects;
    const auto isSkyLightingOn = [&]()
    {
        renderer.renderScene(noObjects, Camera{}, 1.0f);
        const GLuint program = renderer.getSceneShader().getId();
        GLint on = -1;
        glGetUniformiv(program, glGetUniformLocation(program, "u_hasIBL"), &on);
        return on;
    };
    ASSERT_EQ(isSkyLightingOn(), 0) << "the first generation should have failed";
    ASSERT_TRUE(renderer.loadSkyboxHDRI(sky));
    EXPECT_EQ(isSkyLightingOn(), 1);
}

}  // namespace Vestige::Test
