// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_grass_renderer_gl_state.cpp
/// @brief GrassRenderer::render() leaves the caller's blend, cull and depth
///        state; buildField places each candidate lattice row once.
///
/// The blades draw opaque and two-sided, so the pass turns blending and
/// back-face culling off. The passes after it must find the state they left.
#include "environment/grass_blade.h"
#include "environment/grass_config.h"
#include "environment/grass_placement.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/grass_renderer.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

class GrassRendererGlState : public GLTestFixture
{
protected:
    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        // The GL context is shared by every test: leave GL's defaults.
        glDisable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ZERO);
        glDisable(GL_CULL_FACE);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
    }
};

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

GLint getInt(GLenum name)
{
    GLint value = 0;
    glGetIntegerv(name, &value);
    return value;
}

} // namespace

// 3D_E-0874 lane-05: render() turned blending and culling off and left them off.
TEST_F(GrassRendererGlState, RenderLeavesTheCallersBlendAndCullState)
{
    TerrainConfig terrainConfig;
    terrainConfig.width = 65;
    terrainConfig.depth = 65;
    terrainConfig.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(terrainConfig));

    GrassRenderer grass;
    ASSERT_TRUE(grass.init(assetDir()));
    grass.buildField(terrain, GrassConfig{});
    ASSERT_TRUE(grass.hasField()) << "no blades were placed, so nothing was drawn";

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glEnable(GL_CULL_FACE);

    // Above the middle of the terrain, looking down across it.
    const glm::vec3 eye(32.0f, 6.0f, 20.0f);
    const glm::mat4 view = glm::lookAt(eye, glm::vec3(32.0f, 0.0f, 40.0f), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 200.0f);
    {
        // llvmpipe keeps process-lifetime pipe state from the first draw: not ours.
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        grass.render(projection * view, view, eye, 0.0f, nullptr, nullptr);
    }
    ASSERT_GT(grass.drawnChunkCount(), 0u) << "the camera saw no grass, so nothing was tested";

    EXPECT_EQ(glIsEnabled(GL_BLEND), GL_TRUE) << "blending left off";
    EXPECT_EQ(glIsEnabled(GL_CULL_FACE), GL_TRUE) << "culling left off";
    EXPECT_EQ(getInt(GL_BLEND_SRC_RGB), GL_ONE);
    EXPECT_EQ(getInt(GL_BLEND_DST_RGB), GL_ONE_MINUS_SRC_ALPHA);
    EXPECT_EQ(getInt(GL_BLEND_SRC_ALPHA), GL_ZERO);
    EXPECT_EQ(getInt(GL_BLEND_DST_ALPHA), GL_ONE);

    grass.shutdown();
    terrain.shutdown();
}

// 3D_E-1288 C-509: render() turned depth test and depth writes on and left them on.
TEST_F(GrassRendererGlState, RenderLeavesTheCallersDepthState)
{
    TerrainConfig terrainConfig;
    terrainConfig.width = 65;
    terrainConfig.depth = 65;
    terrainConfig.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(terrainConfig));

    GrassRenderer grass;
    ASSERT_TRUE(grass.init(assetDir()));
    grass.buildField(terrain, GrassConfig{});
    ASSERT_TRUE(grass.hasField()) << "no blades were placed, so nothing was drawn";

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    const glm::vec3 eye(32.0f, 6.0f, 20.0f);
    const glm::mat4 view = glm::lookAt(eye, glm::vec3(32.0f, 0.0f, 40.0f), glm::vec3(0, 1, 0));
    const glm::mat4 projection = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 200.0f);
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        grass.render(projection * view, view, eye, 0.0f, nullptr, nullptr);
    }
    ASSERT_GT(grass.drawnChunkCount(), 0u) << "the camera saw no grass, so nothing was tested";

    GLboolean depthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    EXPECT_EQ(glIsEnabled(GL_DEPTH_TEST), GL_FALSE) << "depth test left on";
    EXPECT_EQ(depthMask, GL_FALSE) << "depth writes left on";

    grass.shutdown();
    terrain.shutdown();
}

// 3D_E-1288 C-508: each chunk restarted its candidate grid at its own min edge
// with an inclusive max edge, so every seam row was placed twice. On flat,
// all-grass ground every candidate is kept but those jittered off the field's
// rim, so the count lies between the lattice without its rim and the whole of it.
// Doubled seam rows would exceed that.
TEST_F(GrassRendererGlState, ChunkSeamsPlaceEachLatticeRowOnce)
{
    TerrainConfig terrainConfig;
    terrainConfig.width = 65;
    terrainConfig.depth = 65;
    terrainConfig.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(terrainConfig));

    GrassConfig cfg;
    cfg.bladesPerSqM = 16.0f;   // a 0.25 m lattice divides the 16 m chunk exactly
    cfg.chunkSize = 16.0f;
    cfg.edgeMargin = 5.0f;

    GrassRenderer grass;
    ASSERT_TRUE(grass.init(assetDir()));
    grass.buildField(terrain, cfg);

    const TerrainConfig& tc = terrain.getConfig();
    const float spanX = static_cast<float>(terrain.getWidth() - 1) * tc.spacingX - 2.0f * cfg.edgeMargin;
    const float spanZ = static_cast<float>(terrain.getDepth() - 1) * tc.spacingZ - 2.0f * cfg.edgeMargin;
    ASSERT_GT(spanX, 2.0f * cfg.chunkSize) << "the field needs at least two seams per axis";
    const long long rowsX = static_cast<long long>(spanX / 0.25f) + 1;
    const long long rowsZ = static_cast<long long>(spanZ / 0.25f) + 1;
    EXPECT_LE(static_cast<long long>(grass.bladeCount()), rowsX * rowsZ)
        << "seam rows were placed more than once";
    EXPECT_GE(static_cast<long long>(grass.bladeCount()), (rowsX - 2) * (rowsZ - 2))
        << "blades inside the field are missing";

    grass.shutdown();
    terrain.shutdown();
}

// 3D_E-1629: the shadow pass clamps depth, so grass between the sun and the
// cascade's near plane still casts. The chunk cull tested the near plane too.
TEST_F(GrassRendererGlState, GrassTowardTheSunFromTheCascadeStillCasts)
{
    TerrainConfig terrainConfig;
    terrainConfig.width = 65;
    terrainConfig.depth = 65;
    terrainConfig.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(terrainConfig));

    GrassRenderer grass;
    ASSERT_TRUE(grass.init(assetDir()));
    grass.buildField(terrain, GrassConfig{});
    ASSERT_TRUE(grass.hasField()) << "no blades were placed, so nothing was drawn";

    const Camera camera(glm::vec3(32.0f, 6.0f, 20.0f), 90.0f, -20.0f);
    // A sun straight overhead. The cascade's box is 100 m wide round `centreX`
    // and starts 500 m below the grass.
    const auto trianglesDrawn = [&](float centreX)
    {
        const glm::vec3 top(centreX, -500.0f, 32.0f);
        const glm::mat4 cascade =
            glm::ortho(-50.0f, 50.0f, -50.0f, 50.0f, 0.0f, 100.0f)
            * glm::lookAt(top, top - glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        GLuint query = 0;
        glCreateQueries(GL_PRIMITIVES_GENERATED, 1, &query);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        {
            Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
            grass.renderShadow(camera, cascade, 0.0f, glm::vec3(1.0f),
                               glm::vec3(0.0f, -1.0f, 0.0f), 100.0f);
        }
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint count = 0;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        glDeleteQueries(1, &query);
        return count;
    };
    EXPECT_GT(trianglesDrawn(32.0f), 0u) << "grass above the cascade cast nothing";
    EXPECT_EQ(trianglesDrawn(1000.0f), 0u) << "grass beside the cascade was drawn into it";

    grass.shutdown();
    terrain.shutdown();
}

// 3D_E-1379: a blade is jittered up to half a cell from its lattice point, so it
// can stand outside its chunk's rectangle and past the field's rim.
class GrassJitterReach : public GrassRendererGlState
{
protected:
    static constexpr float SEAM_X = 21.0f;  // the first chunk ends here: 5 m margin + 16 m
    Terrain m_terrain;
    GrassRenderer m_grass;
    GrassConfig m_config;

    void SetUp() override
    {
        GrassRendererGlState::SetUp();
        if (IsSkipped())
        {
            return;
        }
        TerrainConfig terrainConfig;
        terrainConfig.width = 65;
        terrainConfig.depth = 65;
        terrainConfig.maxLodLevels = 3;
        ASSERT_TRUE(m_terrain.initialize(terrainConfig));
        ASSERT_TRUE(m_grass.init(assetDir()));
        m_config.bladesPerSqM = 1.0f;   // a 1 m lattice: half a metre of jitter
        m_config.chunkSize = 16.0f;
        m_config.edgeMargin = 5.0f;
        m_config.maxLean = 0.0f;        // the lean's own margin would hide the jitter's
        m_config.minLean = 0.0f;
    }

    /// Draws what a box from x0 to x1 sees, over the first row of chunks only.
    void renderSlab(float x0, float x1)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        const glm::vec3 eye(0.5f * (x0 + x1), 20.0f, 12.0f);
        const float half = 0.5f * (x1 - x0);
        const glm::mat4 view = glm::lookAt(eye, eye - glm::vec3(0.0f, 1.0f, 0.0f),
                                           glm::vec3(0.0f, 0.0f, 1.0f));
        const glm::mat4 projection = glm::ortho(-half, half, -4.0f, 4.0f, 0.1f, 40.0f);
        m_grass.render(projection * view, view, eye, 0.0f, nullptr, nullptr);
    }

    std::vector<GrassBlade> readBlades()
    {
        renderSlab(5.0f, 50.0f);
        GLint buffer = 0;
        glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, 0, &buffer);
        std::vector<GrassBlade> blades(static_cast<size_t>(m_grass.bladeCount()));
        glGetNamedBufferSubData(static_cast<GLuint>(buffer), 0,
                                static_cast<GLsizeiptr>(blades.size() * sizeof(GrassBlade)),
                                blades.data());
        return blades;
    }
};

TEST_F(GrassJitterReach, AClearingBesideASeamIsEmpty_1379)
{
    // Its edge stops just short of the second chunk, whose first row of blades
    // is jittered up to half a metre back over the seam.
    GrassClearing clearing;
    clearing.radius = 1.0f;
    clearing.a = {SEAM_X - 1.01f, 0.0f};
    clearing.b = {SEAM_X - 1.01f, 64.0f};
    m_config.clearings = {clearing};
    m_grass.buildField(m_terrain, m_config);

    int inside = 0;
    for (const GrassBlade& blade : readBlades())
    {
        inside += grassClearingKeepChance(blade.rootPos.x, blade.rootPos.z, clearing) <= 0.0f;
    }
    EXPECT_EQ(inside, 0) << "blades stand in the clearing";
}

TEST_F(GrassJitterReach, AChunkIsDrawnWhereItsJitteredBladesStand_1379)
{
    m_grass.buildField(m_terrain, m_config);
    renderSlab(SEAM_X - 0.4f, SEAM_X - 0.1f);
    EXPECT_EQ(m_grass.drawnChunkCount(), 2u)
        << "the second chunk's blades reach half a metre back over the seam";
    renderSlab(SEAM_X - 3.0f, SEAM_X - 2.0f);
    EXPECT_EQ(m_grass.drawnChunkCount(), 1u) << "the margin is wider than the jitter";
}

// 3D_E-1633: what the viewer sees of far grass.
class GrassFarField : public GrassJitterReach
{
protected:
    static constexpr int RES = 128;
    GLuint m_depth = 0;
    GLuint m_fbo = 0;

    void SetUp() override
    {
        GrassJitterReach::SetUp();
        if (IsSkipped())
        {
            return;
        }
        glCreateTextures(GL_TEXTURE_2D, 1, &m_depth);
        glTextureStorage2D(m_depth, 1, GL_DEPTH_COMPONENT32F, RES, RES);
        glCreateFramebuffers(1, &m_fbo);
        glNamedFramebufferTexture(m_fbo, GL_DEPTH_ATTACHMENT, m_depth, 0);
        glNamedFramebufferDrawBuffer(m_fbo, GL_NONE);
        glNamedFramebufferReadBuffer(m_fbo, GL_NONE);
    }

    void TearDown() override
    {
        if (Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &m_fbo);
            glDeleteTextures(1, &m_depth);
        }
        GrassJitterReach::TearDown();
    }

    /// Pixels the field covers, seen level along +z from (32, 1, eyeZ), of the
    /// blades at least `nearest` meters ahead.
    int pixelsCovered(float eyeZ, float nearest)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, RES, RES);
        const float farDepth = 1.0f;
        glClearNamedFramebufferfv(m_fbo, GL_DEPTH, 0, &farDepth);
        glDepthFunc(GL_LESS);
        // Another test may have left the renderer's own depth range.
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        const glm::vec3 eye(32.0f, 1.0f, eyeZ);
        const glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(0.0f, 0.0f, 1.0f),
                                           glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection = glm::perspective(glm::radians(40.0f), 1.0f, nearest, 300.0f);
        m_grass.render(projection * view, view, eye, 0.0f, nullptr, nullptr);
        std::vector<float> depth(static_cast<size_t>(RES) * RES);
        glGetTextureImage(m_depth, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                          static_cast<GLsizei>(depth.size() * sizeof(float)), depth.data());
        return static_cast<int>(std::count_if(depth.begin(), depth.end(),
                                              [](float d) { return d < 1.0f; }));
    }

    void buildBladesOfWidth(float width)
    {
        m_config.minWidth = width;
        m_config.maxWidth = width;
        m_grass.buildField(m_terrain, m_config);
    }
};

TEST_F(GrassFarField, ABladeIsNeverThinnerThanAPixel_1633)
{
    // Thinning would widen the blades that are left.
    m_grass.lodBands().nearMid = 500.0f;
    m_grass.lodBands().midFar = 600.0f;
    m_grass.lodBands().cullDist = 700.0f;
    m_config.bladesPerSqM = 0.25f;  // few enough to stand apart

    // At 35 to 89 m a pixel is 0.2 to 0.5 m wide: one of these blades should
    // cover about what a blade of that width covers.
    buildBladesOfWidth(0.6f);
    const int wide = pixelsCovered(-30.0f, 1.0f);
    buildBladesOfWidth(0.002f);
    const int thin = pixelsCovered(-30.0f, 1.0f);
    ASSERT_GT(wide, 100);
    EXPECT_GT(thin, wide / 3) << "thin blades fall between the pixels";
    EXPECT_LT(thin, wide * 3 / 2) << "thin blades were made wider than a pixel";
}

TEST_F(GrassFarField, NothingIsLeftWhereTheFieldEnds_1633)
{
    m_config.bladesPerSqM = 4.0f;
    buildBladesOfWidth(0.05f);
    m_grass.lodBands().nearMid = 25.0f;
    m_grass.lodBands().midFar = 30.0f;

    // The last two metres before the cull distance.
    m_grass.lodBands().cullDist = 200.0f;
    const int before = pixelsCovered(-1.0f, 58.0f);
    ASSERT_GT(before, 20);
    m_grass.lodBands().cullDist = 60.0f;
    EXPECT_LT(pixelsCovered(-1.0f, 58.0f), before / 10)
        << "blades still stand where their chunk stops being drawn";
}

TEST_F(GrassJitterReach, NoBladesAreCrowdedOntoTheFieldEdge_1379)
{
    m_grass.buildField(m_terrain, m_config);
    int onTheEdge = 0;
    for (const GrassBlade& blade : readBlades())
    {
        const glm::vec3& p = blade.rootPos;
        EXPECT_GE(std::min(p.x, p.z), 5.0f);
        EXPECT_LE(std::max(p.x, p.z), 59.0f);
        onTheEdge += p.x == 5.0f || p.x == 59.0f || p.z == 5.0f || p.z == 59.0f;
    }
    EXPECT_EQ(onTheEdge, 0);
}
