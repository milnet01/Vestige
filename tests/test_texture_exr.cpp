// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_texture_exr.cpp
/// @brief Pins the CPU half of EXR loading, Texture::decodeExr (3D_E-0686).
///
/// Texture::loadFromExr is the only consumer of tinyexr, and before this test
/// nothing opened an .exr at all, so a decode change on a tinyexr bump would
/// have surfaced only as a wrong-looking HDRI. The fixture is a committed 2x3
/// RGBA fp32 image written by tinyexr v1.0.13, with distinct values above 1.0
/// and non-trivial alpha, all exactly representable, so the comparison is
/// exact. Needs no GL context.

#include "renderer/texture.h"
#include "core/logger.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using Vestige::Texture;

namespace
{

const std::string kFixture = std::string(VESTIGE_TEXTURE_FIXTURES_DIR) + "/hdr_2x3.exr";

// The fixture's pixels as authored, TOP row first, RGBA.
constexpr std::array<std::array<float, 8>, 3> kTopDownRows = {{
    {0.25f, 0.5f, 1.0f, 1.0f, 2.0f, 4.0f, 8.0f, 0.5f},
    {16.0f, 0.125f, 0.0f, 1.0f, 1.5f, 3.0f, 6.0f, 0.25f},
    {0.75f, 0.0625f, 32.0f, 1.0f, 64.0f, 0.5f, 0.25f, 0.75f},
}};

/// A number's bytes, as an EXR file holds them.
template <typename T>
std::string raw(const T& value)
{
    return std::string(reinterpret_cast<const char*>(&value), sizeof(value));
}

/// One entry of an EXR header.
std::string attribute(const std::string& name, const std::string& type, const std::string& value)
{
    return name + '\0' + type + '\0' + raw(static_cast<std::int32_t>(value.size())) + value;
}

/// What the header of a tiledExr() says. The file always holds one tile of one
/// pixel, which is right for the values below.
struct TiledExr
{
    std::int32_t width = 1;
    std::int32_t height = 1;
    std::uint32_t tileWidth = 1;
    std::uint32_t tileHeight = 1;
    std::uint8_t levelMode = 0;  ///< 1 when the file has smaller copies too.
    std::vector<std::string> channels = {"B", "G", "R"};
};

/// An uncompressed tiled image of floats: 1 in the first channel, 2 in the next.
std::string tiledExr(const TiledExr& exr)
{
    std::string channels;
    std::string pixel;
    for (const std::string& name : exr.channels)
    {
        channels += name + '\0' + raw(std::int32_t{2}) + raw(std::int32_t{0})
            + raw(std::int32_t{1}) + raw(std::int32_t{1});
        pixel += raw(1.0f + static_cast<float>(pixel.size() / sizeof(float)));
    }
    const std::string window = raw(std::int32_t{0}) + raw(std::int32_t{0})
        + raw(exr.width - 1) + raw(exr.height - 1);
    std::string bytes("\x76\x2f\x31\x01\x02\x02\x00\x00", 8);  // the version, and tiled
    bytes += attribute("channels", "chlist", channels + '\0');
    bytes += attribute("compression", "compression", std::string(1, '\0'));
    bytes += attribute("dataWindow", "box2i", window);
    bytes += attribute("displayWindow", "box2i", window);
    bytes += attribute("lineOrder", "lineOrder", std::string(1, '\0'));
    bytes += attribute("pixelAspectRatio", "float", raw(1.0f));
    bytes += attribute("screenWindowCenter", "v2f", raw(0.0f) + raw(0.0f));
    bytes += attribute("screenWindowWidth", "float", raw(1.0f));
    bytes += attribute("tiles", "tiledesc",
                       raw(exr.tileWidth) + raw(exr.tileHeight) + raw(exr.levelMode));
    bytes += '\0';
    bytes += raw(static_cast<std::uint64_t>(bytes.size() + 8));  // where the tile starts
    bytes += std::string(16, '\0');  // it is tile 0, 0 of the image itself
    return bytes + raw(static_cast<std::int32_t>(pixel.size())) + pixel;
}

/// A file with these bytes, for as long as this lives.
struct TempExr
{
    explicit TempExr(const std::string& bytes)
        : path((std::filesystem::temp_directory_path()
                / ("vestige_exr_" + Vestige::Testing::vestigeTestStamp() + ".exr")).string())
        , cleanup({path})
    {
        std::ofstream(path, std::ios::binary) << bytes;
    }

    std::string path;
    Vestige::Testing::ScopedTempFiles cleanup;
};

/// Expects that decodeExr() refuses a file, for a reason that holds this text.
void expectRefused(const std::string& bytes, const std::string& reason)
{
    const TempExr file(bytes);
    int width = 0;
    int height = 0;
    std::vector<float> rgba;
    EXPECT_FALSE(Texture::decodeExr(file.path, width, height, rgba));
    const std::string last = Vestige::Logger::getEntries().back().message;
    EXPECT_NE(last.find(reason), std::string::npos) << last;
}

}  // namespace

TEST(TextureExr, DecodesFixtureExactlyAndFlipsRowsForOpenGL)
{
    int width = 0;
    int height = 0;
    std::vector<float> rgba;
    ASSERT_TRUE(Texture::decodeExr(kFixture, width, height, rgba));
    ASSERT_EQ(width, 2);
    ASSERT_EQ(height, 3);
    ASSERT_EQ(rgba.size(), 2u * 3u * 4u);

    // OpenGL's row 0 is the bottom of the image, so output row r holds
    // authored row (height - 1 - r).
    for (int r = 0; r < height; ++r)
    {
        const auto& expected = kTopDownRows.at(static_cast<size_t>(height - 1 - r));
        for (size_t i = 0; i < expected.size(); ++i)
        {
            EXPECT_EQ(rgba.at(static_cast<size_t>(r) * 8 + i), expected.at(i))
                << "output row " << r << ", component " << i;
        }
    }
}

TEST(TextureExr, RejectsMissingFile)
{
    int width = 0;
    int height = 0;
    std::vector<float> rgba;
    EXPECT_FALSE(Texture::decodeExr(kFixture + ".missing", width, height, rgba));
    EXPECT_TRUE(rgba.empty());
}

TEST(TextureExr, RejectsNonExrFile)
{
    int width = 0;
    int height = 0;
    std::vector<float> rgba;
    // Any committed non-EXR file will do; this test file's own source is one.
    EXPECT_FALSE(Texture::decodeExr(std::string(VESTIGE_TEXTURE_FIXTURES_DIR)
                                        + "/../../test_texture_exr.cpp",
                                    width, height, rgba));
    EXPECT_TRUE(rgba.empty());
}

// 3D_E-1601: tinyexr takes the memory for as many chunks as a "chunkCount"
// attribute names, up to 16 GB, before it looks for any of them.
TEST(TextureExr, AFileThatNamesMoreChunksThanItHoldsIsRefusedByItsHeader_1601)
{
    std::string bytes;
    {
        std::ifstream in(kFixture, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    ASSERT_GT(bytes.size(), 8u);
    // The image has three rows, so it cannot have four chunks either.
    for (const std::int32_t count : {4, 1'000'000})
    {
        std::string changed = bytes;
        // After the magic number and the version.
        changed.insert(8, attribute("chunkCount", "int", raw(count)));
        expectRefused(changed, "more chunks than it can hold");
    }
}

// 3D_E-1601: tinyexr decodes whole tiles, and never checks that it got the memory.
TEST(TextureExr, ATiledImageLoads)
{
    const TempExr file(tiledExr({}));
    int width = 0;
    int height = 0;
    std::vector<float> rgba;
    ASSERT_TRUE(Texture::decodeExr(file.path, width, height, rgba));
    EXPECT_EQ(width, 1);
    EXPECT_EQ(height, 1);
    EXPECT_EQ(rgba, (std::vector<float>{3.0f, 2.0f, 1.0f, 1.0f}));
}

TEST(TextureExr, ATileOfTerabytesIsRefused_1601)
{
    TiledExr exr;
    exr.tileWidth = exr.tileHeight = 8'388'608;  // the most that tinyexr accepts
    expectRefused(tiledExr(exr), "EXR tiles invalid or too large");
}

TEST(TextureExr, ATileOfNoSizeIsRefused_1601)
{
    TiledExr exr;
    exr.tileWidth = exr.tileHeight = 0;
    expectRefused(tiledExr(exr), "EXR tiles invalid or too large");
}

TEST(TextureExr, ATileWiderThanATextureIsRefused_1601)
{
    TiledExr exr;
    exr.tileWidth = 16385;
    expectRefused(tiledExr(exr), "EXR tiles invalid or too large");
}

// One row of pixels in tiles of the largest size: 800 million numbers for the
// image itself, and as many again for each of its 14 smaller copies.
TEST(TextureExr, WholeTilesOfEveryCopyCountAsMemory_1601)
{
    TiledExr exr;
    exr.width = 16384;
    exr.tileWidth = exr.tileHeight = 16384;
    exr.levelMode = 1;
    expectRefused(tiledExr(exr), "EXR tiles invalid or too large");
}

TEST(TextureExr, AnImageOfTooManyChannelsIsRefused_1601)
{
    TiledExr exr;
    exr.channels.assign(1025, "R");
    expectRefused(tiledExr(exr), "too many channels");

    exr.width = exr.height = 16384;
    exr.channels.assign(5, "R");
    expectRefused(tiledExr(exr), "too many channels");
    // Four fit, so the file is refused for the tiles it does not hold.
    exr.channels.assign(4, "R");
    expectRefused(tiledExr(exr), "more chunks than it can hold");
}

TEST(TextureExr, AHeaderOfMoreThan16MegabytesIsRefused_1601)
{
    std::string bytes = tiledExr({});
    bytes.insert(8, attribute("note", "text", std::string(17'000'000, 'x')));
    expectRefused(bytes, "Failed to read EXR header");
}
