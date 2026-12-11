// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_light_zero_distance.cpp
/// @brief A surface exactly at a point or spot light's position shades like
///        one just in front of the light along its normal, never NaN or
///        black (review 2026-12-03, C-374).
///
/// Copies the four point/spot lighting functions out of the shipped
/// scene.frag.glsl, with their helpers, into a one-pixel shader. Shadow
/// lookups are stubbed to "no shadow map".
#include "gl_test_fixture.h"
#include "shader_parity_helpers.h"

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <string>

namespace Vestige::Test
{

namespace
{

std::string buildLightShader()
{
    const std::string& scene = readShaderFile("scene.frag.glsl");
    std::string fns;
    for (const char* name : {"safeNormalize", "distributionGGX", "geometrySchlickGGX",
                             "geometrySmith", "fresnelSchlick", "calcClearcoatLobe",
                             "sssFrontScatter", "sssBackScatter", "calcPointLight",
                             "calcSpotLight", "calcPointLightPBR", "calcSpotLightPBR"})
    {
        fns += extractGlslFunction(scene, name) + "\n";
    }

    return std::string(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "const float PI = 3.14159265359;\n"
        "const float SSS_MAX_WRAP   = 0.5;\n"
        "const float SSS_DISTORTION = 0.2;\n"
        "const float SSS_POWER      = 4.0;\n"
        "const float SSS_SCALE      = 1.0;\n"
        "uniform vec3 v_fragPosition;\n"
        "uniform vec3 u_materialSpecular;\n"
        "uniform float u_materialShininess;\n"
        "uniform vec3 u_pointLights_position[1];\n"
        "uniform vec3 u_pointLights_ambient[1];\n"
        "uniform vec3 u_pointLights_diffuse[1];\n"
        "uniform vec3 u_pointLights_specular[1];\n"
        "uniform float u_pointLights_constant[1];\n"
        "uniform float u_pointLights_linear[1];\n"
        "uniform float u_pointLights_quadratic[1];\n"
        "uniform vec3 u_spotLights_position[1];\n"
        "uniform vec3 u_spotLights_direction[1];\n"
        "uniform vec3 u_spotLights_ambient[1];\n"
        "uniform vec3 u_spotLights_diffuse[1];\n"
        "uniform vec3 u_spotLights_specular[1];\n"
        "uniform float u_spotLights_innerCutoff[1];\n"
        "uniform float u_spotLights_outerCutoff[1];\n"
        "uniform float u_spotLights_constant[1];\n"
        "uniform float u_spotLights_linear[1];\n"
        "uniform float u_spotLights_quadratic[1];\n"
        "uniform float u_clearcoat;\n"
        "uniform float u_clearcoatRoughness;\n"
        "uniform float u_subsurfaceStrength;\n"
        "uniform vec3  u_subsurfaceColor;\n"
        "uniform float u_subsurfaceThickness;\n"
        "uniform int  u_mode;\n"
        "uniform vec3 u_N;\n"
        "uniform vec3 u_V;\n"
        "int findPointShadowIndex(int lightIdx) { return -1; }\n"
        "float calcPointShadow(int shadowIdx, vec3 fragPos, vec3 lightPos, vec3 normal)"
        " { return 0.0; }\n")
        + fns +
        "void main()\n"
        "{\n"
        "    vec3 base = vec3(0.8, 0.6, 0.4);\n"
        "    vec3 diffuseDirect;\n"
        "    vec3 c;\n"
        "    if (u_mode == 0) c = calcPointLight(0, u_N, u_V, base);\n"
        "    else if (u_mode == 1) c = calcSpotLight(0, u_N, u_V, base);\n"
        "    else if (u_mode == 2) c = calcPointLightPBR(0, u_N, u_V, v_fragPosition, base,"
        " 0.0, 0.5, vec3(0.04), diffuseDirect);\n"
        "    else c = calcSpotLightPBR(0, u_N, u_V, v_fragPosition, base,"
        " 0.0, 0.5, vec3(0.04), diffuseDirect);\n"
        "    outColor = vec4(c, 1.0);\n"
        "}\n";
}

}  // namespace

class LightZeroDistanceTest : public GLTestFixture {};

TEST_F(LightZeroDistanceTest, SurfaceAtTheLightShadesLikeOneJustInFront)
{
    ShaderProgram prog(buildLightShader());
    ASSERT_TRUE(prog.valid());

    const glm::vec3 lightPos(1.0f, 2.0f, 3.0f);
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    const glm::vec3 V = glm::normalize(glm::vec3(0.0f, 0.6f, 0.8f));
    // 1 mm in front of the light, against the normal: the light sits on the
    // normal, so its direction is N and its attenuation all but 1/constant.
    const glm::vec3 nearPos = lightPos - N * 1.0e-3f;

    UniformTable u = {
        {"u_materialSpecular", glm::vec3(0.5f)},
        {"u_materialShininess", 32.0f},
        {"u_pointLights_position", lightPos},
        {"u_pointLights_ambient", glm::vec3(0.05f)},
        {"u_pointLights_diffuse", glm::vec3(1.0f)},
        {"u_pointLights_specular", glm::vec3(1.0f)},
        {"u_pointLights_constant", 1.0f},
        {"u_pointLights_linear", 0.09f},
        {"u_pointLights_quadratic", 0.032f},
        {"u_spotLights_position", lightPos},
        {"u_spotLights_direction", -N},  // shining onto the surface
        {"u_spotLights_ambient", glm::vec3(0.05f)},
        {"u_spotLights_diffuse", glm::vec3(1.0f)},
        {"u_spotLights_specular", glm::vec3(1.0f)},
        {"u_spotLights_innerCutoff", 0.9f},
        {"u_spotLights_outerCutoff", 0.8f},
        {"u_spotLights_constant", 1.0f},
        {"u_spotLights_linear", 0.09f},
        {"u_spotLights_quadratic", 0.032f},
        {"u_clearcoat", 0.0f},
        {"u_clearcoatRoughness", 0.1f},
        {"u_subsurfaceStrength", 0.0f},
        {"u_subsurfaceColor", glm::vec3(1.0f)},
        {"u_subsurfaceThickness", 0.5f},
        {"u_N", N},
        {"u_V", V},
    };

    const char* names[] = {"calcPointLight", "calcSpotLight", "calcPointLightPBR",
                           "calcSpotLightPBR"};
    for (int mode = 0; mode < 4; ++mode)
    {
        u["u_mode"] = mode;
        u["v_fragPosition"] = nearPos;
        const glm::vec4 nearLight = prog.run(u);
        u["v_fragPosition"] = lightPos;
        const glm::vec4 atLight = prog.run(u);

        for (int ch = 0; ch < 3; ++ch)
        {
            ASSERT_TRUE(std::isfinite(nearLight[ch])) << names[mode];
            EXPECT_TRUE(std::isfinite(atLight[ch])) << names[mode] << " channel " << ch;
            EXPECT_NEAR(atLight[ch], nearLight[ch], 1.0e-3f * (1.0f + nearLight[ch]))
                << names[mode] << " channel " << ch;
        }
    }
}

}  // namespace Vestige::Test
