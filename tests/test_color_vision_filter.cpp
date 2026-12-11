// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_color_vision_filter.cpp
/// @brief Phase 10 accessibility coverage for the color-vision-deficiency
///        simulation matrices (Machado, Oliveira & Fernandes 2009).

#include <gtest/gtest.h>

#include "renderer/color_vision_filter.h"

#include <glm/glm.hpp>

using namespace Vestige;

namespace
{
/// Tolerance for matrix/vector comparisons. The published coefficients have
/// six decimals; 1e-4 allows for float rounding of a product.
constexpr float kEps = 1e-4f;

bool approx(const glm::vec3& a, const glm::vec3& b, float eps = kEps)
{
    return std::abs(a.r - b.r) < eps
        && std::abs(a.g - b.g) < eps
        && std::abs(a.b - b.b) < eps;
}
}

// -- Identity / labelling --

TEST(ColorVisionFilter, NormalModeIsIdentity)
{
    glm::mat3 m = colorVisionMatrix(ColorVisionMode::Normal);
    EXPECT_EQ(m, glm::mat3(1.0f));
}

TEST(ColorVisionFilter, LabelsAreHumanReadable)
{
    EXPECT_STREQ(colorVisionModeLabel(ColorVisionMode::Normal),       "Normal");
    EXPECT_STREQ(colorVisionModeLabel(ColorVisionMode::Protanopia),   "Protanopia");
    EXPECT_STREQ(colorVisionModeLabel(ColorVisionMode::Deuteranopia), "Deuteranopia");
    EXPECT_STREQ(colorVisionModeLabel(ColorVisionMode::Tritanopia),   "Tritanopia");
}

// -- Machado coefficients (severity 1.0, Table 1 of the 2009 paper) --
//
// Each dichromat matrix is pinned against the published coefficients. The
// three modes share an identical 9-entry comparison and differ only in
// data, so they collapse into one TEST_P over {mode, expected matrix}.
// glm::mat3's element constructor is column-major, so the values below are
// laid out column-by-column (m[col][row]) — the trailing comment on each
// case shows the same matrix in the paper's rows.
namespace
{
struct MachadoCase
{
    const char* name;
    ColorVisionMode mode;
    glm::mat3 expected;
};

class ColorVisionFilterCoefficients
    : public ::testing::TestWithParam<MachadoCase>
{
};
} // namespace

TEST_P(ColorVisionFilterCoefficients, MatchMachadoSeverityOne)
{
    const MachadoCase& c = GetParam();
    glm::mat3 m = colorVisionMatrix(c.mode);
    for (int col = 0; col < 3; ++col)
    {
        for (int row = 0; row < 3; ++row)
        {
            EXPECT_NEAR(m[col][row], c.expected[col][row], kEps)
                << c.name << " element m[" << col << "][" << row << "]";
        }
    }
}

INSTANTIATE_TEST_SUITE_P(
    AllDichromats,
    ColorVisionFilterCoefficients,
    ::testing::Values(
        MachadoCase{"Protanopia", ColorVisionMode::Protanopia,
            glm::mat3( 0.152286f,  0.114503f, -0.003882f,
                       1.052583f,  0.786281f, -0.048116f,
                      -0.204868f,  0.099216f,  1.051998f)},
            // rows: {0.152286 1.052583 -0.204868} {0.114503 0.786281 0.099216}
            //       {-0.003882 -0.048116 1.051998}
        MachadoCase{"Deuteranopia", ColorVisionMode::Deuteranopia,
            glm::mat3( 0.367322f,  0.280085f, -0.011820f,
                       0.860646f,  0.672501f,  0.042940f,
                      -0.227968f,  0.047413f,  0.968881f)},
            // rows: {0.367322 0.860646 -0.227968} {0.280085 0.672501 0.047413}
            //       {-0.011820 0.042940 0.968881}
        MachadoCase{"Tritanopia", ColorVisionMode::Tritanopia,
            glm::mat3( 1.255528f, -0.078411f,  0.004733f,
                      -0.076749f,  0.930809f,  0.691367f,
                      -0.178779f,  0.147602f,  0.303900f)}),
            // rows: {1.255528 -0.076749 -0.178779} {-0.078411 0.930809 0.147602}
            //       {0.004733 0.691367 0.303900}
    [](const ::testing::TestParamInfo<MachadoCase>& info)
    { return std::string(info.param.name); });

// -- Structural invariants --

TEST(ColorVisionFilter, RowsOfEveryMatrixSumToOne)
{
    // Each simulation matrix maps an achromatic input (equal R=G=B) to the
    // same achromatic output: every row sums to one.
    for (ColorVisionMode mode : {ColorVisionMode::Normal,
                                   ColorVisionMode::Protanopia,
                                   ColorVisionMode::Deuteranopia,
                                   ColorVisionMode::Tritanopia})
    {
        glm::mat3 m = colorVisionMatrix(mode);
        for (int row = 0; row < 3; ++row)
        {
            float sum = m[0][row] + m[1][row] + m[2][row];
            EXPECT_NEAR(sum, 1.0f, kEps)
                << "row " << row
                << " of mode " << colorVisionModeLabel(mode)
                << " sums to " << sum;
        }
    }
}

// Slice 18 Ts4: dropped `AchromaticInputPassesThroughUnchanged` — it's
// a direct consequence of the row-sum-1 property (see
// `RowsOfEveryMatrixSumToOne` above), and `WhiteStaysWhiteForEveryMode`
// below exercises the same invariant with a worked example. Three
// tests, one root invariant.

// -- Characteristic dichromat projections --

TEST(ColorVisionFilter, ProtanopeSeesPureRedAsDark)
{
    // With no L cones, pure red (1,0,0) keeps little of its brightness: a
    // protanope sees it as a dark olive, close to black.
    glm::mat3 m = colorVisionMatrix(ColorVisionMode::Protanopia);
    glm::vec3 result = m * glm::vec3(1.0f, 0.0f, 0.0f);
    EXPECT_NEAR(result.r,  0.152286f, kEps);
    EXPECT_NEAR(result.g,  0.114503f, kEps);
    EXPECT_NEAR(result.b, -0.003882f, kEps);
    EXPECT_LT(result.r, 0.2f);
    EXPECT_LT(result.g, 0.2f);
}

TEST(ColorVisionFilter, DeuteranopeSeesPureGreenShiftedTowardRed)
{
    glm::mat3 m = colorVisionMatrix(ColorVisionMode::Deuteranopia);
    glm::vec3 result = m * glm::vec3(0.0f, 1.0f, 0.0f);
    // Green moves toward a yellow-brown: red now outweighs green.
    EXPECT_NEAR(result.r, 0.860646f, kEps);
    EXPECT_NEAR(result.g, 0.672501f, kEps);
    EXPECT_NEAR(result.b, 0.042940f, kEps);
    EXPECT_GT(result.r, result.g);
}

TEST(ColorVisionFilter, TritanopeSeesPureBlueAsTeal)
{
    glm::mat3 m = colorVisionMatrix(ColorVisionMode::Tritanopia);
    glm::vec3 result = m * glm::vec3(0.0f, 0.0f, 1.0f);
    // S-cone absent: blue keeps some blue and spreads into green; the
    // negative red is clamped to zero by the composite.
    EXPECT_NEAR(result.r, -0.178779f, kEps);
    EXPECT_NEAR(result.g,  0.147602f, kEps);
    EXPECT_NEAR(result.b,  0.303900f, kEps);
}

TEST(ColorVisionFilter, BlackStaysBlackForEveryMode)
{
    for (ColorVisionMode mode : {ColorVisionMode::Protanopia,
                                   ColorVisionMode::Deuteranopia,
                                   ColorVisionMode::Tritanopia})
    {
        glm::mat3 m = colorVisionMatrix(mode);
        EXPECT_TRUE(approx(m * glm::vec3(0.0f), glm::vec3(0.0f)))
            << "mode " << colorVisionModeLabel(mode)
            << " leaks non-zero output from pure black";
    }
}

TEST(ColorVisionFilter, WhiteStaysWhiteForEveryMode)
{
    for (ColorVisionMode mode : {ColorVisionMode::Protanopia,
                                   ColorVisionMode::Deuteranopia,
                                   ColorVisionMode::Tritanopia})
    {
        glm::mat3 m = colorVisionMatrix(mode);
        EXPECT_TRUE(approx(m * glm::vec3(1.0f), glm::vec3(1.0f)))
            << "mode " << colorVisionModeLabel(mode)
            << " does not preserve pure white";
    }
}
