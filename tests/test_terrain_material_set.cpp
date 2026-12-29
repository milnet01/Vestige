// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_material_set.cpp
/// @brief Slice A1 unit tests — height-blend parity (pure) + TerrainMaterialSet load.
///
/// The blend tests are GL-free (pure header), but for the ones that run the shader's
/// own functions beside them. The load tests need a GL context and generate
/// their own tiny fixture images at runtime via stb_image_write, so no binary
/// fixtures are committed.
#include "environment/terrain.h"
#include "environment/terrain_material_blend.h"
#include "environment/terrain_material_set.h"

#include "gl_test_fixture.h"
#include "shader_parity_helpers.h"
#include "test_helpers.h"

#include <stb_image_write.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <numeric>
#include <string>
#include <vector>

using namespace Vestige;
namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Height-blend parity (pure, no GL) — design §7.
// ---------------------------------------------------------------------------

namespace
{
float sum4(const std::array<float, 4>& a)
{
    return std::accumulate(a.begin(), a.end(), 0.0f);
}
}  // namespace

TEST(TerrainHeightBlendTest, SingleDominantLayerWinsOutright)
{
    // Layer 0 has both the highest height and the only non-zero splat weight.
    std::array<float, 4> h{0.9f, 0.1f, 0.1f, 0.1f};
    std::array<float, 4> w{1.0f, 0.0f, 0.0f, 0.0f};
    auto res = heightBlendWeights(h, w, TERRAIN_HEIGHT_BLEND_DEPTH);
    EXPECT_NEAR(res[0], 1.0f, 1e-5f);
    EXPECT_NEAR(res[1], 0.0f, 1e-5f);
    EXPECT_NEAR(res[2], 0.0f, 1e-5f);
    EXPECT_NEAR(res[3], 0.0f, 1e-5f);
}

TEST(TerrainHeightBlendTest, EqualHeightsAndWeightsSplitEvenly)
{
    std::array<float, 4> h{0.5f, 0.5f, 0.5f, 0.5f};
    std::array<float, 4> w{0.5f, 0.5f, 0.5f, 0.5f};
    auto res = heightBlendWeights(h, w, TERRAIN_HEIGHT_BLEND_DEPTH);
    for (float v : res)
    {
        EXPECT_NEAR(v, 0.25f, 1e-5f);
    }
}

TEST(TerrainHeightBlendTest, HighHeightLowWeightStillPeeksThrough)
{
    // Layer 1 has a lower splat weight but a taller height — within the blend band it
    // must still contribute (the whole point of height-blend over linear alpha).
    std::array<float, 4> h{0.30f, 0.55f, 0.0f, 0.0f};
    std::array<float, 4> w{0.60f, 0.40f, 0.0f, 0.0f};
    auto res = heightBlendWeights(h, w, TERRAIN_HEIGHT_BLEND_DEPTH);
    // hw = {0.90, 0.95}; ma = 0.95 - 0.2 = 0.75; b = {0.15, 0.20}; sum 0.35.
    EXPECT_NEAR(res[0], 0.15f / 0.35f, 1e-5f);
    EXPECT_NEAR(res[1], 0.20f / 0.35f, 1e-5f);
    EXPECT_GT(res[1], res[0]);  // the taller layer dominates despite lower weight
    EXPECT_GT(res[0], 0.0f);    // ...but the lower layer still peeks through
}

TEST(TerrainHeightBlendTest, WeightsSumToOneAndAreNonNegative)
{
    // A spread of asymmetric inputs; the normalisation invariant must always hold.
    const std::array<std::array<float, 4>, 3> heights{{
        {0.1f, 0.2f, 0.3f, 0.4f},
        {0.9f, 0.05f, 0.5f, 0.5f},
        {0.0f, 1.0f, 0.25f, 0.75f},
    }};
    const std::array<std::array<float, 4>, 3> weights{{
        {0.25f, 0.25f, 0.25f, 0.25f},
        {0.7f, 0.1f, 0.1f, 0.1f},
        {0.4f, 0.3f, 0.2f, 0.1f},
    }};
    for (size_t c = 0; c < heights.size(); ++c)
    {
        auto res = heightBlendWeights(heights[c], weights[c], TERRAIN_HEIGHT_BLEND_DEPTH);
        EXPECT_NEAR(sum4(res), 1.0f, 1e-5f);
        for (float v : res)
        {
            EXPECT_GE(v, 0.0f);
        }
    }
}

TEST(TerrainHeightBlendTest, SmallestSupportedDepthHasSafeDivisor)
{
    // At the smallest supported depth the peak layer contributes b_peak = depth, so the
    // divisor Σb ≥ depth > 0 — no NaN/Inf, weights still valid.
    std::array<float, 4> h{0.6f, 0.4f, 0.2f, 0.1f};
    std::array<float, 4> w{0.5f, 0.3f, 0.15f, 0.05f};
    auto res = heightBlendWeights(h, w, TERRAIN_HEIGHT_BLEND_DEPTH_MIN);
    EXPECT_NEAR(sum4(res), 1.0f, 1e-5f);
    for (float v : res)
    {
        EXPECT_GE(v, 0.0f);
        EXPECT_LE(v, 1.0f);
    }
}

#ifndef NDEBUG
TEST(TerrainHeightBlendDeathTest, DepthZeroTripsTheDebugAssert)
{
    // depth = 0 is out of contract (0/0). The debug assert must fire rather than the
    // function returning a defined-but-meaningless blend.
    std::array<float, 4> h{0.5f, 0.5f, 0.5f, 0.5f};
    std::array<float, 4> w{0.5f, 0.5f, 0.5f, 0.5f};
    EXPECT_DEATH({ (void)heightBlendWeights(h, w, 0.0f); }, "depth must be > 0");
}
#endif

// ---------------------------------------------------------------------------
// Whiteout detail-normal blend parity (pure, no GL) — slice A3, design §7/§9.
// The CPU `whiteoutBlendNormal` mirrors the GLSL `whiteoutBlend`; the assertions
// are DIRECTIONAL (a +X detail tilt raises the world normal's X, a −X tilt lowers
// it) so a wrong-axis or flipped-sign blend fails — not merely "differs".
// ---------------------------------------------------------------------------

namespace
{
float vlen3(const std::array<float, 3>& v)
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

std::array<float, 3> normalize3(std::array<float, 3> v)
{
    const float l = vlen3(v);
    return {v[0] / l, v[1] / l, v[2] / l};
}
}  // namespace

TEST(TerrainNormalBlendTest, FlatDetailPreservesMacroNormal)
{
    // A flat tangent normal (0,0,1 — no tilt) must return the macro normal unchanged.
    const std::array<float, 3> macro{0.0f, 1.0f, 0.0f};
    const std::array<float, 3> flat{0.0f, 0.0f, 1.0f};
    auto res = whiteoutBlendNormal(macro, flat);
    EXPECT_NEAR(res[0], 0.0f, 1e-5f);
    EXPECT_NEAR(res[1], 1.0f, 1e-5f);
    EXPECT_NEAR(res[2], 0.0f, 1e-5f);
}

TEST(TerrainNormalBlendTest, DetailTiltDrivesWorldNormalAlongTheRightAxis)
{
    const std::array<float, 3> macro{0.0f, 1.0f, 0.0f};

    // +X tangent tilt → world normal leans +X; −X tilt → leans −X.
    auto plusX  = whiteoutBlendNormal(macro, normalize3({0.5f, 0.0f, 1.0f}));
    auto minusX = whiteoutBlendNormal(macro, normalize3({-0.5f, 0.0f, 1.0f}));
    EXPECT_GT(plusX[0], 0.0f);
    EXPECT_LT(minusX[0], 0.0f);

    // Tangent Y maps to world Z under the top-down (world-XZ) frame.
    auto plusY  = whiteoutBlendNormal(macro, normalize3({0.0f, 0.5f, 1.0f}));
    auto minusY = whiteoutBlendNormal(macro, normalize3({0.0f, -0.5f, 1.0f}));
    EXPECT_GT(plusY[2], 0.0f);
    EXPECT_LT(minusY[2], 0.0f);
}

TEST(TerrainNormalBlendTest, ResultIsAlwaysUnitLength)
{
    const std::array<std::array<float, 3>, 3> macros{{
        {0.0f, 1.0f, 0.0f},          // flat
        normalize3({0.2f, 0.97f, 0.0f}),  // gentle +X slope
        normalize3({-0.1f, 0.95f, 0.3f}), // gentle mixed slope
    }};
    const std::array<std::array<float, 3>, 3> details{{
        {0.0f, 0.0f, 1.0f},
        normalize3({0.4f, -0.2f, 1.0f}),
        normalize3({-0.3f, 0.5f, 1.0f}),
    }};
    for (const auto& m : macros)
    {
        for (const auto& d : details)
        {
            EXPECT_NEAR(vlen3(whiteoutBlendNormal(m, d)), 1.0f, 1e-5f);
        }
    }
}

TEST(TerrainNormalBlendTest, FlatDetailPreservesATiltedMacroNormal)
{
    // On a gentle slope (macro tilted) a flat detail must leave the macro normal
    // essentially unchanged — the robustness the whiteout form buys over a raw TBN.
    const auto macro = normalize3({0.25f, 0.95f, 0.0f});
    const std::array<float, 3> flat{0.0f, 0.0f, 1.0f};
    auto res = whiteoutBlendNormal(macro, flat);
    EXPECT_NEAR(res[0], macro[0], 1e-5f);
    EXPECT_NEAR(res[1], macro[1], 1e-5f);
    EXPECT_NEAR(res[2], macro[2], 1e-5f);
}

// ---------------------------------------------------------------------------
// Distance-tiling blend parity (pure, no GL) — slice A4, design §4.3/§7/§9.
// `distanceTilingBlend` mirrors the GLSL smoothstep over the u_distanceTiling
// range; the near/far endpoints + midpoint pin the curve the shader lerps by.
// ---------------------------------------------------------------------------
TEST(TerrainDistanceTilingTest, EndpointsAndMidpointFollowSmoothstep)
{
    const float nearD = 25.0f;
    const float farD = 120.0f;

    // At/below near → 0 (pure near tiling); at/above far → 1 (pure far tiling).
    EXPECT_NEAR(distanceTilingBlend(nearD, nearD, farD), 0.0f, 1e-6f);
    EXPECT_NEAR(distanceTilingBlend(0.0f, nearD, farD), 0.0f, 1e-6f);   // clamps below
    EXPECT_NEAR(distanceTilingBlend(farD, nearD, farD), 1.0f, 1e-6f);
    EXPECT_NEAR(distanceTilingBlend(500.0f, nearD, farD), 1.0f, 1e-6f); // clamps above

    // Midpoint of a smoothstep is exactly 0.5.
    EXPECT_NEAR(distanceTilingBlend(0.5f * (nearD + farD), nearD, farD), 0.5f, 1e-6f);
}

TEST(TerrainDistanceTilingTest, MonotonicNonDecreasingAcrossTheRange)
{
    const float nearD = 25.0f;
    const float farD = 120.0f;
    float prev = -1.0f;
    for (float d = 0.0f; d <= 160.0f; d += 10.0f)
    {
        const float v = distanceTilingBlend(d, nearD, farD);
        EXPECT_GE(v, prev);   // never decreases as distance grows
        EXPECT_GE(v, 0.0f);
        EXPECT_LE(v, 1.0f);
        prev = v;
    }
}

// ---------------------------------------------------------------------------
// The shader's own blend functions beside the CPU copies tested above.
// ---------------------------------------------------------------------------

class TerrainBlendShaderTest : public Vestige::Test::GLTestFixture {};

TEST_F(TerrainBlendShaderTest, HeightBlendMatchesTheCpuCopy)
{
    using namespace Vestige::Test;
    const std::string source = readShaderFile("terrain.frag.glsl");
    ShaderProgram shader(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform vec4 u_heights;\n"
        "uniform vec4 u_weights;\n"
        + extractGlslConstFloat(source, "TERRAIN_BLEND_DEPTH")
        + extractGlslFunction(source, "heightBlendWeights")
        + "void main() { outColor = heightBlendWeights(u_heights, u_weights); }\n");
    ASSERT_TRUE(shader.valid());

    struct Case
    {
        std::array<float, 4> heights;
        std::array<float, 4> weights;
    };
    const Case cases[] = {
        {{0.1f, 0.2f, 0.3f, 0.4f}, {0.25f, 0.25f, 0.25f, 0.25f}},
        {{0.9f, 0.05f, 0.5f, 0.5f}, {0.7f, 0.1f, 0.1f, 0.1f}},
        {{0.30f, 0.55f, 0.0f, 0.0f}, {0.60f, 0.40f, 0.0f, 0.0f}},
        {{0.0f, 1.0f, 0.25f, 0.75f}, {0.4f, 0.3f, 0.2f, 0.4f}},
    };
    for (const Case& c : cases)
    {
        SCOPED_TRACE(c.heights[1]);
        const glm::vec4 drawn = shader.run({
            {"u_heights", glm::vec4(c.heights[0], c.heights[1], c.heights[2], c.heights[3])},
            {"u_weights", glm::vec4(c.weights[0], c.weights[1], c.weights[2], c.weights[3])},
        });
        const auto expected = heightBlendWeights(c.heights, c.weights, TERRAIN_HEIGHT_BLEND_DEPTH);
        EXPECT_NEAR(drawn.x, expected[0], 1e-5f);
        EXPECT_NEAR(drawn.y, expected[1], 1e-5f);
        EXPECT_NEAR(drawn.z, expected[2], 1e-5f);
        EXPECT_NEAR(drawn.w, expected[3], 1e-5f);
    }
}

TEST_F(TerrainBlendShaderTest, DetailNormalBlendMatchesTheCpuCopy)
{
    using namespace Vestige::Test;
    ShaderProgram shader(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform vec3 u_macro;\n"
        "uniform vec3 u_detail;\n"
        + extractGlslFunction(readShaderFile("terrain.frag.glsl"), "whiteoutBlend")
        + "void main() { outColor = vec4(whiteoutBlend(u_macro, u_detail), 1.0); }\n");
    ASSERT_TRUE(shader.valid());

    for (const auto& macro : {normalize3({0.0f, 1.0f, 0.0f}), normalize3({-0.1f, 0.95f, 0.3f})})
    {
        for (const auto& detail : {normalize3({0.4f, -0.2f, 1.0f}), normalize3({-0.3f, 0.5f, 1.0f})})
        {
            SCOPED_TRACE(macro[2]);
            SCOPED_TRACE(detail[0]);
            const glm::vec4 drawn = shader.run({
                {"u_macro", glm::vec3(macro[0], macro[1], macro[2])},
                {"u_detail", glm::vec3(detail[0], detail[1], detail[2])},
            });
            const auto expected = whiteoutBlendNormal(macro, detail);
            EXPECT_NEAR(drawn.x, expected[0], 1e-5f);
            EXPECT_NEAR(drawn.y, expected[1], 1e-5f);
            EXPECT_NEAR(drawn.z, expected[2], 1e-5f);
        }
    }
}

TEST_F(TerrainBlendShaderTest, DistanceTilingMatchesTheCpuCopy)
{
    using namespace Vestige::Test;
    // The shader has it as one line of main(): that line, with its inputs as uniforms.
    const std::string source = readShaderFile("terrain.frag.glsl");
    const size_t start = source.find("float distBlend = ");
    ASSERT_NE(start, std::string::npos);
    const std::string line = source.substr(start, source.find(';', start) - start + 1);
    ShaderProgram shader(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform vec2 u_distanceTiling;\n"
        "uniform float v_viewDepth;\n"
        "void main() { " + line + " outColor = vec4(distBlend); }\n");
    ASSERT_TRUE(shader.valid());

    for (const float distance : {0.0f, 25.0f, 40.0f, 72.5f, 110.0f, 120.0f, 500.0f})
    {
        const glm::vec4 drawn = shader.run({
            {"u_distanceTiling", glm::vec2(25.0f, 120.0f)},
            {"v_viewDepth", distance},
        });
        EXPECT_NEAR(drawn.x, distanceTilingBlend(distance, 25.0f, 120.0f), 1e-5f) << distance;
    }
}

// ---------------------------------------------------------------------------
// `grassDirtPatchWeight` — meadow earthy-bare-ground term (3D_E-0038 C1).
// Design §7: below threshold → 0; at noise 1 → amount; monotonic; amount 0 →
// 0 (opt-out); and the caller's grass↔dirt move conserves mass pre-normalize.
// ---------------------------------------------------------------------------

TEST(GrassDirtPatchTest, OptOutWhenAmountZero)
{
    // The opt-out that keeps every existing scene byte-unchanged.
    EXPECT_FLOAT_EQ(grassDirtPatchWeight(1.0f, 0.5f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(grassDirtPatchWeight(0.9f, 0.2f, 0.0f), 0.0f);
}

TEST(GrassDirtPatchTest, ZeroBelowThreshold_AmountAtNoiseOne)
{
    const float thr = 0.6f;
    const float amt = 0.45f;
    EXPECT_FLOAT_EQ(grassDirtPatchWeight(0.0f, thr, amt), 0.0f);   // well below
    EXPECT_FLOAT_EQ(grassDirtPatchWeight(thr, thr, amt), 0.0f);    // exactly at threshold
    EXPECT_NEAR(grassDirtPatchWeight(1.0f, thr, amt), amt, 1e-6f); // noise 1 → full amount
}

TEST(GrassDirtPatchTest, MonotonicNonDecreasingInNoise)
{
    const float thr = 0.55f;
    const float amt = 0.5f;
    float prev = -1.0f;
    for (float n = 0.0f; n <= 1.0f; n += 0.05f)
    {
        const float w = grassDirtPatchWeight(n, thr, amt);
        EXPECT_GE(w, prev);       // never decreases as the patch noise grows
        EXPECT_GE(w, 0.0f);
        EXPECT_LE(w, amt);        // never exceeds the configured max
        prev = w;
    }
}

class GrassDirtPatchTerrainTest : public Vestige::Test::GLTestFixture {};

// A patch turns grass into dirt and touches nothing else. The weights always sum
// to 1, so what shows a patch that adds dirt without taking grass is the sand:
// it would lose its share.
TEST_F(GrassDirtPatchTerrainTest, APatchMovesGrassToDirtAndLeavesTheRest)
{
    TerrainConfig size;
    size.width = 33;
    size.depth = 33;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(size));
    for (int z = 0; z < size.depth; ++z)
    {
        for (int x = 0; x < size.width; ++x)
        {
            terrain.setRawHeight(x, z, 0.05f);  // between the sand and the grass
        }
    }
    Terrain::AutoTextureConfig config;
    terrain.generateAutoTexture(config);
    const std::vector<glm::vec4> without = terrain.getSplats();
    config.dirtPatchAmount = 0.6f;
    config.dirtPatchThreshold = 0.3f;
    terrain.generateAutoTexture(config);
    const std::vector<glm::vec4>& with = terrain.getSplats();

    ASSERT_EQ(with.size(), without.size());
    int patched = 0;
    for (size_t i = 0; i < with.size(); ++i)
    {
        const glm::vec4& a = without[i];  // grass, rock, dirt, sand
        const glm::vec4& b = with[i];
        ASSERT_NEAR(b.r + b.b, a.r + a.b, 1e-5f) << "texel " << i;
        ASSERT_NEAR(b.g, a.g, 1e-5f) << "texel " << i;
        ASSERT_NEAR(b.a, a.a, 1e-5f) << "texel " << i;
        if (a.a > 0.1f && b.b > a.b + 0.05f)
        {
            ++patched;  // a real patch, where sand could show the fault
        }
    }
    EXPECT_GT(patched, 20);
}

TEST(GrassDirtPatchTest, ThresholdNearOneDoesNotDivideByZero)
{
    // denom guard: threshold == 1 must not produce NaN/Inf.
    const float w = grassDirtPatchWeight(1.0f, 1.0f, 0.5f);
    EXPECT_TRUE(std::isfinite(w));
    EXPECT_GE(w, 0.0f);
    EXPECT_LE(w, 0.5f);
}

// ---------------------------------------------------------------------------
// TerrainMaterialSet load (needs a GL context) — design §7.
// ---------------------------------------------------------------------------

namespace
{
/// @brief Writes a solid W×H×channels PNG to `path`; returns false on write failure.
bool writeTestPng(const fs::path& path, int w, int h, int channels, unsigned char fill)
{
    std::vector<unsigned char> pixels(static_cast<size_t>(w) * static_cast<size_t>(h)
                                          * static_cast<size_t>(channels),
                                      fill);
    return stbi_write_png(path.string().c_str(), w, h, channels, pixels.data(),
                          w * channels) != 0;
}
}  // namespace

class TerrainMaterialSetTest : public Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        Vestige::Test::GLTestFixture::SetUp();  // GTEST_SKIP() if no GL context
        // Per process and per test: the four tests here share this fixture, and
        // with the suite sharded (3D_E-0707) two of them can run at once in
        // different processes, where one TearDown would delete the other's maps.
        m_dir = fs::temp_directory_path()
              / ("vestige_terrain_matset_" + Vestige::Testing::vestigeTestStamp());
        std::error_code ec;
        fs::create_directories(m_dir, ec);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }

    /// @brief Builds a layer whose three maps are `size`×`size` PNGs.
    TerrainLayerDesc makeLayer(const std::string& tag, int size)
    {
        TerrainLayerDesc d;
        d.albedoPath = (m_dir / (tag + "_albedo.png")).string();
        d.normalPath = (m_dir / (tag + "_normal.png")).string();
        d.materialPath = (m_dir / (tag + "_material.png")).string();
        d.tiling = 0.2f;
        writeTestPng(d.albedoPath, size, size, 3, 120);
        writeTestPng(d.normalPath, size, size, 3, 128);   // flat +Z normal-ish
        writeTestPng(d.materialPath, size, size, 3, 200);
        return d;
    }

    fs::path m_dir;
};

TEST_F(TerrainMaterialSetTest, ValidFourLayerSetBuildsThreeArrays)
{
    std::array<TerrainLayerDesc, 4> layers{
        makeLayer("grass", 8), makeLayer("rock", 8),
        makeLayer("dirt", 8), makeLayer("sand", 8)};

    TerrainMaterialSet set;
    ASSERT_TRUE(set.load(layers));
    EXPECT_TRUE(set.isValid());
    EXPECT_NE(set.albedoArray(), 0u);
    EXPECT_NE(set.normalArray(), 0u);
    EXPECT_NE(set.materialArray(), 0u);
    EXPECT_FLOAT_EQ(set.tilings()[0], 0.2f);
}

TEST_F(TerrainMaterialSetTest, DimensionMismatchFailsSoftToFallback)
{
    // Layer 2 ("dirt") is 4×4 while the rest are 8×8 → the array requirement is violated.
    std::array<TerrainLayerDesc, 4> layers{
        makeLayer("grass", 8), makeLayer("rock", 8),
        makeLayer("dirt", 4), makeLayer("sand", 8)};

    TerrainMaterialSet set;
    EXPECT_FALSE(set.load(layers));
    EXPECT_FALSE(set.isValid());
    EXPECT_EQ(set.albedoArray(), 0u);
    EXPECT_EQ(set.normalArray(), 0u);
    EXPECT_EQ(set.materialArray(), 0u);
}

TEST_F(TerrainMaterialSetTest, MissingFileFailsSoftToFallback)
{
    // A distinct code path from the dimension check: stb_image decode returns null.
    std::array<TerrainLayerDesc, 4> layers{
        makeLayer("grass", 8), makeLayer("rock", 8),
        makeLayer("dirt", 8), makeLayer("sand", 8)};
    layers[1].normalPath = (m_dir / "does_not_exist.png").string();

    TerrainMaterialSet set;
    EXPECT_FALSE(set.load(layers));
    EXPECT_FALSE(set.isValid());
    EXPECT_EQ(set.albedoArray(), 0u);
}

TEST_F(TerrainMaterialSetTest, DefaultConstructedSetIsInvalid)
{
    TerrainMaterialSet set;
    EXPECT_FALSE(set.isValid());
    EXPECT_EQ(set.albedoArray(), 0u);
}
