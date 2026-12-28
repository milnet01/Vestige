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

/// A one-row height map on unit 1, sampled nearest. Height 1 is the surface
/// plane and height 0 is `heightScale` below it. With one constant value the
/// expected UV follows from the ray depth, 1 - height: a ray that stops at
/// depth d has shifted the UV by `d * viewDirTS.xy * heightScale`, whatever the
/// layer count. With `width` given, `texels` holds rows of that length.
class RowHeightMap
{
public:
    explicit RowHeightMap(const std::vector<float>& texels, int width = 0)
    {
        const int columns = (width > 0) ? width : static_cast<int>(texels.size());
        const int rows = static_cast<int>(texels.size()) / columns;
        glActiveTexture(GL_TEXTURE1);
        glGenTextures(1, &m_tex);
        glBindTexture(GL_TEXTURE_2D, m_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, columns, rows, 0,
                     GL_RED, GL_FLOAT, texels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        // ShaderProgram binds its render target to the active unit.
        glActiveTexture(GL_TEXTURE0);
    }

    ~RowHeightMap()
    {
        glActiveTexture(GL_TEXTURE1);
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
    RowHeightMap heightMap({1.0f});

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
    // A height map of 0.0 sends the ray to the bottom of the height field, so
    // the UV moves by viewDirTS.xy * heightScale at every viewing angle,
    // grazing included.
    auto prog = makePomProgram();
    ASSERT_TRUE(prog.valid());
    RowHeightMap heightMap({0.0f});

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
    RowHeightMap heightMap({0.0f});

    const glm::vec2 uv = runPom(prog, glm::vec3(0.0f, 0.0f, 1.0f), 0.2f);
    EXPECT_NEAR(uv.x, 0.3f, 1e-5f);
    EXPECT_NEAR(uv.y, 0.6f, 1e-5f);
}

TEST_F(POMShaderTest, WallIsFoundWithinOneLayerStepAtAGrazingView)
{
    // The ray starts in a hole (height 0) and meets a wall (height 1) on its way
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
            row[static_cast<size_t>(t)] = (t >= wallTexel) ? 0.0f : 1.0f;
        }
        RowHeightMap heightMap(row);

        const float wall = static_cast<float>(wallTexel) / static_cast<float>(kWidth);
        const glm::vec2 uv = runPom(prog, dir, heightScale);
        EXPECT_LE(std::abs(uv.x - wall), step + 1e-5f) << "wall at texel " << wallTexel;
        EXPECT_NEAR(uv.y, 0.6f, 1e-5f) << "wall at texel " << wallTexel;
    }
}

TEST_F(POMShaderTest, WhiteSquareStandsOutAndShadowsTheSideAwayFromTheLight)
{
    // 3D_E-1644: the view march read the map as depth, so a white square sank
    // into the surface while its shadow was cast as if it stood out. One white
    // square (height 1) on black (height 0), u and v 0.4 to 0.6, seen from +u
    // and lit from -u, through the same calls main() makes.
    constexpr int kSize = 100;
    std::vector<float> texels(kSize * kSize, 0.0f);
    for (int y = 40; y < 60; ++y)
    {
        for (int x = 40; x < 60; ++x)
        {
            texels[static_cast<size_t>(y * kSize + x)] = 1.0f;
        }
    }
    RowHeightMap heightMap(texels, kSize);

    const std::string scene = Vestige::Test::readShaderFile("scene.frag.glsl");
    Vestige::Test::ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform sampler2D u_heightMap;\n"
        "uniform float u_heightScale;\n"
        "uniform vec2 u_texCoords;\n"
        "uniform vec3 u_viewDirTS;\n"
        "uniform vec3 u_lightDirTS;\n"
        + Vestige::Test::extractGlslFunction(scene, "parallaxOcclusionMap") + "\n"
        + Vestige::Test::extractGlslFunction(scene, "pomSelfShadow") + "\n" +
        "void main() {\n"
        "    vec2 uv = parallaxOcclusionMap(u_texCoords, u_viewDirTS);\n"
        "    float height = texture(u_heightMap, uv).r;\n"
        "    outColor = vec4(uv, height, pomSelfShadow(uv, u_lightDirTS, height));\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    const float heightScale = 0.1f;
    const glm::vec3 view = glm::normalize(glm::vec3(0.8f, 0.0f, 0.6f));
    const glm::vec3 light = glm::normalize(glm::vec3(-0.8f, 0.0f, 0.6f));
    const float fullShift = view.x * heightScale;
    const float step = fullShift / glm::mix(32.0f, 8.0f, view.z);
    const auto at = [&](float u)
    {
        return prog.run({{"u_heightMap", 1}, {"u_heightScale", heightScale},
                         {"u_texCoords", glm::vec2(u, 0.5f)}, {"u_viewDirTS", view},
                         {"u_lightDirTS", light}});
    };

    // The top of the square is the surface plane: it stays where it is, lit.
    const glm::vec4 top = at(0.5f);
    EXPECT_NEAR(top.r, 0.5f, 1e-4f) << "the white square sank into the surface";
    EXPECT_FLOAT_EQ(top.b, 1.0f);
    EXPECT_FLOAT_EQ(top.a, 1.0f);

    // Just past its edge on the viewer's side, its wall blocks the view of the
    // ground behind that edge.
    const glm::vec4 wall = at(0.6f + 0.5f * fullShift);
    EXPECT_NEAR(wall.r, 0.6f, step + 1e-4f) << "the square shows no side to the viewer";

    // The ground lies the full height below, and the square's shadow falls on
    // the side away from the light only.
    const glm::vec4 awayFromLight = at(0.62f + fullShift);
    EXPECT_NEAR(awayFromLight.r, 0.62f, 1e-4f);
    EXPECT_FLOAT_EQ(awayFromLight.b, 0.0f);
    EXPECT_LT(awayFromLight.a, 0.5f) << "no shadow on the side away from the light";
    const glm::vec4 towardLight = at(0.3f + fullShift);
    EXPECT_NEAR(towardLight.r, 0.3f, 1e-4f);
    EXPECT_FLOAT_EQ(towardLight.a, 1.0f) << "a shadow on the side toward the light";
}
