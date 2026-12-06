// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gl_object.cpp
/// @brief GL buffer and vertex-array names are released by their owners:
///        the RAII wrappers, DebugDraw, BrushPreviewRenderer and the GPU
///        cloth simulator (3D_E-1274, 3D_E-1283).

#include "gl_test_fixture.h"

#include "editor/tools/brush_preview.h"
#include "physics/gpu_cloth_simulator.h"
#include "renderer/debug_draw.h"
#include "renderer/gl_object.h"

#include <gtest/gtest.h>

#include <glad/gl.h>

#include <filesystem>
#include <set>
#include <string>

namespace Vestige::Test
{

namespace
{

constexpr GLuint kScanLimit = 4096;

/// Every buffer name that is live right now.
std::set<GLuint> liveBuffers()
{
    std::set<GLuint> live;
    for (GLuint name = 1; name < kScanLimit; ++name)
    {
        if (glIsBuffer(name) == GL_TRUE)
        {
            live.insert(name);
        }
    }
    return live;
}

/// Every vertex-array name that is live right now.
std::set<GLuint> liveVertexArrays()
{
    std::set<GLuint> live;
    for (GLuint name = 1; name < kScanLimit; ++name)
    {
        if (glIsVertexArray(name) == GL_TRUE)
        {
            live.insert(name);
        }
    }
    return live;
}

std::string assetRoot()
{
    return std::filesystem::path(VESTIGE_SHADER_DIR).parent_path().string();
}

} // namespace

class GlObjectTest : public GLTestFixture {};

TEST_F(GlObjectTest, BufferNameIsDeletedWhenTheOwnerGoes)
{
    GLuint name = 0;
    {
        GlBuffer buffer;
        buffer.create();
        name = buffer.id();
        ASSERT_NE(name, 0u);
        EXPECT_EQ(glIsBuffer(name), GL_TRUE);
    }
    EXPECT_EQ(glIsBuffer(name), GL_FALSE);
}

TEST_F(GlObjectTest, VertexArrayNameIsDeletedWhenTheOwnerGoes)
{
    GLuint name = 0;
    {
        GlVertexArray vao;
        vao.create();
        name = vao.id();
        ASSERT_NE(name, 0u);
        EXPECT_EQ(glIsVertexArray(name), GL_TRUE);
    }
    EXPECT_EQ(glIsVertexArray(name), GL_FALSE);
}

TEST_F(GlObjectTest, MoveTransfersTheNameAndResetDeletesIt)
{
    GlBuffer first;
    first.create();
    const GLuint firstName = first.id();

    GlBuffer second(std::move(first));
    EXPECT_EQ(first.id(), 0u);
    EXPECT_EQ(second.id(), firstName);
    EXPECT_EQ(glIsBuffer(firstName), GL_TRUE);

    second.reset();
    EXPECT_EQ(second.id(), 0u);
    EXPECT_EQ(glIsBuffer(firstName), GL_FALSE);
}

// 3D_E-1274 (C-678): DebugDraw had no destructor, so a DebugDraw that was
// only destroyed (the model viewer's function-static one) kept its GL names.
TEST_F(GlObjectTest, DebugDrawReleasesItsGlNamesWhenDestroyed)
{
    const auto buffersBefore = liveBuffers();
    const auto arraysBefore = liveVertexArrays();
    {
        DebugDraw draw;
        ASSERT_TRUE(draw.initialize(assetRoot()));
        EXPECT_GT(liveBuffers().size(), buffersBefore.size());
    }
    EXPECT_EQ(liveBuffers(), buffersBefore);
    EXPECT_EQ(liveVertexArrays(), arraysBefore);
}

// 3D_E-1274 (C-679): BrushPreviewRenderer now holds its names in the wrappers.
TEST_F(GlObjectTest, BrushPreviewReleasesItsGlNamesWhenDestroyed)
{
    const auto buffersBefore = liveBuffers();
    const auto arraysBefore = liveVertexArrays();
    {
        BrushPreviewRenderer preview;
        ASSERT_TRUE(preview.init(assetRoot()));
        EXPECT_GT(liveBuffers().size(), buffersBefore.size());
    }
    EXPECT_EQ(liveBuffers(), buffersBefore);
    EXPECT_EQ(liveVertexArrays(), arraysBefore);
}

// 3D_E-1283 (C-684): the cloth simulator's buffers are wrapper members.
TEST_F(GlObjectTest, GpuClothSimulatorReleasesItsBuffersWhenDestroyedOrReinitialised)
{
    ClothConfig cfg;
    cfg.width = 6;
    cfg.height = 6;
    cfg.spacing = 0.2f;
    cfg.particleMass = 0.05f;

    const auto buffersBefore = liveBuffers();
    {
        GpuClothSimulator sim;
        sim.setShaderPath(VESTIGE_SHADER_DIR);
        sim.initialize(cfg, /*seed=*/1);
        ASSERT_TRUE(sim.isInitialized());
        EXPECT_GT(liveBuffers().size(), buffersBefore.size());
        sim.initialize(cfg, /*seed=*/2);  // re-initialise must not strand the first set
        ASSERT_TRUE(sim.isInitialized());
    }
    EXPECT_EQ(liveBuffers(), buffersBefore);
}

} // namespace Vestige::Test
