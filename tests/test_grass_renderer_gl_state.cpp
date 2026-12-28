// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_grass_renderer_gl_state.cpp
/// @brief GrassRenderer::render() leaves the caller's blend, cull and depth
///        state; buildField places each candidate lattice row once.
///
/// The blades draw opaque and two-sided, so the pass turns blending and
/// back-face culling off. The passes after it must find the state they left.
#include "environment/grass_config.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/grass_renderer.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <string>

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
// all-grass ground every candidate is kept, so the blade count is the lattice size.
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
    EXPECT_EQ(static_cast<long long>(grass.bladeCount()), rowsX * rowsZ)
        << "seam rows were placed more than once";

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
