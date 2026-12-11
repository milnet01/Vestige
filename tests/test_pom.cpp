// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_pom.cpp
/// @brief Parallax occlusion mapping: material state, and the shader's
///        `parallaxOcclusionMap` extracted from `scene.frag.glsl` and run on the GPU.
#include "gl_test_fixture.h"
#include "renderer/material.h"
#include "shader_parity_helpers.h"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <glm/glm.hpp>

#include <cmath>
#include <string>
#include <vector>

using namespace Vestige;

// ============================================================================
// MaterialPOMTest — Material class POM state
// ============================================================================

TEST(MaterialPOMTest, DefaultHeightScale)
{
    Material mat;
    EXPECT_FLOAT_EQ(mat.getHeightScale(), 0.05f);
}

TEST(MaterialPOMTest, DefaultPomEnabled)
{
    Material mat;
    EXPECT_TRUE(mat.isPomEnabled());
}

TEST(MaterialPOMTest, HeightMapNullByDefault)
{
    Material mat;
    EXPECT_EQ(mat.getHeightMap(), nullptr);
    EXPECT_FALSE(mat.hasHeightMap());
}

TEST(MaterialPOMTest, HeightScaleClamping)
{
    Material mat;

    // Below minimum
    mat.setHeightScale(-0.5f);
    EXPECT_FLOAT_EQ(mat.getHeightScale(), 0.0f);

    // Above maximum
    mat.setHeightScale(0.5f);
    EXPECT_FLOAT_EQ(mat.getHeightScale(), 0.2f);

    // Within range
    mat.setHeightScale(0.1f);
    EXPECT_FLOAT_EQ(mat.getHeightScale(), 0.1f);

    // Exact boundaries
    mat.setHeightScale(0.0f);
    EXPECT_FLOAT_EQ(mat.getHeightScale(), 0.0f);

    mat.setHeightScale(0.2f);
    EXPECT_FLOAT_EQ(mat.getHeightScale(), 0.2f);
}

TEST(MaterialPOMTest, PomEnableToggle)
{
    Material mat;

    mat.setPomEnabled(false);
    EXPECT_FALSE(mat.isPomEnabled());

    mat.setPomEnabled(true);
    EXPECT_TRUE(mat.isPomEnabled());
}

// ============================================================================
// POMShaderTest — parallaxOcclusionMap from scene.frag.glsl, run on the GPU
// ============================================================================

namespace
{

/// A one-row height map on unit 1, sampled nearest. With one constant value
/// the expected UV follows from the ray depth: a ray that stops at depth d has
/// shifted the UV by `d * viewDirTS.xy * heightScale`, whatever the layer count.
class RowHeightMap
{
public:
    explicit RowHeightMap(const std::vector<float>& row)
    {
        glActiveTexture(GL_TEXTURE1);
        glGenTextures(1, &m_tex);
        glBindTexture(GL_TEXTURE_2D, m_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, static_cast<GLsizei>(row.size()), 1, 0,
                     GL_RED, GL_FLOAT, row.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }

    ~RowHeightMap()
    {
        glBindTexture(GL_TEXTURE_2D, 0);
        glDeleteTextures(1, &m_tex);
        glActiveTexture(GL_TEXTURE0);
    }

    RowHeightMap(const RowHeightMap&) = delete;
    RowHeightMap& operator=(const RowHeightMap&) = delete;

private:
    GLuint m_tex = 0;
};

Vestige::Test::ShaderProgram makePomProgram()
{
    const std::string fnSrc = Vestige::Test::extractGlslFunction(
        Vestige::Test::readShaderFile("scene.frag.glsl"), "parallaxOcclusionMap");
    return Vestige::Test::ShaderProgram(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform sampler2D u_heightMap;\n"
        "uniform float u_heightScale;\n"
        "uniform vec2 u_texCoords;\n"
        "uniform vec3 u_viewDirTS;\n"
        + fnSrc +
        "void main() {\n"
        "    outColor = vec4(parallaxOcclusionMap(u_texCoords, u_viewDirTS), 0.0, 1.0);\n"
        "}\n");
}

glm::vec2 runPom(Vestige::Test::ShaderProgram& prog, const glm::vec3& viewDirTS,
                 float heightScale)
{
    const glm::vec2 texCoords(0.3f, 0.6f);
    const glm::vec4 out = prog.run({{"u_heightMap", 1},
                                    {"u_heightScale", heightScale},
                                    {"u_texCoords", texCoords},
                                    {"u_viewDirTS", viewDirTS}});
    return glm::vec2(out.r, out.g);
}

}  // namespace

class POMShaderTest : public Vestige::Test::GLTestFixture {};

TEST_F(POMShaderTest, FlatTopSurfaceLeavesUVUnchanged)
{
    auto prog = makePomProgram();
    ASSERT_TRUE(prog.valid());
    RowHeightMap heightMap({0.0f});

    for (const glm::vec3& dir : {glm::normalize(glm::vec3(0.6f, 0.0f, 0.8f)),
                                 glm::vec3(0.0f, 0.0f, 1.0f),
                                 glm::vec3(1.0f, 0.0f, 0.0f)})
    {
        const glm::vec2 uv = runPom(prog, dir, 0.1f);
        EXPECT_NEAR(uv.x, 0.3f, 1e-5f);
        EXPECT_NEAR(uv.y, 0.6f, 1e-5f);
    }
}

TEST_F(POMShaderTest, FullDepthShiftsUVByTheWholeScaledViewOffset)
{
    // A height map of 1.0 sends the ray to the bottom of the height field, so
    // the UV moves by viewDirTS.xy * heightScale at every viewing angle,
    // grazing included.
    auto prog = makePomProgram();
    ASSERT_TRUE(prog.valid());
    RowHeightMap heightMap({1.0f});

    const float heightScale = 0.1f;
    for (const glm::vec3& dir : {glm::vec3(1.0f, 0.0f, 0.0f),   // grazing
                                 glm::normalize(glm::vec3(0.6f, 0.0f, 0.8f)),
                                 glm::normalize(glm::vec3(0.3f, 0.5f, 0.4f))})
    {
        const glm::vec2 uv = runPom(prog, dir, heightScale);
        EXPECT_NEAR(uv.x, 0.3f - dir.x * heightScale, 1e-4f)
            << "dir (" << dir.x << "," << dir.y << "," << dir.z << ")";
        EXPECT_NEAR(uv.y, 0.6f - dir.y * heightScale, 1e-4f)
            << "dir (" << dir.x << "," << dir.y << "," << dir.z << ")";
    }
}

TEST_F(POMShaderTest, HalfDepthShiftsUVByHalfTheViewOffset)
{
    auto prog = makePomProgram();
    ASSERT_TRUE(prog.valid());
    RowHeightMap heightMap({0.5f});

    const float heightScale = 0.1f;
    const glm::vec3 dir = glm::normalize(glm::vec3(0.6f, 0.2f, 0.5f));
    const glm::vec2 uv = runPom(prog, dir, heightScale);
    EXPECT_NEAR(uv.x, 0.3f - 0.5f * dir.x * heightScale, 1e-4f);
    EXPECT_NEAR(uv.y, 0.6f - 0.5f * dir.y * heightScale, 1e-4f);
}

TEST_F(POMShaderTest, StraightDownViewNeverShiftsUV)
{
    auto prog = makePomProgram();
    ASSERT_TRUE(prog.valid());
    RowHeightMap heightMap({1.0f});

    const glm::vec2 uv = runPom(prog, glm::vec3(0.0f, 0.0f, 1.0f), 0.2f);
    EXPECT_NEAR(uv.x, 0.3f, 1e-5f);
    EXPECT_NEAR(uv.y, 0.6f, 1e-5f);
}

TEST_F(POMShaderTest, WallIsFoundWithinOneLayerStepAtAGrazingView)
{
    // The ray starts in a hole (depth 1) and meets a wall (depth 0) on its way
    // toward -u. The refinement lands between the last two samples, so the hit
    // is within one layer step of the wall, and the step follows the layer
    // count the shader picks for this angle, mix(32, 8, |z|).
    auto prog = makePomProgram();
    ASSERT_TRUE(prog.valid());

    constexpr int kWidth = 256;
    const float heightScale = 0.1f;
    const glm::vec3 dir = glm::normalize(glm::vec3(0.995f, 0.0f, 0.1f));
    const float layers = glm::mix(32.0f, 8.0f, std::abs(dir.z));
    const float step = dir.x * heightScale / layers;

    // Walls at many texel edges between the start (u = 0.3) and full depth,
    // so the sample positions fall at different points between them.
    for (int wallTexel = 56; wallTexel <= 74; ++wallTexel)
    {
        std::vector<float> row(kWidth);
        for (int t = 0; t < kWidth; ++t)
        {
            row[static_cast<size_t>(t)] = (t >= wallTexel) ? 1.0f : 0.0f;
        }
        RowHeightMap heightMap(row);

        const float wall = static_cast<float>(wallTexel) / static_cast<float>(kWidth);
        const glm::vec2 uv = runPom(prog, dir, heightScale);
        EXPECT_LE(std::abs(uv.x - wall), step + 1e-5f) << "wall at texel " << wallTexel;
        EXPECT_NEAR(uv.y, 0.6f, 1e-5f) << "wall at texel " << wallTexel;
    }
}
