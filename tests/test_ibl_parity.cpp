// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ibl_parity.cpp
/// @brief CPU↔GPU numerical parity for IBL helpers.
///
/// Each helper's GLSL source is extracted verbatim from
/// `assets/shaders/brdf_lut.frag.glsl`, run via a single-pixel
/// fragment-shader pass, and compared to a CPU implementation of the same
/// formula. If the production GLSL is rewritten with a typo, these tests
/// fail because the CPU reference does not change. The `*Properties` and
/// `BrdfLut*` tests instead assert physical properties of the shader's own
/// output, with no CPU copy.
///
/// **Tolerances**: chosen empirically per helper. `radicalInverse_VdC` /
/// `hammersley` are bit-exact integer math + one float multiply; tested
/// at 1e-7. `importanceSampleGGX` chains sqrt + sin + cos + cross +
/// normalize; Mesa is typically within 1 ULP per op so 1e-5 covers
/// chain accumulation. `fresnelSchlickRoughness` uses pow(x, 5.0) which
/// is implemented as exp/log on most drivers; 1e-5 covers it.

#include "gl_test_fixture.h"
#include "shader_parity_helpers.h"

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>

namespace Vestige::Test
{

namespace
{

constexpr float PI = 3.14159265359f;

// -----------------------------------------------------------------------
// CPU oracles — formula-identical to assets/shaders/brdf_lut.frag.glsl.
// -----------------------------------------------------------------------

float radicalInverse_VdC_cpu(uint32_t bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return static_cast<float>(bits) * 2.3283064365386963e-10f;
}

glm::vec2 hammersley_cpu(uint32_t i, uint32_t N)
{
    return { static_cast<float>(i) / static_cast<float>(N),
             radicalInverse_VdC_cpu(i) };
}

glm::vec3 importanceSampleGGX_cpu(glm::vec2 Xi, glm::vec3 N, float roughness)
{
    float a = roughness * roughness;
    float phi = 2.0f * PI * Xi.x;
    float cosTheta = std::sqrt((1.0f - Xi.y) / (1.0f + (a * a - 1.0f) * Xi.y));
    float sinTheta = std::sqrt(1.0f - cosTheta * cosTheta);

    glm::vec3 H{ std::cos(phi) * sinTheta,
                 std::sin(phi) * sinTheta,
                 cosTheta };

    glm::vec3 up = std::abs(N.z) < 0.999f ? glm::vec3(0,0,1) : glm::vec3(1,0,0);
    glm::vec3 tangent   = glm::normalize(glm::cross(up, N));
    glm::vec3 bitangent = glm::cross(N, tangent);

    return tangent * H.x + bitangent * H.y + N * H.z;
}

float geometrySchlickGGX_cpu(float NdotV, float roughness)
{
    float a = roughness;
    float k = (a * a) / 2.0f;
    return NdotV / (NdotV * (1.0f - k) + k);
}

float geometrySmith_cpu(float NdotV, float NdotL, float roughness)
{
    return geometrySchlickGGX_cpu(NdotV, roughness)
         * geometrySchlickGGX_cpu(NdotL, roughness);
}

glm::vec3 fresnelSchlickRoughness_cpu(float cosTheta, glm::vec3 F0, float roughness)
{
    float x = glm::clamp(1.0f - cosTheta, 0.0f, 1.0f);
    float x2 = x * x;
    return F0 + (glm::max(glm::vec3(1.0f - roughness), F0) - F0) * (x2 * x2 * x);
}

// Source of the named top-level functions of `file`, in the order given.
std::string extractFunctions(const std::string& file,
                             std::initializer_list<const char*> names)
{
    const std::string& src = readShaderFile(file);
    std::string out;
    for (const char* name : names)
    {
        out += extractGlslFunction(src, name);
    }
    return out;
}

// The file-scope line of `brdf_lut.frag.glsl` starting with `prefix`, so
// a test shader shares the production constants instead of restating them.
std::string brdfLutConstLine(const std::string& prefix)
{
    const std::string& src = readShaderFile("brdf_lut.frag.glsl");
    const size_t pos = src.find(prefix);
    if (pos == std::string::npos)
    {
        ADD_FAILURE() << "constant not found in brdf_lut.frag.glsl: " << prefix;
        return {};
    }
    return src.substr(pos, src.find('\n', pos) - pos + 1);
}

}  // namespace

class IBLParityTest : public GLTestFixture {};

// =============================================================================
// radicalInverse_VdC
// =============================================================================

TEST_F(IBLParityTest, RadicalInverseVdCMatchesCpuAcrossSampleIndices)
{
    const std::string fnSrc = extractGlslFunction(
        readShaderFile("brdf_lut.frag.glsl"), "radicalInverse_VdC");
    ASSERT_FALSE(fnSrc.empty());

    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform uint u_i;\n"
        + fnSrc +
        "void main() { outColor = vec4(radicalInverse_VdC(u_i), 0.0, 0.0, 1.0); }\n");
    ASSERT_TRUE(prog.valid());

    for (uint32_t i : {0u, 1u, 2u, 7u, 64u, 511u, 1023u})
    {
        glm::vec4 gpu = prog.run({{ "u_i", i }});
        float cpu = radicalInverse_VdC_cpu(i);
        EXPECT_NEAR(gpu.r, cpu, 1e-7f) << "radicalInverse_VdC(" << i << ")";
    }
}

// =============================================================================
// hammersley
// =============================================================================

TEST_F(IBLParityTest, HammersleyMatchesCpuAcrossSamplePoints)
{
    const std::string& src = readShaderFile("brdf_lut.frag.glsl");
    const std::string vdc  = extractGlslFunction(src, "radicalInverse_VdC");
    const std::string hamm = extractGlslFunction(src, "hammersley");
    ASSERT_FALSE(vdc.empty());
    ASSERT_FALSE(hamm.empty());

    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform uint u_i;\n"
        "uniform uint u_N;\n"
        + vdc + hamm +
        "void main() {\n"
        "    vec2 r = hammersley(u_i, u_N);\n"
        "    outColor = vec4(r.x, r.y, 0.0, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    const uint32_t N = 1024u;
    for (uint32_t i : {0u, 1u, 100u, 511u, 1023u})
    {
        glm::vec4 gpu = prog.run({{ "u_i", i }, { "u_N", N }});
        glm::vec2 cpu = hammersley_cpu(i, N);
        EXPECT_NEAR(gpu.r, cpu.x, 1e-7f) << "hammersley(" << i << ").x";
        EXPECT_NEAR(gpu.g, cpu.y, 1e-7f) << "hammersley(" << i << ").y";
    }
}

// =============================================================================
// importanceSampleGGX
// =============================================================================

TEST_F(IBLParityTest, ImportanceSampleGGXMatchesCpuAtRepresentativeInputs)
{
    const std::string fnSrc = extractGlslFunction(
        readShaderFile("brdf_lut.frag.glsl"), "importanceSampleGGX");
    ASSERT_FALSE(fnSrc.empty());

    // brdf_lut.frag.glsl declares `const float PI = ...` at file scope;
    // the function body references it. Re-declare here so the extracted
    // body has the same lookup environment when isolated.
    ShaderProgram prog(
        "#version 450 core\n"
        "const float PI = 3.14159265359;\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform vec2  u_Xi;\n"
        "uniform vec3  u_N;\n"
        "uniform float u_roughness;\n"
        + fnSrc +
        "void main() {\n"
        "    vec3 H = importanceSampleGGX(u_Xi, u_N, u_roughness);\n"
        "    outColor = vec4(H, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    struct Case { glm::vec2 Xi; glm::vec3 N; float roughness; const char* name; };
    const Case cases[] = {
        {{0.10f, 0.20f}, {0.0f, 0.0f, 1.0f}, 0.5f, "smooth-up-Z"},
        {{0.50f, 0.50f}, {0.0f, 0.0f, 1.0f}, 0.1f, "midpoint-very-smooth"},
        {{0.75f, 0.25f}, {0.0f, 0.0f, 1.0f}, 0.9f, "rough"},
        {{0.20f, 0.80f}, {1.0f, 0.0f, 0.0f}, 0.3f, "tilted-N"},  // up-fallback branch
    };

    for (const auto& c : cases)
    {
        glm::vec4 gpu = prog.run({
            {"u_Xi",        c.Xi},
            {"u_N",         c.N},
            {"u_roughness", c.roughness},
        });
        glm::vec3 cpu = importanceSampleGGX_cpu(c.Xi, c.N, c.roughness);

        EXPECT_NEAR(gpu.r, cpu.x, 1e-5f) << c.name << ".x";
        EXPECT_NEAR(gpu.g, cpu.y, 1e-5f) << c.name << ".y";
        EXPECT_NEAR(gpu.b, cpu.z, 1e-5f) << c.name << ".z";
    }
}

// =============================================================================
// geometrySchlickGGX + geometrySmith
// =============================================================================

TEST_F(IBLParityTest, GeometrySchlickGGXMatchesCpu)
{
    const std::string fnSrc = extractGlslFunction(
        readShaderFile("brdf_lut.frag.glsl"), "geometrySchlickGGX");
    ASSERT_FALSE(fnSrc.empty());

    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_NdotV;\n"
        "uniform float u_roughness;\n"
        + fnSrc +
        "void main() {\n"
        "    outColor = vec4(geometrySchlickGGX(u_NdotV, u_roughness), 0.0, 0.0, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    struct Case { float NdotV; float roughness; const char* name; };
    const Case cases[] = {
        {1.00f, 0.50f, "head-on"},
        {0.50f, 0.50f, "45deg-medium"},
        {0.05f, 0.30f, "near-grazing-smooth"},
        {0.80f, 0.90f, "rough"},
    };

    for (const auto& c : cases)
    {
        glm::vec4 gpu = prog.run({{"u_NdotV", c.NdotV}, {"u_roughness", c.roughness}});
        float cpu = geometrySchlickGGX_cpu(c.NdotV, c.roughness);
        EXPECT_NEAR(gpu.r, cpu, 1e-6f) << c.name;
    }
}

TEST_F(IBLParityTest, GeometrySmithMatchesCpu)
{
    const std::string& src = readShaderFile("brdf_lut.frag.glsl");
    const std::string sub  = extractGlslFunction(src, "geometrySchlickGGX");
    const std::string fnSrc = extractGlslFunction(src, "geometrySmith");
    ASSERT_FALSE(sub.empty());
    ASSERT_FALSE(fnSrc.empty());

    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_NdotV;\n"
        "uniform float u_NdotL;\n"
        "uniform float u_roughness;\n"
        + sub + fnSrc +
        "void main() {\n"
        "    outColor = vec4(geometrySmith(u_NdotV, u_NdotL, u_roughness), 0.0, 0.0, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    struct Case { float NdotV; float NdotL; float roughness; const char* name; };
    const Case cases[] = {
        {1.00f, 1.00f, 0.50f, "both-head-on"},
        {0.50f, 0.80f, 0.30f, "asymmetric-mid"},
        {0.10f, 0.10f, 0.20f, "both-grazing-smooth"},
        {0.70f, 0.60f, 0.95f, "very-rough"},
    };

    for (const auto& c : cases)
    {
        glm::vec4 gpu = prog.run({{"u_NdotV", c.NdotV},
                                  {"u_NdotL", c.NdotL},
                                  {"u_roughness", c.roughness}});
        float cpu = geometrySmith_cpu(c.NdotV, c.NdotL, c.roughness);
        EXPECT_NEAR(gpu.r, cpu, 1e-6f) << c.name;
    }
}

// =============================================================================
// fresnelSchlickRoughness (lives in scene.frag.glsl, not brdf_lut.frag.glsl)
// =============================================================================

TEST_F(IBLParityTest, FresnelSchlickRoughnessMatchesCpu)
{
    const std::string fnSrc = extractGlslFunction(
        readShaderFile("scene.frag.glsl"), "fresnelSchlickRoughness");
    ASSERT_FALSE(fnSrc.empty());

    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_cosTheta;\n"
        "uniform vec3  u_F0;\n"
        "uniform float u_roughness;\n"
        + fnSrc +
        "void main() {\n"
        "    vec3 F = fresnelSchlickRoughness(u_cosTheta, u_F0, u_roughness);\n"
        "    outColor = vec4(F, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    struct Case { float cosTheta; glm::vec3 F0; float roughness; const char* name; };
    const Case cases[] = {
        {1.00f, {0.04f, 0.04f, 0.04f}, 0.50f, "head-on-dielectric"},
        {0.00f, {0.04f, 0.04f, 0.04f}, 0.00f, "grazing-smooth-dielectric"},
        {0.50f, {0.95f, 0.64f, 0.54f}, 0.30f, "midangle-copper-metal"},
        {0.10f, {0.91f, 0.92f, 0.92f}, 0.80f, "rough-aluminium"},
    };

    for (const auto& c : cases)
    {
        glm::vec4 gpu = prog.run({{"u_cosTheta",  c.cosTheta},
                                  {"u_F0",        c.F0},
                                  {"u_roughness", c.roughness}});
        glm::vec3 cpu = fresnelSchlickRoughness_cpu(c.cosTheta, c.F0, c.roughness);

        EXPECT_NEAR(gpu.r, cpu.x, 1e-6f) << c.name << ".r";
        EXPECT_NEAR(gpu.g, cpu.y, 1e-6f) << c.name << ".g";
        EXPECT_NEAR(gpu.b, cpu.z, 1e-6f) << c.name << ".b";
    }
}

// =============================================================================
// integrateBRDF — the split-sum LUT, asserted by property
// =============================================================================

namespace
{

ShaderProgram makeBrdfLutProgram()
{
    return ShaderProgram(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_NdotV;\n"
        "uniform float u_roughness;\n"
        + brdfLutConstLine("const float PI")
        + brdfLutConstLine("const uint SAMPLE_COUNT")
        + extractFunctions("brdf_lut.frag.glsl",
            {"radicalInverse_VdC", "hammersley", "importanceSampleGGX",
             "geometrySchlickGGX", "geometrySmith", "integrateBRDF"}) +
        "void main() {\n"
        "    outColor = vec4(integrateBRDF(u_NdotV, u_roughness), 0.0, 1.0);\n"
        "}\n");
}

glm::vec2 brdfLut(ShaderProgram& prog, float NdotV, float roughness)
{
    const glm::vec4 out = prog.run({{"u_NdotV", NdotV}, {"u_roughness", roughness}});
    return glm::vec2(out.r, out.g);
}

}  // namespace

TEST_F(IBLParityTest, BrdfLutHeadOnSmoothSurfaceIsAllScaleNoBias)
{
    ShaderProgram prog = makeBrdfLutProgram();
    ASSERT_TRUE(prog.valid());

    const glm::vec2 result = brdfLut(prog, 1.0f, 0.01f);
    EXPECT_GT(result.x, 0.8f);   // scale is high head-on
    EXPECT_LT(result.y, 0.15f);  // bias is low head-on
}

TEST_F(IBLParityTest, BrdfLutGrazingViewIsNeverBlack)
{
    ShaderProgram prog = makeBrdfLutProgram();
    ASSERT_TRUE(prog.valid());

    // The left LUT column (NdotV = 0) must carry Fresnel weight, not zero.
    for (float NdotV : {0.0f, 0.05f})
    {
        const glm::vec2 result = brdfLut(prog, NdotV, 0.5f);
        EXPECT_GT(result.x + result.y, 0.0f) << "NdotV=" << NdotV;
    }
    const glm::vec2 smooth = brdfLut(prog, 0.05f, 0.01f);
    EXPECT_GT(smooth.x + smooth.y, 0.0f);
}

TEST_F(IBLParityTest, BrdfLutValuesStayInRange)
{
    ShaderProgram prog = makeBrdfLutProgram();
    ASSERT_TRUE(prog.valid());

    for (float NdotV : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f})
    {
        for (float roughness : {0.05f, 0.25f, 0.45f, 0.65f, 0.85f})
        {
            // scale + bias is the directional albedo for F0 = 1, which a
            // microfacet BRDF without multiple scattering keeps at or below 1.
            const glm::vec2 result = brdfLut(prog, NdotV, roughness);
            EXPECT_GE(result.x, 0.0f) << "scale at NdotV=" << NdotV << " roughness=" << roughness;
            EXPECT_GE(result.y, 0.0f) << "bias at NdotV=" << NdotV << " roughness=" << roughness;
            EXPECT_LE(result.x + result.y, 1.0f + 1e-3f)
                << "scale + bias at NdotV=" << NdotV << " roughness=" << roughness;
        }
    }
}

TEST_F(IBLParityTest, BrdfLutRoughnessLowersHeadOnScale)
{
    ShaderProgram prog = makeBrdfLutProgram();
    ASSERT_TRUE(prog.valid());

    EXPECT_GT(brdfLut(prog, 1.0f, 0.1f).x, brdfLut(prog, 1.0f, 0.9f).x);
}

// =============================================================================
// Sampling and shading helpers — properties of the shader's own output
// =============================================================================

TEST_F(IBLParityTest, HammersleyPointsLieInTheUnitSquareStartingAtTheOrigin)
{
    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform uint u_count;\n"
        + extractFunctions("brdf_lut.frag.glsl", {"radicalInverse_VdC", "hammersley"}) +
        "void main() {\n"
        "    vec2 lo = vec2(2.0);\n"
        "    vec2 hi = vec2(-1.0);\n"
        "    for (uint i = 0u; i < u_count; i++)\n"
        "    {\n"
        "        vec2 p = hammersley(i, u_count);\n"
        "        lo = min(lo, p);\n"
        "        hi = max(hi, p);\n"
        "    }\n"
        "    outColor = vec4(lo, hi);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    const glm::vec4 box = prog.run({{"u_count", 256u}});
    EXPECT_FLOAT_EQ(box.x, 0.0f);  // point 0 is the origin
    EXPECT_FLOAT_EQ(box.y, 0.0f);
    EXPECT_LE(box.z, 1.0f);
    EXPECT_LE(box.w, 1.0f);
}

TEST_F(IBLParityTest, RadicalInverseCoversTheUnitIntervalWithoutLargeGaps)
{
    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform uint u_i;\n"
        + extractFunctions("brdf_lut.frag.glsl", {"radicalInverse_VdC"}) +
        "void main() { outColor = vec4(radicalInverse_VdC(u_i), 0.0, 0.0, 1.0); }\n");
    ASSERT_TRUE(prog.valid());

    const uint32_t N = 64;
    std::vector<float> values;
    for (uint32_t i = 0; i < N; i++)
    {
        values.push_back(prog.run({{"u_i", i}}).r);
    }
    std::sort(values.begin(), values.end());

    float maxGap = 0.0f;
    for (size_t i = 1; i < values.size(); i++)
    {
        maxGap = std::max(maxGap, values[i] - values[i - 1]);
    }
    EXPECT_LT(maxGap, 3.0f / static_cast<float>(N));
}

TEST_F(IBLParityTest, ImportanceSampleGGXProperties)
{
    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform uint  u_count;\n"
        "uniform float u_roughness;\n"
        + brdfLutConstLine("const float PI")
        + extractFunctions("brdf_lut.frag.glsl",
            {"radicalInverse_VdC", "hammersley", "importanceSampleGGX"}) +
        "void main() {\n"
        "    vec3 N = vec3(0.0, 0.0, 1.0);\n"
        "    float minDot = 2.0;\n"
        "    float maxLenError = 0.0;\n"
        "    float sumDot = 0.0;\n"
        "    for (uint i = 0u; i < u_count; i++)\n"
        "    {\n"
        "        vec3 H = importanceSampleGGX(hammersley(i, u_count), N, u_roughness);\n"
        "        minDot = min(minDot, dot(H, N));\n"
        "        maxLenError = max(maxLenError, abs(length(H) - 1.0));\n"
        "        sumDot += dot(H, N);\n"
        "    }\n"
        "    outColor = vec4(minDot, maxLenError, sumDot / float(u_count), 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    // Half vectors are unit length and stay in the upper hemisphere.
    const glm::vec4 medium = prog.run({{"u_count", 100u}, {"u_roughness", 0.5f}});
    EXPECT_GE(medium.x, -0.01f);
    EXPECT_NEAR(medium.y, 0.0f, 0.001f);

    // A smooth surface clusters samples near the normal; a rough one spreads them.
    const float verySmooth = prog.run({{"u_count", 512u}, {"u_roughness", 0.01f}}).z;
    const float smooth     = prog.run({{"u_count", 512u}, {"u_roughness", 0.1f}}).z;
    const float rough      = prog.run({{"u_count", 512u}, {"u_roughness", 0.9f}}).z;
    EXPECT_GT(verySmooth, 0.95f);
    EXPECT_GT(smooth, rough);
}

TEST_F(IBLParityTest, GeometrySmithProperties)
{
    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_NdotV;\n"
        "uniform float u_NdotL;\n"
        "uniform float u_roughness;\n"
        + extractFunctions("brdf_lut.frag.glsl", {"geometrySchlickGGX", "geometrySmith"}) +
        "void main() {\n"
        "    outColor = vec4(geometrySchlickGGX(u_NdotV, u_roughness),\n"
        "                    geometrySmith(u_NdotV, u_NdotL, u_roughness), 0.0, 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    // Head on there is almost no self-shadowing; at grazing there is a lot.
    const float headOn = prog.run({{"u_NdotV", 1.0f}, {"u_NdotL", 1.0f}, {"u_roughness", 0.5f}}).r;
    EXPECT_GT(headOn, 0.8f);
    EXPECT_LE(headOn, 1.0f);
    const float grazing = prog.run({{"u_NdotV", 0.01f}, {"u_NdotL", 1.0f}, {"u_roughness", 0.5f}}).r;
    EXPECT_LT(grazing, 0.1f);
    EXPECT_GE(grazing, 0.0f);

    // Smith's term is symmetric in view and light.
    const float vl = prog.run({{"u_NdotV", 0.5f}, {"u_NdotL", 0.8f}, {"u_roughness", 0.3f}}).g;
    const float lv = prog.run({{"u_NdotV", 0.8f}, {"u_NdotL", 0.5f}, {"u_roughness", 0.3f}}).g;
    EXPECT_FLOAT_EQ(vl, lv);
}

TEST_F(IBLParityTest, FresnelSchlickRoughnessProperties)
{
    ShaderProgram prog(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "uniform float u_cosTheta;\n"
        "uniform vec3  u_F0;\n"
        "uniform float u_roughness;\n"
        + extractFunctions("scene.frag.glsl", {"fresnelSchlickRoughness"}) +
        "void main() {\n"
        "    outColor = vec4(fresnelSchlickRoughness(u_cosTheta, u_F0, u_roughness), 1.0);\n"
        "}\n");
    ASSERT_TRUE(prog.valid());

    const glm::vec3 F0(0.04f);
    // Head on, Fresnel is F0 whatever the roughness.
    const glm::vec4 headOn = prog.run({{"u_cosTheta", 1.0f}, {"u_F0", F0}, {"u_roughness", 0.5f}});
    EXPECT_NEAR(headOn.r, 0.04f, 0.001f);
    EXPECT_NEAR(headOn.g, 0.04f, 0.001f);
    EXPECT_NEAR(headOn.b, 0.04f, 0.001f);

    // At grazing, a smooth surface reflects fully ...
    const glm::vec4 smooth = prog.run({{"u_cosTheta", 0.0f}, {"u_F0", F0}, {"u_roughness", 0.0f}});
    EXPECT_NEAR(smooth.r, 1.0f, 0.01f);
    EXPECT_NEAR(smooth.g, 1.0f, 0.01f);
    EXPECT_NEAR(smooth.b, 1.0f, 0.01f);

    // ... and a rough one is capped at 1 - roughness.
    const glm::vec4 rough = prog.run({{"u_cosTheta", 0.0f}, {"u_F0", F0}, {"u_roughness", 0.9f}});
    EXPECT_NEAR(rough.r, 0.1f, 0.01f);
}

}  // namespace Vestige::Test
