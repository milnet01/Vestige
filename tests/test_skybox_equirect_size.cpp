// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_skybox_equirect_size.cpp
/// @brief 3D_E-0874 lane-04 — Skybox::loadEquirectangular refuses an image
///        whose header size it cannot convert, and keeps the sky it had.
///
/// The on-disk cap alone did not bound the decoded size, and a one-row image
/// gave a cubemap face size of zero: the load reported success with a
/// texture that had no storage, after deleting the old sky.

#include "gl_test_fixture.h"
#include "test_helpers.h"

#include "renderer/skybox.h"

#include <gtest/gtest.h>

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <stb_image_write.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Vestige::Test
{

namespace
{

/// Writes a grey single-channel PNG of the given size and returns its path.
std::string writeGreyPng(const std::string& name, int w, int h)
{
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h), 128);
    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_equirect_" + name + "_" + Testing::vestigeTestStamp() + ".png")).string();
    EXPECT_NE(stbi_write_png(path.c_str(), w, h, 1, pixels.data(), w), 0);
    return path;
}

}  // namespace

class SkyboxEquirectSizeTest : public GLTestFixture {};

TEST_F(SkyboxEquirectSizeTest, OneRowImageIsRefusedAndTheOldSkyKept)
{
    const std::string good = writeGreyPng("good", 8, 4);
    const std::string oneRow = writeGreyPng("one_row", 8, 1);
    const Testing::ScopedTempFiles cleanup({good, oneRow});

    Skybox skybox;
    ASSERT_TRUE(skybox.loadEquirectangular(good));
    const GLuint before = skybox.getTextureId();

    EXPECT_FALSE(skybox.loadEquirectangular(oneRow));
    EXPECT_TRUE(skybox.hasTexture());
    EXPECT_EQ(skybox.getTextureId(), before) << "a refused load replaced the sky";
}

TEST_F(SkyboxEquirectSizeTest, AnExrLoadsTheRightWayUp_1655)
{
    Skybox skybox;
    ASSERT_TRUE(skybox.loadEquirectangular(
        std::string(VESTIGE_TEXTURE_FIXTURES_DIR) + "/hdr_2x3.exr"));

    // Its three rows give a cubemap of one texel a face. Straight up is midway
    // between the two pixels of the top row, straight down of the bottom row.
    const auto face = [&skybox](int layer)
    {
        glm::vec4 texel(-1.0f);
        glGetTextureSubImage(skybox.getTextureId(), 0, 0, 0, layer, 1, 1, 1, GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(sizeof(texel)), &texel[0]);
        return glm::vec3(texel);
    };
    const glm::vec3 up = face(2);
    const glm::vec3 down = face(3);
    EXPECT_NEAR(up.b, 0.5f * (1.0f + 8.0f), 0.05f);
    EXPECT_NEAR(down.b, 0.5f * (32.0f + 0.25f), 0.05f);
    EXPECT_NEAR(up.r, 0.5f * (0.25f + 2.0f), 0.05f);
    EXPECT_NEAR(down.r, 0.5f * (0.75f + 64.0f), 0.1f);
}

TEST_F(SkyboxEquirectSizeTest, ImageWiderThanTheTextureLimitIsRefused)
{
    // Compresses to a few kilobytes, so the on-disk cap never sees it.
    const std::string wide = writeGreyPng("wide", 16385, 2);
    const Testing::ScopedTempFiles cleanup({wide});

    Skybox skybox;
    EXPECT_FALSE(skybox.loadEquirectangular(wide));
    EXPECT_FALSE(skybox.hasTexture());
}

TEST_F(SkyboxEquirectSizeTest, ImageWithTooManyPixelsIsRefused)
{
    // Each side is within 16384, but the area is over 8192x4096.
    const std::string big = writeGreyPng("big_area", 8192, 4100);
    const Testing::ScopedTempFiles cleanup({big});

    Skybox skybox;
    EXPECT_FALSE(skybox.loadEquirectangular(big));
    EXPECT_FALSE(skybox.hasTexture());
}

}  // namespace Vestige::Test
