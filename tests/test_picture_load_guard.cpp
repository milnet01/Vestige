// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_picture_load_guard.cpp
/// @brief 3D_E-1828: the sky, foliage, ground and height-map loaders refuse a
///        picture whose reading throws, as Texture and the model loaders do.

#include "environment/terrain_material_set.h"
#include "renderer/foliage_renderer.h"
#include "renderer/skybox.h"
#include "renderer/texture.h"
#include "utils/load_guard.h"

#include "gl_test_fixture.h"
#include "test_helpers.h"

#include <stb_image_write.h>

#include <gtest/gtest.h>

#include <array>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace Vestige::Test
{

class PictureLoadGuardTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        const std::vector<unsigned char> grey(8 * 8 * 3, 128);
        ASSERT_NE(stbi_write_png(m_picture.c_str(), 8, 8, 3, grey.data(), 8 * 3), 0);
    }

    void TearDown() override
    {
        g_guardedLoadProbe = nullptr;
    }

    /// From here on, reading the picture runs out of memory.
    static void failEveryLoad() { failLoadOf("picture.png"); }

    /// From here on, reading @p fileName runs out of memory; other reads go on.
    static void failLoadOf(const std::string& fileName)
    {
        Logger::clearEntries();
        g_guardedLoadProbe = [fileName](const std::string& path)
        {
            if (path.find(fileName) != std::string::npos)
            {
                throw std::bad_alloc();
            }
        };
    }

    static int textureCount()
    {
        int count = 0;
        for (GLuint id = 1; id < 20000; ++id)
        {
            count += glIsTexture(id) == GL_TRUE ? 1 : 0;
        }
        return count;
    }

    static bool wasRefused(const std::string& fileName)
    {
        for (const LogEntry& entry : Logger::getEntries())
        {
            if (entry.message.find("file refused") != std::string::npos
                && entry.message.find(fileName) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    Testing::ScopedTempDir m_dir{"picture_guard"};
    std::string m_picture = (m_dir.path() / "picture.png").string();
};

TEST_F(PictureLoadGuardTest, ASkyOfSixFacesIsRefusedAndTheOldOneStays_1828)
{
    Skybox sky;
    const std::vector<std::string> faces(6, m_picture);
    ASSERT_TRUE(sky.loadCubemap(faces));
    failEveryLoad();
    EXPECT_FALSE(sky.loadCubemap(faces));
    EXPECT_TRUE(wasRefused("picture.png"));
    EXPECT_TRUE(sky.hasTexture());
}

// A sky has six files: the log must name the one at fault, and the faces already
// uploaded must not stay in graphics memory.
TEST_F(PictureLoadGuardTest, TheLogNamesTheFaceOfASkyRefused_1828)
{
    const std::vector<unsigned char> grey(8 * 8 * 3, 128);
    const std::string fourth = (m_dir.path() / "fourth.png").string();
    ASSERT_NE(stbi_write_png(fourth.c_str(), 8, 8, 3, grey.data(), 8 * 3), 0);
    std::vector<std::string> faces(6, m_picture);
    faces[3] = fourth;
    Skybox sky;
    ASSERT_TRUE(sky.loadCubemap(faces));
    failLoadOf("fourth.png");
    const int before = textureCount();
    EXPECT_FALSE(sky.loadCubemap(faces));
    EXPECT_TRUE(wasRefused("fourth.png"));
    EXPECT_FALSE(wasRefused("picture.png"));
    EXPECT_EQ(textureCount(), before);
}

// A fault that is no single picture's blames none of them.
TEST_F(PictureLoadGuardTest, AFaultOfTheWholeSetNamesNoPicture_1828)
{
    TerrainLayerDesc layer;
    layer.albedoPath = layer.normalPath = layer.materialPath = m_picture;
    const std::array<TerrainLayerDesc, 4> layers{layer, layer, layer, layer};
    Logger::clearEntries();
    // The first guard is the one round the whole set.
    bool isFirst = true;
    g_guardedLoadProbe = [&isFirst](const std::string&)
    {
        if (std::exchange(isFirst, false))
        {
            throw std::bad_alloc();
        }
    };
    TerrainMaterialSet ground;
    EXPECT_FALSE(ground.load(layers));
    EXPECT_TRUE(wasRefused("a set of ground pictures"));
    EXPECT_FALSE(wasRefused("picture.png"));
}

TEST_F(PictureLoadGuardTest, AnAllRoundSkyIsRefusedAndTheOldOneStays_1828)
{
    Skybox sky;
    ASSERT_TRUE(sky.loadEquirectangular(m_picture));
    failEveryLoad();
    EXPECT_FALSE(sky.loadEquirectangular(m_picture));
    EXPECT_TRUE(wasRefused("picture.png"));
    EXPECT_TRUE(sky.hasTexture());
}

TEST_F(PictureLoadGuardTest, GroundPicturesAreRefused_1828)
{
    TerrainLayerDesc layer;
    layer.albedoPath = layer.normalPath = layer.materialPath = m_picture;
    const std::array<TerrainLayerDesc, 4> layers{layer, layer, layer, layer};
    TerrainMaterialSet ground;
    ASSERT_TRUE(ground.load(layers));
    failEveryLoad();
    EXPECT_FALSE(ground.load(layers));
    EXPECT_TRUE(wasRefused("picture.png"));
    EXPECT_FALSE(ground.isValid());
}

// Only the damaged file throws, on its decoding thread: the log must name it.
TEST_F(PictureLoadGuardTest, TheLogNamesTheGroundPictureRefused_1828)
{
    TerrainLayerDesc layer;
    layer.albedoPath = layer.normalPath = m_picture;
    layer.materialPath = (m_dir.path() / "damaged.png").string();
    const std::array<TerrainLayerDesc, 4> layers{layer, layer, layer, layer};
    Logger::clearEntries();
    g_guardedLoadProbe = [](const std::string& path)
    {
        if (path.find("damaged.png") != std::string::npos)
        {
            throw std::bad_alloc();
        }
    };
    TerrainMaterialSet ground;
    EXPECT_FALSE(ground.load(layers));
    EXPECT_TRUE(wasRefused("damaged.png"));
}

TEST_F(PictureLoadGuardTest, AGrassPictureIsRefused_1828)
{
    FoliageRenderer foliage;
    ASSERT_TRUE(foliage.init(std::string(VESTIGE_SHADER_DIR) + "/.."));
    failEveryLoad();
    foliage.setTypeTexture(0, m_picture);
    EXPECT_TRUE(wasRefused("picture.png"));
}

TEST_F(PictureLoadGuardTest, AHeightMapForBumpsIsRefused_1828)
{
    ASSERT_NE(Texture::generateNormalFromHeight(m_picture, 1.0f), nullptr);
    failEveryLoad();
    EXPECT_EQ(Texture::generateNormalFromHeight(m_picture, 1.0f), nullptr);
    EXPECT_TRUE(wasRefused("picture.png"));
}

} // namespace Vestige::Test
