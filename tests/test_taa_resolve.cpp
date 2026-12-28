// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_taa_resolve.cpp
/// @brief When the TAA resolve keeps a pixel's history and when it drops it (3D_E-1801).
///
/// The scene is drawn with a new sub-pixel shift each frame, so a pixel that
/// loses its history shows the raw, shifted frame: it blinks in a still picture
/// and shimmers in a moving one. Each case runs the engine's own shader once.

#include "gl_pass_helpers.h"
#include "gl_test_fixture.h"

#include "renderer/shader.h"

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include <functional>
#include <limits>
#include <vector>

namespace
{

using Vestige::Shader;
using Vestige::Test::drawFullScreenRed;
using Vestige::Test::FloatTexture;
using Vestige::Test::GLTestFixture;
using Vestige::Test::passShaderPath;

class TaaResolveTest : public GLTestFixture {};

constexpr int kSize = 16;

std::vector<float> image(const std::function<float(int column)>& value)
{
    std::vector<float> texels;
    for (int i = 0; i < kSize * kSize; ++i)
    {
        texels.push_back(value(i % kSize));
    }
    return texels;
}

/// One resolve's inputs; the helpers' textures hold the red channel only.
struct Inputs
{
    std::vector<float> current;
    std::vector<float> history;
    std::function<float(int column)> motionInPixels = [](int) { return 0.0f; };  ///< to the right
    std::vector<float> currentNormal = image([](int) { return 0.0f; });  ///< 0: none written
    std::vector<float> previousNormal = image([](int) { return 0.0f; });
};

std::vector<float> resolve(const Inputs& in)
{
    Shader shader;
    if (!shader.loadFromFiles(passShaderPath("screen_quad.vert.glsl"),
                              passShaderPath("taa_resolve.frag.glsl")))
    {
        return std::vector<float>(static_cast<std::size_t>(kSize) * kSize, -1.0f);
    }
    const FloatTexture current(kSize, kSize, in.current);
    const FloatTexture history(kSize, kSize, in.history);
    const FloatTexture motionVectors(
        kSize, kSize, image([&](int column) { return in.motionInPixels(column) / kSize; }));
    const FloatTexture currentNormal(kSize, kSize, in.currentNormal);
    const FloatTexture previousNormal(kSize, kSize, in.previousNormal);

    shader.use();
    current.bind(0);
    history.bind(1);
    motionVectors.bind(2);
    currentNormal.bind(3);
    previousNormal.bind(4);
    shader.setInt("u_currentTexture", 0);
    shader.setInt("u_historyTexture", 1);
    shader.setInt("u_motionVectorTexture", 2);
    shader.setInt("u_currentNormal", 3);
    shader.setInt("u_prevNormal", 4);
    shader.setFloat("u_feedbackFactor", 0.95f);
    shader.setVec2("u_texelSize", glm::vec2(1.0f / kSize));
    shader.setFloat("u_disocclusionAlpha", 1.0f);
    std::vector<float> out = drawFullScreenRed(kSize, kSize);
    out.resize(static_cast<std::size_t>(kSize) * kSize, -1.0f);
    return out;
}

/// The result in the middle row.
float at(const std::vector<float>& out, int column)
{
    return out[static_cast<std::size_t>(kSize / 2) * kSize + static_cast<std::size_t>(column)];
}

/// Stripes one pixel wide over a grey history that lies inside their range.
Inputs stripes()
{
    Inputs in;
    in.current = image([](int column) { return column % 2 == 0 ? 0.0f : 1.0f; });
    in.history = image([](int) { return 0.5f; });
    return in;
}

} // namespace

TEST_F(TaaResolveTest, MotionAloneDoesNotFadeTheHistory)
{
    Inputs in = stripes();
    const float still = at(resolve(in), 10);
    EXPECT_GT(still, 0.45f) << "column 10 is black now, so this is the history";
    in.motionInPixels = [](int) { return 6.0f; };
    EXPECT_NEAR(at(resolve(in), 10), still, 1.0e-3f);
}

TEST_F(TaaResolveTest, ALineThinnerThanThePixelKeepsItsHistory)
{
    Inputs in;
    // The line was on column 7 and the shift moved it to column 8.
    in.current = image([](int column) { return column == 8 ? 1.0f : 0.0f; });
    in.history = image([](int) { return 1.0f; });
    EXPECT_GT(at(resolve(in), 7), 0.9f);
    EXPECT_LT(at(resolve(in), 4), 1.0e-3f) << "no line near: the old one must not trail";
}

TEST_F(TaaResolveTest, ASilhouetteKeepsItsHistoryAndANewSurfaceDoesNot)
{
    Inputs in = stripes();
    const std::vector<float> kept = resolve(in);

    // The edge between two surfaces, facing opposite ways, moved by one pixel.
    in.currentNormal = image([](int column) { return column < 9 ? 1.0f : -1.0f; });
    in.previousNormal = image([](int column) { return column < 8 ? 1.0f : -1.0f; });
    EXPECT_NEAR(at(resolve(in), 8), at(kept, 8), 1.0e-3f);

    // The surface that was here is next to the pixel only because it moved off it.
    in.motionInPixels = [](int column) { return column < 9 ? 0.0f : 2.0f; };
    EXPECT_LT(at(resolve(in), 8), 1.0e-3f);

    // The surface that was here is nowhere near now.
    in.motionInPixels = [](int) { return 0.0f; };
    in.currentNormal = image([](int) { return 1.0f; });
    in.previousNormal = image([](int) { return -1.0f; });
    EXPECT_LT(at(resolve(in), 8), 1.0e-3f);
}

TEST_F(TaaResolveTest, APixelTooBrightForItsFormatIsNotShownBlack)
{
    Inputs in;
    in.current = image([](int column)
                       { return column == 8 ? std::numeric_limits<float>::infinity() : 0.5f; });
    in.history = image([](int) { return 0.5f; });
    EXPECT_GT(at(resolve(in), 8), 0.45f);
}

// A spark, a raindrop or a glint crosses more than its width per frame and has no
// motion vector, so its history is the dark behind it. The history's large share and
// the weighting by luminance together showed it at a two-hundredth of its brightness.
TEST_F(TaaResolveTest, AFastBrightSpotKeepsATenthOfItsLight)
{
    for (const float light : {2.0f, 10.0f, 100.0f})
    {
        SCOPED_TRACE(light);
        Inputs in;
        in.current = image([light](int column) { return column == 8 ? light : 0.0f; });
        in.history = image([](int) { return 0.0f; });
        EXPECT_GT(at(resolve(in), 8), 0.099f * light);
    }
}

// The same brightness where the history already holds light, there or in the next
// pixel, is a thin still thing the shift moved: it keeps its history.
TEST_F(TaaResolveTest, ABrightLineThatOnlyShiftedIsNotNewLight)
{
    Inputs in;
    in.current = image([](int column) { return column == 8 ? 2.0f : 0.0f; });
    in.history = image([](int column) { return column == 7 || column == 8 ? 1.0f : 0.0f; });
    const float held = at(resolve(in), 8);
    EXPECT_LT(held, 1.05f);
    in.history = image([](int column) { return column == 7 ? 1.0f : 0.0f; });
    EXPECT_LT(at(resolve(in), 8), 0.099f * 2.0f);
}
