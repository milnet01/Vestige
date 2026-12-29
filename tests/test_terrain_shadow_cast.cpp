// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_shadow_cast.cpp
/// @brief 3D_E-1630: hills throw shadows, and ground without a hill keeps its
///        light: it does not shade itself or the grass on it.
#include "core/event_bus.h"
#include "environment/grass_config.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/debug_draw.h"
#include "renderer/grass_renderer.h"
#include "renderer/renderer.h"
#include "renderer/terrain_renderer.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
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

class TerrainShadowCastTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        DebugDraw().flush(glm::mat4(1.0f));  // lines an earlier test queued
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(assetDir()));
        m_renderer->initFramebuffers(kRes, kRes, 1);
        ASSERT_TRUE(m_terrainRenderer.init(assetDir()));

        TerrainConfig config;
        config.width = 257;
        config.depth = 257;
        config.gridResolution = 33;
        config.heightScale = 40.0f;
        ASSERT_TRUE(m_terrain.initialize(config));

        // A sun 20 degrees above the horizon, shining towards +x.
        m_data.hasDirectionalLight = true;
        m_data.directionalLight.direction =
            glm::vec3(std::cos(glm::radians(20.0f)), -std::sin(glm::radians(20.0f)), 0.0f);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        m_grass.shutdown();
        m_terrainRenderer.shutdown();
        m_terrain.shutdown();
        m_renderer.reset();
        // The GL context is shared by every test: leave GL's defaults.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
    }

    /// Sets the ground's height, in meters, from a function of world x.
    template <typename HeightAt> void shapeGround(HeightAt heightAt)
    {
        for (int z = 0; z < m_terrain.getDepth(); ++z)
        {
            for (int x = 0; x < m_terrain.getWidth(); ++x)
            {
                m_terrain.setRawHeight(x, z, heightAt(static_cast<float>(x))
                                                 / m_terrain.getConfig().heightScale);
            }
        }
        m_terrain.updateHeightmapRegion(0, 0, m_terrain.getWidth(), m_terrain.getDepth());
        m_terrain.updateNormalMapRegion(0, 0, m_terrain.getWidth(), m_terrain.getDepth());
        m_terrain.buildQuadtree();
    }

    /// The lit ground, and the grass on it if a field was built. A fresh shadow
    /// pass comes first, with or without the terrain in it.
    Image draw(const Camera& camera, bool terrainCasts)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        m_renderer->setTerrainShadowCaster(terrainCasts ? &m_terrainRenderer : nullptr, &m_terrain);
        // Four frames rebuild every cascade at least once.
        for (int frame = 0; frame < 4; ++frame)
        {
            m_renderer->beginFrame();
            m_renderer->renderScene(m_data, camera, 1.0f);
        }
        GLint fbo = 0;
        GLint colour = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
        glGetNamedFramebufferAttachmentParameteriv(static_cast<GLuint>(fbo), GL_COLOR_ATTACHMENT0,
                                                   GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &colour);
        const glm::vec4 clear(0.0f);
        glClearNamedFramebufferfv(static_cast<GLuint>(fbo), GL_COLOR, 0, &clear.x);

        const glm::mat4 projection = camera.getProjectionMatrix(1.0f);
        CascadedShadowMap* shadows = m_renderer->getCascadedShadowMap();
        m_terrainRenderer.render(m_terrain, camera, 1.0f, projection, m_data, shadows);
        if (m_grass.hasField())
        {
            m_grass.render(projection * camera.getViewMatrix(), camera.getViewMatrix(),
                           camera.getPosition(), 0.0f, &m_data.directionalLight, shadows);
        }
        Image pixels(static_cast<size_t>(kRes) * kRes);
        glGetTextureImage(static_cast<GLuint>(colour), 0, GL_RGBA, GL_FLOAT,
                          static_cast<GLsizei>(pixels.size() * sizeof(glm::vec4)), pixels.data());
        return pixels;
    }

    struct Darkened
    {
        int drawn = 0;
        int darker = 0;
    };

    /// Pixels that lost more than a tenth of their light.
    static Darkened compare(const Image& before, const Image& after)
    {
        Darkened result;
        for (size_t i = 0; i < before.size(); ++i)
        {
            result.drawn += before[i].g > 0.0f;
            result.darker += after[i].g < 0.9f * before[i].g;
        }
        return result;
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    TerrainRenderer m_terrainRenderer;
    Terrain m_terrain;
    GrassRenderer m_grass;
    SceneRenderData m_data;
};

} // namespace

TEST_F(TerrainShadowCastTest, AHillShadesTheGroundBehindIt_1630)
{
    // A ridge 12 m high along x = 110. At 20 degrees its shadow is 33 m long.
    shapeGround([](float x)
                { return 12.0f * std::max(0.0f, 1.0f - std::abs(x - 110.0f) / 10.0f); });
    // From above, looking down on x = 122 to 142, inside the shadow.
    const Camera inShadow(glm::vec3(132.0f, 14.0f, 128.0f), -90.0f, -89.0f);
    const Darkened behind = compare(draw(inShadow, false), draw(inShadow, true));
    EXPECT_GT(behind.drawn, kRes * kRes * 9 / 10);
    EXPECT_GT(behind.darker, behind.drawn * 9 / 10) << "the hill throws no shadow";

    // 60 m beyond the ridge the sun is clear of it.
    const Camera inSun(glm::vec3(180.0f, 14.0f, 128.0f), -90.0f, -89.0f);
    const Darkened beyond = compare(draw(inSun, false), draw(inSun, true));
    EXPECT_GT(beyond.drawn, kRes * kRes * 9 / 10);
    EXPECT_EQ(beyond.darker, 0);
}

// The terrain samples the shadow map it is drawn into: with too little margin
// it shades itself in stripes, worst under a low sun and in the far cascades.
TEST_F(TerrainShadowCastTest, OpenGroundDoesNotShadeItself_1630)
{
    for (const float slope : {0.0f, 0.1f, -0.2f})
    {
        shapeGround([slope](float x) { return 20.0f + slope * (x - 128.0f) * 0.5f; });
        const float ground = m_terrain.getHeight(128.0f, 250.0f);
        for (const float yaw : {-90.0f, -120.0f})  // across the light, and towards it
        {
            const Camera camera(glm::vec3(128.0f, ground + 6.0f, 250.0f), yaw, -8.0f);
            const Darkened result = compare(draw(camera, false), draw(camera, true));
            EXPECT_GT(result.drawn, kRes * kRes / 3);
            EXPECT_LT(result.darker, result.drawn / 1000) << "slope " << slope << ", yaw " << yaw;
        }
    }
}

TEST_F(TerrainShadowCastTest, OpenGroundDoesNotShadeItsGrass_1630)
{
    shapeGround([](float) { return 20.0f; });
    ASSERT_TRUE(m_grass.init(assetDir()));
    m_grass.buildField(m_terrain, GrassConfig{});
    ASSERT_TRUE(m_grass.hasField());
    const Camera camera(glm::vec3(128.0f, 23.0f, 250.0f), -90.0f, -8.0f);
    const Darkened result = compare(draw(camera, false), draw(camera, true));
    EXPECT_GT(result.drawn, kRes * kRes / 3);
    EXPECT_LT(result.darker, result.drawn / 100);
}
