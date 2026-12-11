// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_transparency.cpp
/// @brief Transparency / alpha blending: material alpha state, the renderer's
///        back-to-front sort, and the shadow shader's `shadowAlphaCutout`
///        extracted and run on the GPU.
#include "gl_test_fixture.h"
#include "renderer/material.h"
#include "renderer/transparent_sort.h"
#include "scene/scene.h"
#include "shader_parity_helpers.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <string>
#include <vector>

// =============================================================================
// AlphaMode default tests
// =============================================================================

TEST(TransparencyTest, DefaultAlphaModeIsOpaque)
{
    Vestige::Material mat;
    EXPECT_EQ(mat.getAlphaMode(), Vestige::AlphaMode::OPAQUE);
}

TEST(TransparencyTest, SetGetAlphaModeMask)
{
    Vestige::Material mat;
    mat.setAlphaMode(Vestige::AlphaMode::MASK);
    EXPECT_EQ(mat.getAlphaMode(), Vestige::AlphaMode::MASK);
}

TEST(TransparencyTest, SetGetAlphaModeBlend)
{
    Vestige::Material mat;
    mat.setAlphaMode(Vestige::AlphaMode::BLEND);
    EXPECT_EQ(mat.getAlphaMode(), Vestige::AlphaMode::BLEND);
}

// =============================================================================
// Alpha cutoff tests
// =============================================================================

TEST(TransparencyTest, DefaultAlphaCutoff)
{
    Vestige::Material mat;
    EXPECT_FLOAT_EQ(mat.getAlphaCutoff(), 0.5f);
}

TEST(TransparencyTest, AlphaCutoffClampLow)
{
    Vestige::Material mat;
    mat.setAlphaCutoff(-0.5f);
    EXPECT_FLOAT_EQ(mat.getAlphaCutoff(), 0.0f);
}

TEST(TransparencyTest, AlphaCutoffClampHigh)
{
    Vestige::Material mat;
    mat.setAlphaCutoff(2.0f);
    EXPECT_FLOAT_EQ(mat.getAlphaCutoff(), 1.0f);
}

// =============================================================================
// Double-sided tests
// =============================================================================

TEST(TransparencyTest, DefaultDoubleSidedIsFalse)
{
    Vestige::Material mat;
    EXPECT_FALSE(mat.isDoubleSided());
}

TEST(TransparencyTest, SetDoubleSided)
{
    Vestige::Material mat;
    mat.setDoubleSided(true);
    EXPECT_TRUE(mat.isDoubleSided());
    mat.setDoubleSided(false);
    EXPECT_FALSE(mat.isDoubleSided());
}

// =============================================================================
// Base color alpha tests
// =============================================================================

TEST(TransparencyTest, DefaultBaseColorAlpha)
{
    Vestige::Material mat;
    EXPECT_FLOAT_EQ(mat.getBaseColorAlpha(), 1.0f);
}

TEST(TransparencyTest, BaseColorAlphaClampLow)
{
    Vestige::Material mat;
    mat.setBaseColorAlpha(-0.5f);
    EXPECT_FLOAT_EQ(mat.getBaseColorAlpha(), 0.0f);
}

TEST(TransparencyTest, BaseColorAlphaClampHigh)
{
    Vestige::Material mat;
    mat.setBaseColorAlpha(2.0f);
    EXPECT_FLOAT_EQ(mat.getBaseColorAlpha(), 1.0f);
}

// =============================================================================
// Back-to-front sort (the renderer's blended-pass order)
// =============================================================================

TEST(TransparencyTest, SortBackToFrontPutsTheFarthestFirst)
{
    const glm::vec3 camPos(0.0f, 0.0f, 1.0f);
    // Distances from the camera: 3, 11 and sqrt(10) (off to the side).
    const glm::vec3 positions[] = {
        {0.0f, 0.0f, -2.0f}, {0.0f, 0.0f, -10.0f}, {3.0f, 0.0f, 0.0f}};
    std::vector<Vestige::SceneRenderData::RenderItem> items(3);
    for (size_t i = 0; i < items.size(); ++i)
    {
        items[i].worldMatrix = glm::translate(glm::mat4(1.0f), positions[i]);
        items[i].entityId = static_cast<uint32_t>(i);
    }

    Vestige::sortBackToFront(items, camPos);

    EXPECT_EQ(items[0].entityId, 1u);
    EXPECT_EQ(items[1].entityId, 2u);
    EXPECT_EQ(items[2].entityId, 0u);
}

// =============================================================================
// Alpha cutout (shadow_depth.frag.glsl::shadowAlphaCutout)
// =============================================================================

class AlphaCutoutShaderTest : public Vestige::Test::GLTestFixture {};

TEST_F(AlphaCutoutShaderTest, DiscardsOnlyMaskFragmentsBelowTheCutoff)
{
    const std::string fnSrc = Vestige::Test::extractGlslFunction(
        Vestige::Test::readShaderFile("shadow_depth.frag.glsl"), "shadowAlphaCutout");
    ASSERT_FALSE(fnSrc.empty());

    Vestige::Test::ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_alpha;\n"
        "uniform float u_cutoff;\n"
        "uniform int   u_mask;\n"
        + fnSrc +
        "void main() {\n"
        "    bool cut = shadowAlphaCutout(u_alpha, u_mask != 0, u_cutoff);\n"
        "    outColor = vec4(cut ? 1.0 : 0.0, 0.0, 0.0, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    auto cutOut = [&](float alpha, float cutoff, int mask)
    {
        return prog.run({{"u_alpha", alpha}, {"u_cutoff", cutoff}, {"u_mask", mask}}).r > 0.5f;
    };

    EXPECT_TRUE(cutOut(0.3f, 0.5f, 1))  << "below the cutoff is discarded";
    EXPECT_FALSE(cutOut(0.5f, 0.5f, 1)) << "alpha equal to the cutoff is kept";
    EXPECT_FALSE(cutOut(0.8f, 0.5f, 1)) << "above the cutoff is kept";
    EXPECT_FALSE(cutOut(0.3f, 0.5f, 0)) << "outside MASK mode nothing is discarded";
}
