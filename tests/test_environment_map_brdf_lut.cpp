// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_environment_map_brdf_lut.cpp
/// @brief 3D_E-1285 (C-297) — the BRDF lookup table is built once and kept
///        when the environment maps are generated again.
///
/// The table depends only on the BRDF, not on the sky, but every
/// EnvironmentMap::generate deleted and re-rendered it: once at renderer
/// start-up and again for each scene HDRI.

#include "gl_test_fixture.h"

#include "renderer/environment_map.h"
#include "renderer/fullscreen_quad.h"
#include "renderer/shader.h"

#include <gtest/gtest.h>

#include <glad/gl.h>

#include <string>

namespace Vestige::Test
{

namespace
{

constexpr int kLutUnit = 7;

GLuint boundBrdfLut(const EnvironmentMap& envMap)
{
    envMap.bindBrdfLut(kLutUnit);
    glActiveTexture(GL_TEXTURE0 + kLutUnit);
    GLint lut = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lut);
    glBindTextureUnit(kLutUnit, 0);
    glActiveTexture(GL_TEXTURE0);
    return static_cast<GLuint>(lut);
}

}  // namespace

class EnvironmentMapBrdfLutTest : public GLTestFixture {};

TEST_F(EnvironmentMapBrdfLutTest, RegeneratingTheMapsKeepsTheBrdfTable)
{
    EnvironmentMap envMap;
    ASSERT_TRUE(envMap.initialize(std::string(VESTIGE_SHADER_DIR) + "/.."));
    FullscreenQuad quad;
    Shader unusedSkyboxShader;
    envMap.generate(0, false, quad, unusedSkyboxShader);
    const GLuint firstLut = boundBrdfLut(envMap);
    ASSERT_NE(firstLut, 0u);

    // Mark the table with a value the BRDF integral never produces (it stays
    // in [0, 1]); a rebuild would overwrite it.
    const float marker[2] = {7.0f, 7.0f};
    glClearTexImage(firstLut, 0, GL_RG, GL_FLOAT, marker);

    envMap.generate(0, false, quad, unusedSkyboxShader);
    const GLuint secondLut = boundBrdfLut(envMap);
    EXPECT_EQ(secondLut, firstLut);

    float texel[2] = {0.0f, 0.0f};
    glGetTextureSubImage(secondLut, 0, 256, 256, 0, 1, 1, 1, GL_RG, GL_FLOAT,
                         sizeof(texel), texel);
    EXPECT_FLOAT_EQ(texel[0], 7.0f) << "the BRDF table was rebuilt";
    EXPECT_FLOAT_EQ(texel[1], 7.0f) << "the BRDF table was rebuilt";
}

}  // namespace Vestige::Test
