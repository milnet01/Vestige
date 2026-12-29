// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ssao.cpp
/// @brief SSAO tests: kernel generation (`renderer/ssao_kernel.h`, the code
///        the renderer calls) and the depth-to-view-Z helper extracted from
///        `assets/shaders/ssao.frag.glsl`.
#include "gl_test_fixture.h"
#include "renderer/ssao_kernel.h"
#include "shader_parity_helpers.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

using Vestige::kSsaoKernelSize;
using Vestige::makeSsaoKernel;

// =============================================================================
// Kernel sample tests
// =============================================================================

TEST(SSAOTest, KernelHasTheRendererSampleCount)
{
    EXPECT_EQ(makeSsaoKernel(kSsaoKernelSize).size(),
              static_cast<std::size_t>(kSsaoKernelSize));
}

TEST(SSAOTest, KernelSamplesInHemisphere)
{
    for (const auto& sample : makeSsaoKernel(kSsaoKernelSize))
    {
        // All samples must have z >= 0 (hemisphere)
        EXPECT_GE(sample.z, 0.0f);
    }
}

TEST(SSAOTest, KernelBiasTowardSurface)
{
    const auto kernel = makeSsaoKernel(kSsaoKernelSize);

    // Early samples (near surface) should generally be shorter than late samples
    // Compare average length of first quarter vs last quarter
    float earlyAvg = 0.0f;
    float lateAvg = 0.0f;
    const int quarter = kSsaoKernelSize / 4;

    for (int i = 0; i < quarter; i++)
    {
        earlyAvg += glm::length(kernel[static_cast<size_t>(i)]);
    }
    for (int i = kSsaoKernelSize - quarter; i < kSsaoKernelSize; i++)
    {
        lateAvg += glm::length(kernel[static_cast<size_t>(i)]);
    }

    earlyAvg /= static_cast<float>(quarter);
    lateAvg /= static_cast<float>(quarter);

    EXPECT_LT(earlyAvg, lateAvg);
}

// =============================================================================
// viewZFromDepth (ssao.frag.glsl) — reverse-Z: viewZ = -near / depth
// =============================================================================

class SSAODepthTest : public Vestige::Test::GLTestFixture {};

namespace
{

/// Runs the shader's `viewZFromDepth` with the engine's reverse-Z lens: a
/// perspective one with its far plane at infinity, or an orthographic one that
/// reaches u_far when that is above 0.
Vestige::Test::ShaderProgram makeViewZProgram()
{
    const std::string fnSrc = Vestige::Test::extractGlslFunction(
        Vestige::Test::readShaderFile("ssao.frag.glsl"), "viewZFromDepth");
    return Vestige::Test::ShaderProgram(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_depth;\n"
        "uniform float u_near;\n"
        "uniform float u_far;\n"
        "mat4 u_projection;\n"
        + fnSrc +
        "void main() {\n"
        "    u_projection = mat4(1.0);\n"
        "    if (u_far > 0.0)\n"
        "    {\n"
        "        u_projection[2][2] = 1.0 / (u_far - u_near);\n"
        "        u_projection[3][2] = u_far / (u_far - u_near);\n"
        "    }\n"
        "    else\n"
        "    {\n"
        "        u_projection[2][2] = 0.0;\n"
        "        u_projection[2][3] = -1.0;\n"
        "        u_projection[3][2] = u_near;\n"
        "        u_projection[3][3] = 0.0;\n"
        "    }\n"
        "    outColor = vec4(viewZFromDepth(u_depth), 0.0, 0.0, 1.0);\n"
        "}\n");
}

}  // namespace

TEST_F(SSAODepthTest, ViewZIsMinusNearOverDepth)
{
    auto prog = makeViewZProgram();
    ASSERT_TRUE(prog.valid());

    const float nearPlane = 0.1f;
    for (float depth : {1.0f, 0.5f, 0.25f, 0.01f})
    {
        const float viewZ = prog.run({{"u_depth", depth}, {"u_near", nearPlane}}).r;
        EXPECT_FLOAT_EQ(viewZ, -nearPlane / depth) << "depth " << depth;
    }
}

TEST_F(SSAODepthTest, ViewZOfAnOrthographicLensRunsEvenlyFromNearToFar)
{
    auto prog = makeViewZProgram();
    ASSERT_TRUE(prog.valid());

    const float nearPlane = 1.0f;
    const float farPlane = 101.0f;
    for (float depth : {1.0f, 0.75f, 0.5f, 0.25f})
    {
        const float viewZ = prog.run({{"u_depth", depth}, {"u_near", nearPlane}, {"u_far", farPlane}}).r;
        EXPECT_NEAR(viewZ, -(farPlane - depth * (farPlane - nearPlane)), 0.01f) << "depth " << depth;
    }
}

TEST_F(SSAODepthTest, ViewZGuardsAgainstZeroDepth)
{
    auto prog = makeViewZProgram();
    ASSERT_TRUE(prog.valid());

    const float viewZ = prog.run({{"u_depth", 0.0f}, {"u_near", 0.1f}}).r;
    EXPECT_TRUE(std::isfinite(viewZ));
    EXPECT_LT(viewZ, -1.0f) << "depth 0 is the far plane: view Z must be far in front";
}

TEST_F(SSAODepthTest, ViewZDistanceFallsAsDepthRises)
{
    auto prog = makeViewZProgram();
    ASSERT_TRUE(prog.valid());

    float prev = -prog.run({{"u_depth", 0.1f}, {"u_near", 0.1f}}).r;
    for (int i = 2; i <= 10; i++)
    {
        const float depth = static_cast<float>(i) / 10.0f;
        const float dist = -prog.run({{"u_depth", depth}, {"u_near", 0.1f}}).r;
        EXPECT_LT(dist, prev) << "depth " << depth;
        prev = dist;
    }
}
