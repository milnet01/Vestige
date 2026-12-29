// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_water_renderer_gl_state.cpp
/// @brief WaterRenderer::render() leaves the caller's depth-write mask, and a
///        water mesh is not rebuilt while nothing changed.
///
/// Water is transparent, so the pass turns depth writes off while it draws.
/// It used to turn them back on at the end, whatever the caller had.
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/water_renderer.h"
#include "scene/water_surface.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

class WaterRendererGlState : public GLTestFixture
{
protected:
    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        // The GL context is shared by every test: leave GL's default.
        glDepthMask(GL_TRUE);
    }
};

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

} // namespace

// 3D_E-1289 C-524: render() set depth writes on at the end instead of
// restoring the caller's mask.
TEST_F(WaterRendererGlState, RenderLeavesTheCallersDepthMask)
{
    WaterRenderer water;
    ASSERT_TRUE(water.init(assetDir()));
    WaterSurfaceComponent surface;
    const std::vector<WaterRenderItem> items = {{&surface, glm::mat4(1.0f)}};
    Camera camera;

    // Both ways: the pass itself turns depth writes off.
    for (const GLboolean callersMask : {GLboolean{GL_FALSE}, GLboolean{GL_TRUE}})
    {
        glDepthMask(callersMask);
        {
            // llvmpipe keeps process-lifetime pipe state from the first draw: not ours.
            Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
            water.render(items, camera, 1.0f, camera.getProjectionMatrix(1.0f), 0.0f,
                         glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f), 0);
        }

        GLboolean depthMask = GL_FALSE;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        EXPECT_EQ(depthMask, callersMask);
    }
    water.shutdown();
}

// 3D_E-1214: the mesh is built with a grid size cut to 2..256. Comparing that
// with the uncut setting rebuilt the mesh on every draw.
TEST_F(WaterRendererGlState, OutOfRangeGridSizeIsBuiltOnce)
{
    for (const int requested : {-7, 1, 300})
    {
        SCOPED_TRACE(requested);
        WaterSurfaceComponent surface;
        surface.getConfig().gridResolution = requested;
        surface.rebuildMeshIfNeeded();
        const GLuint vao = surface.getVao();
        ASSERT_NE(vao, 0u);

        // A rebuilt mesh may get the same id again, so mark this one.
        constexpr GLuint UNUSED_ATTRIBUTE = 7;
        glEnableVertexArrayAttrib(vao, UNUSED_ATTRIBUTE);
        surface.rebuildMeshIfNeeded();

        ASSERT_EQ(surface.getVao(), vao);
        GLint marked = GL_FALSE;
        glGetVertexArrayIndexediv(vao, UNUSED_ATTRIBUTE, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &marked);
        EXPECT_EQ(marked, GL_TRUE) << "the mesh was rebuilt with nothing changed";
    }
}
