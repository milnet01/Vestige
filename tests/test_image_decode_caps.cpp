// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_image_decode_caps.cpp
/// @brief 3D_E-1034 / 3D_E-1035: stb_image decodes an untrusted image in full
///        before the engine's 16384 size check runs, so stb itself must refuse
///        anything larger. Every engine stb_image caller (textures, foliage,
///        height-to-normal) shares the one compiled implementation.

#include <gtest/gtest.h>

#include <stb_image.h>
#include <stb_image_write.h>

#include <vector>

namespace
{

/// A one-row 8-bit grey PNG @p width pixels wide, encoded in memory.
std::vector<unsigned char> greyRowPng(int width)
{
    std::vector<unsigned char> row(static_cast<size_t>(width), 128);
    std::vector<unsigned char> png;
    stbi_write_png_to_func(
        [](void* context, void* data, int size)
        {
            auto* out = static_cast<std::vector<unsigned char>*>(context);
            const auto* bytes = static_cast<const unsigned char*>(data);
            out->insert(out->end(), bytes, bytes + size);
        },
        &png, width, 1, 1, row.data(), width);
    return png;
}

unsigned char* decode(const std::vector<unsigned char>& png)
{
    int w = 0;
    int h = 0;
    int channels = 0;
    return stbi_load_from_memory(png.data(), static_cast<int>(png.size()),
                                 &w, &h, &channels, 0);
}

}  // namespace

TEST(ImageDecodeCaps, StbRefusesAnImageWiderThan16384)
{
    const auto atCap = greyRowPng(16384);
    ASSERT_FALSE(atCap.empty());
    unsigned char* ok = decode(atCap);
    EXPECT_NE(ok, nullptr);
    stbi_image_free(ok);

    const auto overCap = greyRowPng(16385);
    ASSERT_FALSE(overCap.empty());
    unsigned char* refused = decode(overCap);
    EXPECT_EQ(refused, nullptr);
    stbi_image_free(refused);
}
