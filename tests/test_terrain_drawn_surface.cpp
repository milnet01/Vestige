// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_drawn_surface.cpp
/// @brief 3D_E-1556: the ground on screen is the ground Terrain::getHeight
///        reports, ends where the map ends, and morphs at every LOD level a
///        scene may ask for.
///
/// The terrain is drawn from straight above without perspective, so the depth
/// buffer holds its heights.
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/terrain_renderer.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kRes = 264;
constexpr float kEyeY = 200.0f;
constexpr float kDepthRange = 200.0f;  // the eye to height 0

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

class TerrainDrawnSurfaceTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        ASSERT_TRUE(m_renderer.init(assetDir()));
        glCreateTextures(GL_TEXTURE_2D, 1, &m_depth);
        glTextureStorage2D(m_depth, 1, GL_DEPTH_COMPONENT32F, kRes, kRes);
        glCreateFramebuffers(1, &m_fbo);
        glNamedFramebufferTexture(m_fbo, GL_DEPTH_ATTACHMENT, m_depth, 0);
        glNamedFramebufferDrawBuffer(m_fbo, GL_NONE);
        glNamedFramebufferReadBuffer(m_fbo, GL_NONE);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        m_renderer.shutdown();
        m_terrain.shutdown();
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteTextures(1, &m_depth);
    }

    /// Draws a square of the world, `span` meters wide from `corner`, from above.
    void drawFromAbove(const glm::vec2& corner, float span)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        m_corner = corner;
        m_span = span;
        const glm::vec3 eye(corner.x + 0.5f * span, kEyeY, corner.y + 0.5f * span);
        // This camera only selects nodes and gives the view; it must see the square.
        Camera camera(eye, -90.0f, -89.0f);
        camera.setFov(100.0f);
        // Undo the camera's own view, then look straight down with +x right and +z up.
        const glm::mat4 down = glm::lookAt(eye, eye - glm::vec3(0.0f, 1.0f, 0.0f),
                                           glm::vec3(0.0f, 0.0f, 1.0f));
        const glm::mat4 projection =
            glm::ortho(-0.5f * span, 0.5f * span, -0.5f * span, 0.5f * span, 0.0f, kDepthRange + 50.0f)
            * down * glm::inverse(camera.getViewMatrix());

        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, kRes, kRes);
        // Another test may have left the renderer's own depth range.
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        const float farDepth = 1.0f;
        glClearNamedFramebufferfv(m_fbo, GL_DEPTH, 0, &farDepth);
        SceneRenderData scene;
        m_renderer.render(m_terrain, camera, 1.0f, projection, scene);
        m_pixels.resize(static_cast<size_t>(kRes) * kRes);
        glGetTextureImage(m_depth, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                          static_cast<GLsizei>(m_pixels.size() * sizeof(float)), m_pixels.data());
    }

    /// The world position of a pixel, whichever way the view mirrors x.
    glm::vec2 worldOf(int px, int py) const
    {
        const float step = m_span / static_cast<float>(kRes);
        // Looking down with +z up puts +x on the left.
        return {m_corner.x + m_span - (static_cast<float>(px) + 0.5f) * step,
                m_corner.y + (static_cast<float>(py) + 0.5f) * step};
    }

    bool isDrawn(int px, int py) const { return depthAt(px, py) < 1.0f; }
    float heightAt(int px, int py) const
    {
        return kEyeY - depthAt(px, py) * (kDepthRange + 50.0f);
    }

    Terrain m_terrain;
    TerrainRenderer m_renderer;

private:
    float depthAt(int px, int py) const
    {
        return m_pixels[static_cast<size_t>(py) * kRes + static_cast<size_t>(px)];
    }

    GLuint m_depth = 0;
    GLuint m_fbo = 0;
    glm::vec2 m_corner{0.0f};
    float m_span = 1.0f;
    std::vector<float> m_pixels;
};

} // namespace

// 21-5: heights were read between texel centres, up to half a texel off, most
// at the map's edges.
TEST_F(TerrainDrawnSurfaceTest, DrawnHeightIsTheHeightWalkedOn_1556)
{
    TerrainConfig config;
    config.width = 65;
    config.depth = 65;
    config.gridResolution = 17;
    config.maxLodLevels = 3;
    config.baseLodDistance = 2000.0f;  // the finest nodes everywhere, one vertex per texel
    ASSERT_TRUE(m_terrain.initialize(config));
    for (int z = 0; z < config.depth; ++z)
    {
        for (int x = 0; x < config.width; ++x)
        {
            m_terrain.setRawHeight(x, z, 0.01f * static_cast<float>(x) + 0.004f * static_cast<float>(z));
        }
    }
    m_terrain.updateHeightmapRegion(0, 0, config.width, config.depth);
    m_terrain.buildQuadtree();

    drawFromAbove(glm::vec2(0.0f), 64.0f);
    float worst = 0.0f;
    int drawn = 0;
    for (int py = 0; py < kRes; ++py)
    {
        for (int px = 0; px < kRes; ++px)
        {
            if (!isDrawn(px, py))
            {
                continue;
            }
            ++drawn;
            const glm::vec2 at = worldOf(px, py);
            worst = std::max(worst, std::abs(heightAt(px, py) - m_terrain.getHeight(at.x, at.y)));
        }
    }
    EXPECT_GT(drawn, kRes * kRes * 9 / 10);
    // The slope is half a meter per texel. A driver may round where between two
    // texels it reads to 1/256.
    EXPECT_LT(worst, 0.01f);
}

// 21-6: the quadtree is square, so a map that is not had a smeared strip beyond
// its short sides.
TEST_F(TerrainDrawnSurfaceTest, AMapThatIsNotSquareStopsAtItsEdges_1556)
{
    for (const glm::ivec2& size : {glm::ivec2(257, 129), glm::ivec2(101, 257)})
    {
        TerrainConfig config;
        config.width = size.x;
        config.depth = size.y;
        config.gridResolution = 17;
        ASSERT_TRUE(m_terrain.initialize(config));
        const float mapWidth = m_terrain.getWorldWidth();
        const float mapDepth = m_terrain.getWorldDepth();
        for (const CDLODNode& node : m_terrain.getNodes())
        {
            EXPECT_LT(node.center.x - node.size, mapWidth);
            EXPECT_GT(node.center.x + node.size, 0.0f);
            EXPECT_LT(node.center.y - node.size, mapDepth);
            EXPECT_GT(node.center.y + node.size, 0.0f);
        }

        // A square around the whole map with room to spare on every side.
        const float span = 330.0f;
        drawFromAbove(0.5f * (glm::vec2(mapWidth, mapDepth) - span), span);
        int outside = 0;
        int missing = 0;
        for (int py = 0; py < kRes; ++py)
        {
            for (int px = 0; px < kRes; ++px)
            {
                const glm::vec2 at = worldOf(px, py);
                const bool isOff = at.x < -1.0f || at.x > mapWidth + 1.0f || at.y < -1.0f
                                || at.y > mapDepth + 1.0f;
                const bool isWellOn = at.x > 1.0f && at.x < mapWidth - 1.0f && at.y > 1.0f
                                   && at.y < mapDepth - 1.0f;
                outside += isOff && isDrawn(px, py);
                missing += isWellOn && !isDrawn(px, py);
            }
        }
        EXPECT_EQ(outside, 0) << size.x << "x" << size.y << ": ground drawn past the map";
        EXPECT_EQ(missing, 0) << size.x << "x" << size.y << ": holes in the map";
    }
}

// 21-3: declaring ten ranges is not enough; each must also be sent.
TEST_F(TerrainDrawnSurfaceTest, EveryLevelsRangeReachesBothShaders_1556)
{
    TerrainConfig config;
    config.width = 65;
    config.depth = 65;
    config.gridResolution = 17;
    config.maxLodLevels = Terrain::MAX_LOD_LEVELS;
    ASSERT_TRUE(m_terrain.initialize(config));
    const std::vector<float>& ranges = m_terrain.getLodRanges();
    ASSERT_EQ(ranges.size(), static_cast<size_t>(Terrain::MAX_LOD_LEVELS));

    drawFromAbove(glm::vec2(0.0f), 64.0f);
    // A set sun leaves no node out, so the flat ground is drawn.
    m_renderer.renderShadow(m_terrain, Camera(glm::vec3(32.0f, 50.0f, 32.0f)),
                            glm::scale(glm::mat4(1.0f), glm::vec3(0.001f)),
                            glm::vec3(1.0f, 0.1f, 0.0f));
    for (const Shader* shader : {&m_renderer.getTerrainShader(), &m_renderer.getShadowShader()})
    {
        for (size_t level = 0; level < ranges.size(); ++level)
        {
            const std::string name = "u_lodRanges[" + std::to_string(level) + "]";
            const GLint location = glGetUniformLocation(shader->getId(), name.c_str());
            ASSERT_GE(location, 0) << name;
            float sent = 0.0f;
            glGetUniformfv(shader->getId(), location, &sent);
            EXPECT_FLOAT_EQ(sent, ranges[level]) << name;
        }
    }
}

// 21-3: levels 9 and 10 are accepted, but the shaders held ranges for eight, so
// the coarsest nodes read past the array.
TEST(TerrainLodLevels, TheShadersHoldARangeForEveryAcceptedLevel_1556)
{
    nlohmann::json settings;
    settings["maxLodLevels"] = Terrain::MAX_LOD_LEVELS;
    EXPECT_TRUE(Terrain::validateJsonConfig(settings));
    settings["maxLodLevels"] = Terrain::MAX_LOD_LEVELS + 1;
    EXPECT_FALSE(Terrain::validateJsonConfig(settings));

    const std::string declaration =
        "uniform float u_lodRanges[" + std::to_string(Terrain::MAX_LOD_LEVELS) + "];";
    for (const char* name : {"terrain.vert.glsl", "terrain_shadow.vert.glsl"})
    {
        std::ifstream in(std::string(VESTIGE_SHADER_DIR) + "/" + name);
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        ASSERT_FALSE(source.empty()) << name;
        EXPECT_NE(source.find(declaration), std::string::npos) << name;
    }
}
