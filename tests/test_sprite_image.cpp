// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_sprite_image.cpp
/// @brief A sprite and a tile draw the pixels of the image their atlas names,
///        the right way up (3D_E-1575).
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "editor/panels/sprite_panel.h"
#include "editor/panels/template_dialog.h"
#include "renderer/debug_draw.h"
#include "renderer/sprite_atlas.h"
#include "renderer/sprite_renderer.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "systems/sprite_system.h"
#include "test_helpers.h"
#include "utils/entity_serializer.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <stb_image_write.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;
using namespace Vestige;

namespace
{

using Pixel = std::array<std::uint8_t, 4>;
constexpr Pixel RED = {255, 0, 0, 255};
constexpr Pixel GREEN = {0, 255, 0, 255};
constexpr Pixel BLUE = {0, 0, 255, 255};
constexpr Pixel BACKGROUND = {51, 51, 51, 255};

constexpr int VIEW = 64;  ///< Pixels across; the view is 2 world units wide.

/// An asset folder with sprites/shapes.json and its image. Frame "flag", the
/// top left 8 x 8 pixels, is red over green; the rest of the image is blue, so
/// a sprite that takes the wrong rows or turns them over shows it.
class SpriteImageTest : public Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        DebugDraw().flush(glm::mat4(1.0f));  // lines other tests queued
        m_base = fs::temp_directory_path()
                 / ("vestige_sprite_image_" + Testing::vestigeTestStamp());
        m_root = m_base / "assets";
        fs::create_directories(m_root / "sprites");
        writeImage(m_root / "sprites" / "shapes.png");
        writeImage(m_base / "outside.png");
        writeAtlas("shapes.json", "shapes.png");
        writeAtlas("escapes.json", "../../outside.png");
        writeAtlas("no_image.json", "gone.png");
        m_resources.setAssetRoot(m_root);
        m_resources.setSandboxRoots({m_root});

        glCreateTextures(GL_TEXTURE_2D, 1, &m_target);
        glTextureStorage2D(m_target, 1, GL_RGBA8, VIEW, VIEW);
        glCreateFramebuffers(1, &m_fbo);
        glNamedFramebufferTexture(m_fbo, GL_COLOR_ATTACHMENT0, m_target, 0);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteTextures(1, &m_target);
        glDisable(GL_CULL_FACE);
        std::error_code ec;
        fs::remove_all(m_base, ec);
    }

    static void writeImage(const fs::path& path)
    {
        constexpr int W = 16;
        constexpr int H = 16;
        std::vector<std::uint8_t> rgba;
        for (int y = 0; y < H; ++y)
        {
            for (int x = 0; x < W; ++x)
            {
                const Pixel& p = x >= 8 || y >= 8 ? BLUE : (y < 4 ? RED : GREEN);
                rgba.insert(rgba.end(), p.begin(), p.end());
            }
        }
        ASSERT_NE(stbi_write_png(path.string().c_str(), W, H, 4, rgba.data(), W * 4), 0);
    }

    void writeAtlas(const std::string& name, const std::string& image) const
    {
        std::ofstream(m_root / "sprites" / name)
            << R"({"frames":[
                {"filename":"flag","frame":{"x":0,"y":0,"w":8,"h":8}}],
                "meta":{"image":")" << image << R"(","size":{"w":16,"h":16}}})";
    }

    /// Reads an entity from scene-file text, puts it at @a position and draws
    /// the 2D pass as SpriteSystem::render does.
    void drawFromSceneFile(const std::string& components, const glm::vec3& position)
    {
        const auto json = nlohmann::json::parse(R"({"name":"S","components":)" + components + "}");
        Entity* entity = EntitySerializer::deserializeEntity(json, m_scene, m_resources);
        ASSERT_NE(entity, nullptr);
        entity->transform.position = position;
        m_scene.update(0.0f);

        std::vector<SpriteDrawEntry> entries;
        SpriteSystem::collectVisible(m_scene, entries);
        std::vector<SpriteSystem::Batch> batches;
        SpriteSystem::buildBatches(entries, batches);
        SpriteSystem::collectTilemapBatches(m_scene, batches);

        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        SpriteRenderer renderer;
        ASSERT_TRUE(renderer.initialize(std::string(VESTIGE_SHADER_DIR) + "/.."));
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, VIEW, VIEW);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_CULL_FACE);  // as the 3D renderer leaves it
        glClearColor(0.2f, 0.2f, 0.2f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        renderer.begin(glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f));
        for (const auto& batch : batches)
        {
            renderer.drawBatch(*static_cast<const SpriteAtlas*>(batch.atlas), batch.instances,
                               batch.pass == SpritePass::Transparent);
        }
        renderer.end();
        EXPECT_EQ(glIsEnabled(GL_CULL_FACE), GL_TRUE) << "end() did not restore culling";
        renderer.shutdown();
    }

    /// The pixel at a place in the view, y up.
    Pixel at(int x, int y) const
    {
        Pixel p{};
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
        return p;
    }

    /// The flag drawn one unit wide in the middle of the view.
    void expectFlagInTheMiddle() const
    {
        EXPECT_EQ(at(32, 40), RED) << "the image's top half";
        EXPECT_EQ(at(32, 24), GREEN) << "the image's bottom half";
        EXPECT_EQ(at(4, 4), BACKGROUND) << "outside the sprite";
    }

    fs::path m_base;
    fs::path m_root;
    ResourceManager m_resources;
    Scene m_scene{"s"};
    GLuint m_target = 0;
    GLuint m_fbo = 0;
};

} // namespace

TEST_F(SpriteImageTest, ASpriteFromASceneFileDrawsItsImage)
{
    drawFromSceneFile(
        R"({"Sprite":{"atlas":"sprites/shapes.json","frame":"flag","pixelsPerUnit":8}})",
        glm::vec3(0.0f));
    expectFlagInTheMiddle();
}

TEST_F(SpriteImageTest, AFlippedSpriteIsStillDrawn)
{
    drawFromSceneFile(
        R"({"Sprite":{"atlas":"sprites/shapes.json","frame":"flag","pixelsPerUnit":8,"flipX":true}})",
        glm::vec3(0.0f));
    expectFlagInTheMiddle();
}

TEST_F(SpriteImageTest, ATileFromASceneFileDrawsItsImage)
{
    // A tile's corner, not its middle, is at the map's origin.
    drawFromSceneFile(
        R"({"Tilemap":{"atlas":"sprites/shapes.json","tiles":[{},{"frame":"flag"}],
            "layers":[{"width":1,"height":1,"cells":[1]}]}})",
        glm::vec3(-0.5f, -0.5f, 0.0f));
    expectFlagInTheMiddle();
}

TEST_F(SpriteImageTest, TwoSpritesOfOneFileShareItsAtlas)
{
    const auto first = m_resources.getSpriteAtlas("sprites/shapes.json");
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(m_resources.getSpriteAtlas("assets/sprites/shapes.json"), first);
    EXPECT_EQ(first->sourcePath(), "sprites/shapes.json") << "the path a scene saves";
}

TEST_F(SpriteImageTest, AnImageOutsideTheAssetFolderIsNotLoaded)
{
    const auto atlas = m_resources.loadSpriteAtlas("sprites/escapes.json");
    ASSERT_NE(atlas, nullptr);
    EXPECT_TRUE(m_resources.isDefaultTexture(atlas->texture()));
    EXPECT_EQ(m_resources.loadSpriteAtlas("../outside.json"), nullptr);
}

TEST_F(SpriteImageTest, ThePanelLoadsTheImageWithTheAtlas)
{
    SpritePanel panel;
    ASSERT_TRUE(panel.loadAtlasFromPath("sprites/shapes.json", &m_resources));
    ASSERT_NE(panel.getLoadedAtlas()->texture(), nullptr);
    EXPECT_FALSE(m_resources.isDefaultTexture(panel.getLoadedAtlas()->texture()));
    EXPECT_NE(panel.getLoadedAtlas()->textureId(), 0u);

    ASSERT_TRUE(panel.loadAtlasFromPath("sprites/no_image.json", &m_resources));
    EXPECT_TRUE(m_resources.isDefaultTexture(panel.getLoadedAtlas()->texture()));
}

// A template that names no picture opens as an empty screen.
TEST_F(SpriteImageTest, The2DTemplatesNameFramesTheShippedShapesHave)
{
    ResourceManager shipped;
    const fs::path assets = fs::path(VESTIGE_SOURCE_ROOT) / "assets";
    shipped.setAssetRoot(assets);
    shipped.setSandboxRoots({assets});
    for (const auto& config : TemplateDialog::getTemplates())
    {
        if (config.type != GameTemplateType::SIDE_SCROLLER_2D
            && config.type != GameTemplateType::SHMUP_2D)
        {
            continue;
        }
        SCOPED_TRACE(config.displayName);
        TemplateDialog::applyTemplate(config, &m_scene, &shipped, nullptr);
        std::unordered_set<std::string> drawn;
        m_scene.forEachEntity([&](const Entity& e)
        {
            if (const auto* sprite = e.getComponent<SpriteComponent>())
            {
                ASSERT_NE(sprite->atlas, nullptr);
                EXPECT_FALSE(shipped.isDefaultTexture(sprite->atlas->texture()));
                EXPECT_NE(sprite->atlas->find(sprite->frameName), nullptr) << sprite->frameName;
                drawn.insert(e.getName());
            }
            if (const auto* map = e.getComponent<TilemapComponent>())
            {
                for (std::size_t i = 1; i < map->tileDefs.size(); ++i)
                {
                    ASSERT_NE(map->atlas, nullptr);
                    EXPECT_NE(map->atlas->find(map->tileDefs[i].atlasFrameName), nullptr);
                    drawn.insert(e.getName());
                }
            }
        });
        EXPECT_EQ(drawn.count("Player"), 1u);
        if (config.type == GameTemplateType::SIDE_SCROLLER_2D)
        {
            EXPECT_EQ(drawn.count("GroundTiles"), 1u);
            EXPECT_EQ(drawn.count("Platform_A"), 1u);
        }
    }
}
