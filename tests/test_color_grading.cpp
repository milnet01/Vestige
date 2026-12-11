// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_color_grading.cpp
/// @brief Unit tests for color grading LUT math (neutral LUT, preset
///        transforms, .cube parsing through the real CubeLoader).
#include "color_grading_test_helpers.h"
#include "gl_test_fixture.h"
#include "renderer/color_grading_lut.h"
#include "renderer/color_grading_presets.h"
#include "test_helpers.h"
#include "utils/cube_loader.h"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <glm/glm.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Vestige;

// =============================================================================
// Neutral preset (the real ColorGradingLut preset 0, read back from the GPU)
// =============================================================================

class ColorGradingLutGlTest : public Vestige::Test::GLTestFixture {};

// Lookup through the LUT is the shader's applyColorGradingLut, covered by
// test_color_grading_parity.cpp.
TEST_F(ColorGradingLutGlTest, NeutralPresetIsTheIdentityLut)
{
    ColorGradingLut lut;
    lut.initialize();
    ASSERT_EQ(lut.getCurrentPresetName(), "Neutral");

    constexpr GLuint kUnit = 5;
    lut.bind(kUnit);
    GLint tex = 0;
    glActiveTexture(GL_TEXTURE0 + kUnit);
    glGetIntegerv(GL_TEXTURE_BINDING_3D, &tex);
    glActiveTexture(GL_TEXTURE0);
    ASSERT_NE(tex, 0);
    const auto texId = static_cast<GLuint>(tex);

    GLint size = 0;
    glGetTextureLevelParameteriv(texId, 0, GL_TEXTURE_WIDTH, &size);
    ASSERT_EQ(size, 32);
    std::vector<unsigned char> data(static_cast<size_t>(size * size * size) * 4);
    glGetTextureImage(texId, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      static_cast<GLsizei>(data.size()), data.data());
    glBindTextureUnit(kUnit, 0);

    EXPECT_EQ(data, ::Vestige::Testing::makeNeutralLutBytes(size));

    // Voxel (r,g,b) sits at ((b * N + g) * N + r) * 4 and holds (r,g,b)/(N-1).
    const auto at = [&](int r, int g, int b)
    {
        return static_cast<size_t>((b * size + g) * size + r) * 4;
    };
    EXPECT_EQ(data[at(0, 0, 0) + 0], 0);
    EXPECT_EQ(data[at(0, 0, 0) + 3], 255);
    EXPECT_EQ(data[at(31, 31, 31) + 0], 255);
    EXPECT_EQ(data[at(31, 31, 31) + 2], 255);
    EXPECT_EQ(data[at(15, 15, 15) + 1], 123);  // 15/31 * 255 = 123.4
    EXPECT_EQ(data[at(31, 0, 0) + 0], 255) << "red runs fastest";
    EXPECT_EQ(data[at(31, 0, 0) + 2], 0);
}

// =============================================================================
// Built-in preset transforms (mirroring ColorGradingLut::initialize)
// =============================================================================

// /test-audit 2026-05-17 Ts19-AC1: these tests previously re-implemented
// the warm/cool/contrast/desaturate formulas locally — a refactor in the
// production lambdas in color_grading_lut.cpp would have left the tests
// silently passing on the old formula. Now they drive
// `Vestige::ColorGradingPresets::*` directly, the same functions
// `addGeneratedPreset` uses, so test/production drift is structurally
// impossible.

TEST(ColorGradingTest, WarmPresetIncreasesRed)
{
    glm::vec3 gray(0.5f, 0.5f, 0.5f);
    glm::vec3 result = ColorGradingPresets::warmGolden(gray);
    EXPECT_GT(result.r, result.b);
}

TEST(ColorGradingTest, CoolPresetIncreasesBlue)
{
    glm::vec3 gray(0.5f, 0.5f, 0.5f);
    glm::vec3 result = ColorGradingPresets::coolBlue(gray);
    EXPECT_GT(result.b, result.r);
}

TEST(ColorGradingTest, HighContrastDarkensShadows)
{
    glm::vec3 dark(0.2f, 0.2f, 0.2f);
    glm::vec3 result = ColorGradingPresets::highContrast(dark);
    EXPECT_LT(result.r, 0.2f);
}

TEST(ColorGradingTest, HighContrastBrightensHighlights)
{
    glm::vec3 bright(0.8f, 0.8f, 0.8f);
    glm::vec3 result = ColorGradingPresets::highContrast(bright);
    EXPECT_GT(result.r, 0.8f);
}

TEST(ColorGradingTest, DesaturatedReducesSaturation)
{
    glm::vec3 red(1.0f, 0.0f, 0.0f);
    glm::vec3 result = ColorGradingPresets::desaturated(red);
    EXPECT_LT(result.r, 1.0f);
    EXPECT_GT(result.g, 0.0f);
    EXPECT_GT(result.b, 0.0f);
}

// =============================================================================
// .cube file parsing (real CubeLoader::load through a temp file)
// =============================================================================

namespace
{

/// A per-test temp .cube path.
std::string cubePath()
{
    return (std::filesystem::temp_directory_path()
            / ("vestige_color_grading_" + Testing::vestigeTestStamp() + ".cube")).string();
}

/// Loads `content` through a temp .cube file that is removed afterwards.
CubeData loadCube(const std::string& content)
{
    const std::string path = cubePath();
    const Testing::ScopedTempFiles cleanup({path});
    {
        std::ofstream out(path, std::ios::binary);
        out << content;
    }
    return CubeLoader::load(path);
}

const char* const kIdentityCube2 =
    "LUT_3D_SIZE 2\n"
    "0.0 0.0 0.0\n"
    "1.0 0.0 0.0\n"
    "0.0 1.0 0.0\n"
    "1.0 1.0 0.0\n"
    "0.0 0.0 1.0\n"
    "1.0 0.0 1.0\n"
    "0.0 1.0 1.0\n"
    "1.0 1.0 1.0\n";

}  // namespace

TEST(ColorGradingTest, CubeLoaderValidFile)
{
    CubeData data = loadCube(std::string("TITLE \"identity\"\n") + kIdentityCube2);
    EXPECT_EQ(data.size, 2);
    EXPECT_EQ(data.title, "identity");
    ASSERT_EQ(data.rgbaData.size(), static_cast<size_t>(2 * 2 * 2 * 4));

    // First entry: (0,0,0) -> black
    EXPECT_EQ(data.rgbaData[0], 0);
    EXPECT_EQ(data.rgbaData[1], 0);
    EXPECT_EQ(data.rgbaData[2], 0);
    EXPECT_EQ(data.rgbaData[3], 255);

    // Last entry: (1,1,1) -> white
    size_t last = (2 * 2 * 2 - 1) * 4;
    EXPECT_EQ(data.rgbaData[last + 0], 255);
    EXPECT_EQ(data.rgbaData[last + 1], 255);
    EXPECT_EQ(data.rgbaData[last + 2], 255);
    EXPECT_EQ(data.rgbaData[last + 3], 255);
}

TEST(ColorGradingTest, CubeLoaderCommentAndDomainLinesSkipped)
{
    CubeData data = loadCube(
        std::string("# This is a comment\n"
                    "DOMAIN_MIN 0.0 0.0 0.0\n"
                    "DOMAIN_MAX 1.0 1.0 1.0\n")
        + kIdentityCube2);
    EXPECT_EQ(data.size, 2);
    EXPECT_EQ(data.rgbaData.size(), static_cast<size_t>(2 * 2 * 2 * 4));
}

TEST(ColorGradingTest, CubeLoaderRejectsSizeBelowTwo)
{
    // A one-entry body would parse if size 1 were accepted.
    EXPECT_EQ(loadCube("LUT_3D_SIZE 0\n").size, 0);
    EXPECT_EQ(loadCube("LUT_3D_SIZE 1\n0.5 0.5 0.5\n").size, 0);
}

TEST(ColorGradingTest, CubeLoaderRejectsSizeAboveMax)
{
    CubeData data = loadCube("LUT_3D_SIZE 129\n0.0 0.0 0.0\n");
    EXPECT_EQ(data.size, 0);
    EXPECT_TRUE(data.rgbaData.empty());
}

TEST(ColorGradingTest, CubeLoaderRejectsMissingSize)
{
    EXPECT_EQ(loadCube("0.0 0.0 0.0\n1.0 1.0 1.0\n").size, 0);
}

TEST(ColorGradingTest, CubeLoaderRejectsWrongEntryCount)
{
    CubeData data = loadCube(
        "LUT_3D_SIZE 2\n"
        "0.0 0.0 0.0\n"
        "1.0 1.0 1.0\n");  // Only 2 entries, need 8
    EXPECT_EQ(data.size, 0);
    EXPECT_TRUE(data.rgbaData.empty());
}

TEST(ColorGradingTest, CubeLoaderMissingFileReturnsEmpty)
{
    EXPECT_EQ(CubeLoader::load(cubePath() + ".absent").size, 0);
}

TEST(ColorGradingTest, CubeLoaderClampsValues)
{
    CubeData data = loadCube(
        "LUT_3D_SIZE 2\n"
        "1.5 -0.5 0.5\n"
        "1.0 0.0 0.0\n"
        "0.0 1.0 0.0\n"
        "1.0 1.0 0.0\n"
        "0.0 0.0 1.0\n"
        "1.0 0.0 1.0\n"
        "0.0 1.0 1.0\n"
        "1.0 1.0 1.0\n");
    ASSERT_EQ(data.size, 2);
    // 1.5 clamps to 1.0, -0.5 clamps to 0.0, 0.5 maps to 128.
    EXPECT_EQ(data.rgbaData[0], 255);
    EXPECT_EQ(data.rgbaData[1], 0);
    EXPECT_EQ(data.rgbaData[2], 128);
}

TEST(ColorGradingTest, CubeLoaderIdentityMatchesNeutralLutLayout)
{
    // A .cube body lists red fastest, then green, then blue: the same
    // B-major layout the neutral LUT and the GPU upload use.
    constexpr int kSize = 4;
    std::string cube = "LUT_3D_SIZE 4\n";
    for (int b = 0; b < kSize; ++b)
    {
        for (int g = 0; g < kSize; ++g)
        {
            for (int r = 0; r < kSize; ++r)
            {
                char line[128];
                std::snprintf(line, sizeof(line), "%.9g %.9g %.9g\n",
                              static_cast<double>(static_cast<float>(r) / (kSize - 1)),
                              static_cast<double>(static_cast<float>(g) / (kSize - 1)),
                              static_cast<double>(static_cast<float>(b) / (kSize - 1)));
                cube += line;
            }
        }
    }

    CubeData data = loadCube(cube);
    ASSERT_EQ(data.size, kSize);
    EXPECT_EQ(data.rgbaData, ::Vestige::Testing::makeNeutralLutBytes(kSize));
}

// =============================================================================
// Half-texel offset correctness
// =============================================================================

// Phase 10.9 Slice 18 Ts1 cleanup: dropped
// `HalfTexelOffsetBlackMapsToOrigin` and `HalfTexelOffsetWhiteMapsToEnd`
// — each computed a constant and asserted it equalled the same
// constant (`0 * 31/32 + 0.5/32 == 0.5/32`, `1 * 31/32 + 0.5/32 ==
// 31.5/32`). No SUT was exercised. The half-texel offset used by the
// production sampler is pinned by `test_color_grading_parity.cpp`'s
// identity-round-trip.
