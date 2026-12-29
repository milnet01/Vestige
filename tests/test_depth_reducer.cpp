// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_depth_reducer.cpp
/// @brief GL tests for the SDSM depth-range reduction (depth_reduce.comp.glsl).
///
/// The shader reduces each 16x16 group in shared memory before one global
/// atomic per group (3D_E-1146). These tests pin the result: the range over
/// every non-sky pixel, including pixels in partial edge groups.
#include <gtest/gtest.h>

#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/depth_reducer.h"

#include <glad/gl.h>

#include <string>
#include <vector>

using namespace Vestige;

namespace
{

class DepthReducerTest : public Vestige::Test::GLTestFixture
{
};

/// Owns a GL_DEPTH_COMPONENT32F texture filled from a CPU array.
struct DepthTexture
{
    GLuint id = 0;
    DepthTexture(int width, int height, const std::vector<float>& depths)
    {
        glCreateTextures(GL_TEXTURE_2D, 1, &id);
        glTextureStorage2D(id, 1, GL_DEPTH_COMPONENT32F, width, height);
        glTextureSubImage2D(id, 0, 0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT,
                            depths.data());
    }
    ~DepthTexture() { glDeleteTextures(1, &id); }
    DepthTexture(const DepthTexture&) = delete;
    DepthTexture& operator=(const DepthTexture&) = delete;
};

std::string shaderPath()
{
    return std::string(VESTIGE_SHADER_DIR) + "/depth_reduce.comp.glsl";
}

/// Dispatches twice (the read lags one frame), waits for the GPU, reads the bounds.
bool reduce(DepthReducer& reducer, GLuint texture, int width, int height,
            float cameraNear, float& outNear, float& outFar)
{
    reducer.dispatch(texture, width, height);
    reducer.dispatch(texture, width, height);
    glFinish();
    return reducer.readBounds(
        depthTerms(reverseZInfinitePerspective(60.0f, 1.0f, cameraNear)), outNear, outFar);
}

} // namespace

// A 37x21 target leaves partial groups on the right and bottom edges. The
// nearest and farthest pixels sit in those partial groups, and sky pixels
// (depth 0) are scattered throughout, so a group that drops edge pixels or
// counts sky gives the wrong range.
TEST_F(DepthReducerTest, RangeCoversEveryNonSkyPixelIncludingPartialGroups)
{
    Vestige::Test::ScopedLeakCheckDisable leakGuard;
    constexpr int W = 37;
    constexpr int H = 21;
    std::vector<float> depths(static_cast<size_t>(W * H), 0.5f);
    for (size_t i = 0; i < depths.size(); i += 5)
    {
        depths[i] = 0.0f; // sky
    }
    depths[static_cast<size_t>(20 * W + 36)] = 0.9f;  // nearest, bottom-right partial group
    depths[static_cast<size_t>(3 * W + 33)]  = 0.02f; // farthest, right-edge partial group

    DepthTexture tex(W, H, depths);
    DepthReducer reducer;
    ASSERT_TRUE(reducer.init(shaderPath()));

    const float cameraNear = 0.1f;
    float outNear = 0.0f;
    float outFar = 0.0f;
    ASSERT_TRUE(reduce(reducer, tex.id, W, H, cameraNear, outNear, outFar));
    EXPECT_FLOAT_EQ(outNear, cameraNear / 0.9f);
    EXPECT_FLOAT_EQ(outFar, cameraNear / 0.02f);
}

// An all-sky frame has no geometry: the sentinels survive and no bounds are returned.
TEST_F(DepthReducerTest, AllSkyFrameReturnsNoBounds)
{
    Vestige::Test::ScopedLeakCheckDisable leakGuard;
    constexpr int W = 40;
    constexpr int H = 24;
    std::vector<float> depths(static_cast<size_t>(W * H), 0.0f);

    DepthTexture tex(W, H, depths);
    DepthReducer reducer;
    ASSERT_TRUE(reducer.init(shaderPath()));

    float outNear = -1.0f;
    float outFar = -1.0f;
    EXPECT_FALSE(reduce(reducer, tex.id, W, H, 0.1f, outNear, outFar));
}
