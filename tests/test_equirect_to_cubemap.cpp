// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_equirect_to_cubemap.cpp
/// @brief 3D_E-1190 — the GPU sky conversion (equirect_to_cubemap.comp.glsl)
///        gives the cubemap the CPU reference loop gives.
///
/// Rule 7's parity test for the dual implementation: Skybox converts on the
/// CPU when given no converter, and on the GPU when given one.

#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "test_helpers.h"

#include "core/logger.h"
#include "renderer/equirect_to_cubemap.h"
#include "renderer/skybox.h"

#include <gtest/gtest.h>

#include <glad/gl.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Vestige::Test
{

namespace
{

std::string tempPath(const std::string& name, const char* extension)
{
    return (std::filesystem::temp_directory_path()
        / ("vestige_equirect_gpu_" + name + "_" + Testing::vestigeTestStamp() + extension)).string();
}

/// A sky with smooth gradients, a hard edge and a seam at the left and
/// right edges that only a wrapping sampler joins. With @p sun, a 3x3 block
/// past the largest half float, to exercise the clamp.
std::string writeHdrSky(int w, int h, bool sun)
{
    std::vector<float> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            float* p = &pixels[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3];
            p[0] = static_cast<float>(x) / static_cast<float>(w) * 4.0f;
            p[1] = static_cast<float>(y) / static_cast<float>(h);
            p[2] = (x / 4 + y / 4) % 2 == 0 ? 0.25f : 2.0f;
        }
    }
    if (sun)
    {
        for (int y = h / 4 - 1; y <= h / 4 + 1; ++y)
        {
            for (int x = w / 3 - 1; x <= w / 3 + 1; ++x)
            {
                float* p = &pixels[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3];
                p[0] = p[1] = p[2] = 100000.0f;
            }
        }
    }
    const std::string path = tempPath(sun ? "hdr_sun" : "hdr", ".hdr");
    EXPECT_NE(stbi_write_hdr(path.c_str(), w, h, 3, pixels.data()), 0);
    return path;
}

/// An LDR sky of an odd width, so an RGB8 row is not a multiple of 4 bytes,
/// and a height giving a face size (21) that is not a multiple of the
/// shader's 8x8 groups.
std::string writeLdrSky(int w, int h)
{
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
    for (size_t i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<uint8_t>((i * 37) % 256);
    }
    const std::string path = tempPath("ldr", ".png");
    EXPECT_NE(stbi_write_png(path.c_str(), w, h, 3, pixels.data(), w * 3), 0);
    return path;
}

std::vector<float> readCubemap(GLuint cubemap, int& faceSize)
{
    glGetTextureLevelParameteriv(cubemap, 0, GL_TEXTURE_WIDTH, &faceSize);
    std::vector<float> texels(static_cast<size_t>(faceSize) * static_cast<size_t>(faceSize) * 6 * 4);
    glGetTextureImage(cubemap, 0, GL_RGBA, GL_FLOAT,
                      static_cast<GLsizei>(texels.size() * sizeof(float)), texels.data());
    return texels;
}

/// While alive, remembers the cubemap the last compute shader run wrote.
class ScopedConversionWatch
{
public:
    ScopedConversionWatch()
    {
        s_real = glad_glDispatchCompute;
        s_cubemap = 0;
        glad_glDispatchCompute = dispatch;
        Logger::clearEntries();
    }
    ~ScopedConversionWatch() { glad_glDispatchCompute = s_real; }
    ScopedConversionWatch(const ScopedConversionWatch&) = delete;
    ScopedConversionWatch& operator=(const ScopedConversionWatch&) = delete;

    /// Checks that @p sky shows what the compute shader wrote. Without this the
    /// tests below pass on the CPU's picture: the sky falls back to it.
    static void expectShownBy(const Skybox& sky)
    {
        EXPECT_NE(s_cubemap, 0) << "no compute shader ran";
        EXPECT_EQ(static_cast<GLuint>(s_cubemap), sky.getTextureId())
            << "the sky shows another cubemap than the one the graphics card made";
        // A cubemap that was given up may leave its name to the CPU's.
        EXPECT_EQ(Testing::countWarningsContaining("GPU sky conversion failed"), 0u);
    }

private:
    static void GLAD_API_PTR dispatch(GLuint x, GLuint y, GLuint z)
    {
        glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 0, &s_cubemap);
        s_real(x, y, z);
    }

    static inline PFNGLDISPATCHCOMPUTEPROC s_real = nullptr;
    static inline GLint s_cubemap = 0;
};

/// Largest difference between the CPU and GPU cubemaps of one image,
/// relative to the larger of 1 and the CPU value.
float worstRelativeDifference(const std::string& path, const EquirectToCubemap& converter)
{
    Skybox cpu;
    Skybox gpu;
    EXPECT_TRUE(cpu.loadEquirectangular(path));
    {
        const ScopedConversionWatch watch;
        EXPECT_TRUE(gpu.loadEquirectangular(path, &converter));
        watch.expectShownBy(gpu);
    }

    int cpuSize = 0;
    int gpuSize = 0;
    const std::vector<float> a = readCubemap(cpu.getTextureId(), cpuSize);
    const std::vector<float> b = readCubemap(gpu.getTextureId(), gpuSize);
    EXPECT_EQ(cpuSize, gpuSize);
    if (a.size() != b.size())
    {
        return INFINITY;
    }

    float worst = 0.0f;
    size_t worstIndex = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        const float difference = std::fabs(a[i] - b[i]) / std::max(1.0f, std::fabs(a[i]));
        if (difference > worst)
        {
            worst = difference;
            worstIndex = i;
        }
    }
    // Where the worst texel is, so a failure on another driver can be read.
    const size_t faceTexels = static_cast<size_t>(cpuSize) * static_cast<size_t>(cpuSize);
    const size_t texel = worstIndex / 4;
    std::printf("worst at face %zu x %zu y %zu channel %zu: cpu %g gpu %g\n",
                texel / faceTexels, texel % faceTexels % static_cast<size_t>(cpuSize),
                texel % faceTexels / static_cast<size_t>(cpuSize), worstIndex % 4,
                static_cast<double>(a[worstIndex]), static_cast<double>(b[worstIndex]));
    return worst;
}

/// GL leaves the precision of bilinear filter weights to the driver; the
/// CPU loop uses floats. On llvmpipe the difference reaches about 1/256 of
/// the contrast between neighbouring source texels, plus half-float
/// rounding (measured 2026-12-10, HDR and LDR sky: llvmpipe 0.0018 and
/// 0.0049, RX 6600 0.0036 and 0.0020). The worst contrast here is the HDR sky's 0.25 to 2.0
/// step, so the bound is about 1.75/256 + 0.0005, about 0.0073; the
/// tolerance is twice that. A wrong face or mapping differs by whole units
/// (0.69 and 1.75 with +X flipped). The bound holds only for skies of that
/// contrast: beside a sun, 1/256 of its radiance swamps it, so the sun is
/// checked apart (GpuClampsTheSunToTheHalfFloatRange).
constexpr float PARITY_TOLERANCE = 1.0f / 64.0f;

class EquirectToCubemapTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        ASSERT_TRUE(m_converter.init(std::string(VESTIGE_SHADER_DIR)
                                     + "/equirect_to_cubemap.comp.glsl"));
    }

    EquirectToCubemap m_converter;
};

} // namespace

TEST_F(EquirectToCubemapTest, GpuMatchesCpuOnHdrSky)
{
    ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
    const std::string path = writeHdrSky(64, 32, false);
    const float worst = worstRelativeDifference(path, m_converter);
    std::filesystem::remove(path);
    EXPECT_LT(worst, PARITY_TOLERANCE);
    std::printf("HDR worst relative difference: %g\n", static_cast<double>(worst));
}

TEST_F(EquirectToCubemapTest, GpuMatchesCpuOnOddWidthLdrSky)
{
    ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
    const std::string path = writeLdrSky(63, 42);
    const float worst = worstRelativeDifference(path, m_converter);
    std::filesystem::remove(path);
    EXPECT_LT(worst, PARITY_TOLERANCE);
    std::printf("LDR worst relative difference: %g\n", static_cast<double>(worst));
}

TEST_F(EquirectToCubemapTest, GpuClampsTheSunToTheHalfFloatRange)
{
    ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
    const std::string path = writeHdrSky(64, 32, true);
    Skybox gpu;
    {
        const ScopedConversionWatch watch;
        ASSERT_TRUE(gpu.loadEquirectangular(path, &m_converter));
        watch.expectShownBy(gpu);
    }
    std::filesystem::remove(path);

    int faceSize = 0;
    const std::vector<float> texels = readCubemap(gpu.getTextureId(), faceSize);
    float brightest = 0.0f;
    for (float value : texels)
    {
        ASSERT_TRUE(std::isfinite(value));
        brightest = std::max(brightest, value);
    }
    EXPECT_EQ(brightest, 65504.0f) << "the sun should reach the clamp, not past it";
}

} // namespace Vestige::Test
