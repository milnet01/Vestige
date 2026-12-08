// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_grass_clump_layout.cpp
/// @brief The grass vertex shader reads each blade's clump result at the offsets
///        GrassRenderer uploads it (3D_E-1147).
///
/// GrassRenderer evaluates grassClump once per blade and uploads a tightly packed
/// array of GrassClumpGpu (24 bytes; its static_assert pins the size). This asks
/// the compiled grass.vert.glsl where each BladeClump field lives, so a field
/// reordered on either side fails here instead of silently bending the grass.

#include "environment/grass_clump.h"
#include "gl_test_fixture.h"
#include "renderer/shader.h"

#include <glad/gl.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <string>

using namespace Vestige;

namespace
{

class GrassClumpLayoutTest : public Vestige::Test::GLTestFixture
{
};

/// Byte offset of a storage-buffer variable, or -1 when the program does not have it.
GLint bufferVariableOffset(GLuint program, const char* name)
{
    const GLuint index = glGetProgramResourceIndex(program, GL_BUFFER_VARIABLE, name);
    if (index == GL_INVALID_INDEX)
    {
        return -1;
    }
    const GLenum prop = GL_OFFSET;
    GLint offset = -1;
    glGetProgramResourceiv(program, GL_BUFFER_VARIABLE, index, 1, &prop, 1, nullptr, &offset);
    return offset;
}

GLint topLevelArrayStride(GLuint program, const char* name)
{
    const GLuint index = glGetProgramResourceIndex(program, GL_BUFFER_VARIABLE, name);
    if (index == GL_INVALID_INDEX)
    {
        return -1;
    }
    const GLenum prop = GL_TOP_LEVEL_ARRAY_STRIDE;
    GLint stride = -1;
    glGetProgramResourceiv(program, GL_BUFFER_VARIABLE, index, 1, &prop, 1, nullptr, &stride);
    return stride;
}

} // namespace

TEST_F(GrassClumpLayoutTest, ShaderReadsTheCpuPacking)
{
    Shader grass;
    const std::string dir = VESTIGE_SHADER_DIR;
    ASSERT_TRUE(grass.loadFromFiles(dir + "/grass.vert.glsl", dir + "/grass.frag.glsl"));
    const GLuint prog = grass.getId();

    EXPECT_EQ(bufferVariableOffset(prog, "clumps[0].height"),
              static_cast<GLint>(offsetof(GrassClumpGpu, height)));
    EXPECT_EQ(bufferVariableOffset(prog, "clumps[0].tint"),
              static_cast<GLint>(offsetof(GrassClumpGpu, tint)));
    EXPECT_EQ(bufferVariableOffset(prog, "clumps[0].bend"),
              static_cast<GLint>(offsetof(GrassClumpGpu, bend)));
    EXPECT_EQ(bufferVariableOffset(prog, "clumps[0].phase"),
              static_cast<GLint>(offsetof(GrassClumpGpu, phase)));
    EXPECT_EQ(bufferVariableOffset(prog, "clumps[0].leanDir"),
              static_cast<GLint>(offsetof(GrassClumpGpu, leanDir)));
    EXPECT_EQ(topLevelArrayStride(prog, "clumps[0].height"),
              static_cast<GLint>(sizeof(GrassClumpGpu)));
}
