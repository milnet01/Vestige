// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_texture_upload.cpp
/// @brief 3D_E-0870 — every 8-bit Texture load path uploads rows that are
///        not 4-byte aligned without shearing them.
///
/// A 3-pixel-wide RGB image has 9-byte rows. Uploaded at the default
/// GL_UNPACK_ALIGNMENT of 4, each row after the first starts 3 bytes late,
/// which banded the terrain diagonally (82d0738). Reads each texture back
/// and compares it with the source, bottom row first (Texture flips images
/// for GL).
#include "gl_test_fixture.h"
#include "renderer/texture.h"
#include "test_helpers.h"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kW = 3;  // 9-byte RGB rows: not a multiple of 4
constexpr int kH = 3;
constexpr int kChannels = 3;

class TextureUploadTest : public GLTestFixture {};

/// Distinct bytes, so a shifted row cannot match by accident.
std::vector<uint8_t> sourcePixels()
{
    std::vector<uint8_t> pixels(static_cast<size_t>(kW * kH * kChannels));
    for (size_t i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<uint8_t>(10 + i * 7);
    }
    return pixels;
}

/// The source with its rows in reverse order, as Texture stores it.
std::vector<uint8_t> flippedRows(const std::vector<uint8_t>& src)
{
    const size_t row = static_cast<size_t>(kW * kChannels);
    std::vector<uint8_t> out(src.size());
    for (size_t y = 0; y < static_cast<size_t>(kH); ++y)
    {
        std::copy_n(src.begin() + static_cast<std::ptrdiff_t>(y * row), row,
                    out.begin() + static_cast<std::ptrdiff_t>((kH - 1 - y) * row));
    }
    return out;
}

std::vector<uint8_t> readBack(const Texture& texture)
{
    std::vector<uint8_t> out(static_cast<size_t>(kW * kH * kChannels), 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(texture.getId(), 0, GL_RGB, GL_UNSIGNED_BYTE,
                      static_cast<GLsizei>(out.size()), out.data());
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    return out;
}

std::string writePng(const std::vector<uint8_t>& pixels)
{
    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_texture_upload_" + Testing::vestigeTestStamp() + ".png")).string();
    EXPECT_NE(stbi_write_png(path.c_str(), kW, kH, kChannels, pixels.data(), kW * kChannels), 0);
    return path;
}

} // namespace

TEST_F(TextureUploadTest, RawRgbWithUnalignedRowsReadsBackIntact)
{
    const auto src = sourcePixels();
    Texture texture;
    ASSERT_TRUE(texture.loadFromMemory(src.data(), kW, kH, kChannels, /*linear=*/true));
    EXPECT_EQ(readBack(texture), flippedRows(src));
}

TEST_F(TextureUploadTest, PngFileWithUnalignedRowsReadsBackIntact)
{
    const auto src = sourcePixels();
    const std::string path = writePng(src);
    Texture texture;
    ASSERT_TRUE(texture.loadFromFile(path, /*linear=*/true));
    EXPECT_EQ(readBack(texture), flippedRows(src));
    std::filesystem::remove(path);
}

TEST_F(TextureUploadTest, PngInMemoryWithUnalignedRowsReadsBackIntact)
{
    const auto src = sourcePixels();
    const std::string path = writePng(src);
    std::vector<unsigned char> bytes;
    {
        // Closed before the remove below: Windows refuses to delete an open file.
        std::ifstream file(path, std::ios::binary);
        ASSERT_TRUE(file.good());
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    Texture texture;
    ASSERT_TRUE(texture.loadFromMemory(bytes.data(), bytes.size(), /*linear=*/true));
    EXPECT_EQ(readBack(texture), flippedRows(src));
    std::filesystem::remove(path);
}

// 3D_E-0874 lane 04: a file wider than a texture may be was refused, but the
// refused size stayed readable from getWidth/getHeight on a texture that held
// nothing.
TEST_F(TextureUploadTest, RefusedOversizeFileLeavesNoSize)
{
    constexpr int tooWide = 16385;  // one past Texture's 16384 limit
    const std::vector<uint8_t> row(static_cast<size_t>(tooWide), 128);
    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_texture_oversize_" + Testing::vestigeTestStamp() + ".png")).string();
    ASSERT_NE(stbi_write_png(path.c_str(), tooWide, 1, 1, row.data(), tooWide), 0);

    Texture texture;
    EXPECT_FALSE(texture.loadFromFile(path, /*linear=*/true));
    EXPECT_FALSE(texture.isLoaded());
    EXPECT_EQ(texture.getWidth(), 0);
    EXPECT_EQ(texture.getHeight(), 0);
    EXPECT_EQ(Texture::generateNormalFromHeight(path, 1.0f), nullptr);
    std::filesystem::remove(path);
}

// 3D_E-0874 lane 04: a filter mode chosen before the pixels arrived was thrown
// away, and a reload put the texture back to trilinear while getFilterMode
// still named the mode chosen earlier.
TEST_F(TextureUploadTest, FilterModeChosenBeforeLoadIsApplied)
{
    const auto src = sourcePixels();
    Texture texture;
    texture.setFilterMode(TextureFilterMode::NEAREST);
    EXPECT_EQ(texture.getFilterMode(), TextureFilterMode::NEAREST);
    ASSERT_TRUE(texture.loadFromMemory(src.data(), kW, kH, kChannels, /*linear=*/true));

    GLint magFilter = 0;
    glGetTextureParameteriv(texture.getId(), GL_TEXTURE_MAG_FILTER, &magFilter);
    EXPECT_EQ(magFilter, GL_NEAREST);
}

TEST_F(TextureUploadTest, FilterModeSurvivesAReload)
{
    const auto src = sourcePixels();
    Texture texture;
    ASSERT_TRUE(texture.loadFromMemory(src.data(), kW, kH, kChannels, /*linear=*/true));
    texture.setFilterMode(TextureFilterMode::NEAREST);
    ASSERT_TRUE(texture.loadFromMemory(src.data(), kW, kH, kChannels, /*linear=*/true));

    GLint magFilter = 0;
    glGetTextureParameteriv(texture.getId(), GL_TEXTURE_MAG_FILTER, &magFilter);
    EXPECT_EQ(magFilter, GL_NEAREST);
    EXPECT_EQ(texture.getFilterMode(), TextureFilterMode::NEAREST);
}

// 3D_E-0874 lane 04: generateNormalFromHeight flipped the height rows on load
// and loadFromMemory flipped them again, so the generated bumps sat upside down
// against the albedo loaded from the same image. A height map with one bright
// row must give a normal map whose slopes flank the row where loadFromFile puts
// it, tilted away from it in v (OpenGL green-up convention).
TEST_F(TextureUploadTest, GeneratedNormalMapLinesUpWithItsAlbedo)
{
    constexpr int w = 4;
    constexpr int h = 6;
    constexpr int ridgeImageRow = 1;  // near the top of the image as written
    std::vector<uint8_t> height(static_cast<size_t>(w * h), 0);
    std::fill_n(height.begin() + ridgeImageRow * w, w, uint8_t{255});

    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_height_ridge_" + Testing::vestigeTestStamp() + ".png")).string();
    ASSERT_NE(stbi_write_png(path.c_str(), w, h, 1, height.data(), w), 0);

    Texture albedo;
    ASSERT_TRUE(albedo.loadFromFile(path, /*linear=*/true));
    auto normal = Texture::generateNormalFromHeight(path, 4.0f);
    std::filesystem::remove(path);
    ASSERT_NE(normal, nullptr);

    auto readRows = [&](const Texture& t)
    {
        std::vector<uint8_t> out(static_cast<size_t>(w * h * 3), 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glGetTextureImage(t.getId(), 0, GL_RGB, GL_UNSIGNED_BYTE,
                          static_cast<GLsizei>(out.size()), out.data());
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        return out;
    };
    const auto albedoPx = readRows(albedo);
    const auto normalPx = readRows(*normal);

    // The row the albedo texture holds the ridge in (texture row 0 = v of 0).
    int ridge = -1;
    for (int row = 0; row < h; ++row)
    {
        if (albedoPx[static_cast<size_t>(row * w * 3)] == 255)
        {
            ridge = row;
        }
    }
    ASSERT_GE(ridge, 1);
    ASSERT_LE(ridge, h - 2);

    auto green = [&](int row) { return int{normalPx[static_cast<size_t>(row * w * 3 + 1)]}; };
    EXPECT_GT(green(ridge + 1), 160) << "above the ridge (higher v) the surface falls away: normal tilts +v";
    EXPECT_LT(green(ridge - 1), 96) << "below the ridge (lower v) the surface rises: normal tilts -v";
    EXPECT_NEAR(green(ridge), 127, 2) << "the ridge top is flat";
}

// A grey + alpha image has no 2-channel upload format; both decode paths
// expand it to RGBA. Each pixel reads back as (grey, grey, grey, alpha).
namespace
{

/// A 3x3 grey + alpha PNG with distinct bytes, and the RGBA it should load as
/// (rows flipped, as Texture stores them).
struct GreyAlphaImage
{
    std::string path;
    std::vector<uint8_t> expectedRgba;
};

GreyAlphaImage writeGreyAlphaPng()
{
    std::vector<uint8_t> src(static_cast<size_t>(kW * kH * 2));
    for (size_t i = 0; i < src.size(); ++i)
    {
        src[i] = static_cast<uint8_t>(20 + i * 11);
    }
    GreyAlphaImage image;
    image.path = (std::filesystem::temp_directory_path()
        / ("vestige_texture_grey_alpha_" + Testing::vestigeTestStamp() + ".png")).string();
    EXPECT_NE(stbi_write_png(image.path.c_str(), kW, kH, 2, src.data(), kW * 2), 0);

    image.expectedRgba.resize(static_cast<size_t>(kW * kH * 4));
    for (int y = 0; y < kH; ++y)
    {
        for (int x = 0; x < kW; ++x)
        {
            const size_t from = static_cast<size_t>((y * kW + x) * 2);
            const size_t to = static_cast<size_t>(((kH - 1 - y) * kW + x) * 4);
            image.expectedRgba[to + 0] = src[from];
            image.expectedRgba[to + 1] = src[from];
            image.expectedRgba[to + 2] = src[from];
            image.expectedRgba[to + 3] = src[from + 1];
        }
    }
    return image;
}

std::vector<uint8_t> readBackRgba(const Texture& texture)
{
    std::vector<uint8_t> out(static_cast<size_t>(kW * kH * 4), 0);
    glGetTextureImage(texture.getId(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      static_cast<GLsizei>(out.size()), out.data());
    return out;
}

} // namespace

TEST_F(TextureUploadTest, GreyAlphaFileLoadsAsRgba)
{
    const GreyAlphaImage image = writeGreyAlphaPng();
    const Testing::ScopedTempFiles cleanup({image.path});
    Texture texture;
    ASSERT_TRUE(texture.loadFromFile(image.path, /*linear=*/true));
    EXPECT_EQ(texture.getWidth(), kW);
    EXPECT_EQ(texture.getHeight(), kH);
    EXPECT_EQ(readBackRgba(texture), image.expectedRgba);
}

TEST_F(TextureUploadTest, GreyAlphaInMemoryLoadsAsRgba)
{
    const GreyAlphaImage image = writeGreyAlphaPng();
    const Testing::ScopedTempFiles cleanup({image.path});
    std::vector<unsigned char> bytes;
    {
        // Closed before the remove below: Windows refuses to delete an open file.
        std::ifstream file(image.path, std::ios::binary);
        ASSERT_TRUE(file.good());
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    Texture texture;
    ASSERT_TRUE(texture.loadFromMemory(bytes.data(), bytes.size(), /*linear=*/true));
    EXPECT_EQ(texture.getWidth(), kW);
    EXPECT_EQ(texture.getHeight(), kH);
    EXPECT_EQ(readBackRgba(texture), image.expectedRgba);
}

// createRepeatingTexture builds the procedural water and caustics textures.
// 3D_E-1653: one channel was stored as red alone, so a grey image looked red.
TEST_F(TextureUploadTest, GreyImageIsGreyInEveryChannel)
{
    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_texture_grey_" + Testing::vestigeTestStamp() + ".png")).string();
    const std::vector<uint8_t> grey = {10, 20, 30, 40, 50, 60, 70, 80, 90};
    ASSERT_NE(stbi_write_png(path.c_str(), kW, kH, 1, grey.data(), kW), 0);
    const Testing::ScopedTempFiles cleanup({path});

    Texture colour;
    ASSERT_TRUE(colour.loadFromFile(path, /*linear=*/false));
    const std::vector<uint8_t> bottomRowFirst = {70, 70, 70, 80, 80, 80, 90, 90, 90,
                                                 40, 40, 40, 50, 50, 50, 60, 60, 60,
                                                 10, 10, 10, 20, 20, 20, 30, 30, 30};
    EXPECT_EQ(readBack(colour), bottomRowFirst);
    GLint format = 0;
    glGetTextureLevelParameteriv(colour.getId(), 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    EXPECT_EQ(format, GL_SRGB8);

    // Data stays one channel, which a shader reads as red, green and blue.
    Texture data;
    ASSERT_TRUE(data.loadFromFile(path, /*linear=*/true));
    std::array<GLint, 4> swizzle{};
    glGetTextureParameteriv(data.getId(), GL_TEXTURE_SWIZZLE_RGBA, swizzle.data());
    EXPECT_EQ(swizzle, (std::array<GLint, 4>{GL_RED, GL_RED, GL_RED, GL_ONE}));
}

TEST_F(TextureUploadTest, RepeatingTextureHasFullMipChainAndRepeatWrap)
{
    constexpr int size = 8;
    std::vector<uint8_t> src(static_cast<size_t>(size * size * 2));
    for (size_t i = 0; i < src.size(); ++i)
    {
        src[i] = static_cast<uint8_t>(i * 3);
    }
    const GLuint texture = createRepeatingTexture(GL_RG8, GL_RG, size, src.data());
    ASSERT_NE(texture, 0u);

    GLint levels = 0;
    GLint wrapS = 0;
    GLint wrapT = 0;
    GLint minFilter = 0;
    GLint magFilter = 0;
    GLint format = 0;
    glGetTextureParameteriv(texture, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    glGetTextureParameteriv(texture, GL_TEXTURE_WRAP_S, &wrapS);
    glGetTextureParameteriv(texture, GL_TEXTURE_WRAP_T, &wrapT);
    glGetTextureParameteriv(texture, GL_TEXTURE_MIN_FILTER, &minFilter);
    glGetTextureParameteriv(texture, GL_TEXTURE_MAG_FILTER, &magFilter);
    glGetTextureLevelParameteriv(texture, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    EXPECT_EQ(levels, 4);  // 8, 4, 2, 1
    EXPECT_EQ(wrapS, GL_REPEAT);
    EXPECT_EQ(wrapT, GL_REPEAT);
    EXPECT_EQ(minFilter, GL_LINEAR_MIPMAP_LINEAR);
    EXPECT_EQ(magFilter, GL_LINEAR);
    EXPECT_EQ(format, GL_RG8);

    std::vector<uint8_t> out(src.size(), 0);
    glGetTextureImage(texture, 0, GL_RG, GL_UNSIGNED_BYTE, static_cast<GLsizei>(out.size()),
                      out.data());
    EXPECT_EQ(out, src);
    glDeleteTextures(1, &texture);
}

TEST_F(TextureUploadTest, RepeatingTextureWithUnalignedRowsReadsBackIntact)
{
    const auto src = sourcePixels();  // 3x3 RGB: 9-byte rows
    const GLuint texture = createRepeatingTexture(GL_RGB8, GL_RGB, kW, src.data());
    ASSERT_NE(texture, 0u);
    std::vector<uint8_t> out(src.size(), 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(texture, 0, GL_RGB, GL_UNSIGNED_BYTE, static_cast<GLsizei>(out.size()),
                      out.data());
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    EXPECT_EQ(out, src);
    glDeleteTextures(1, &texture);
}
