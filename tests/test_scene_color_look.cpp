// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_color_look.cpp
/// @brief 3D_E-1838: a loaded colour look is saved with its scene and is back
///        when a new session opens it.
#include "core/event_bus.h"
#include "editor/file_menu.h"
#include "editor/scene_color_look.h"
#include "editor/scene_serializer.h"
#include "editor/selection.h"
#include "gl_test_fixture.h"
#include "renderer/color_grading_lut.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/cube_loader.h"

#include <nlohmann/json.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace Vestige::Test
{

namespace fs = std::filesystem;

class SceneColorLookTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        fs::create_directories(m_assets / "luts");
        fs::copy(VESTIGE_SHADER_DIR, m_assets / "shaders", fs::copy_options::recursive);
        for (const fs::path& file : {m_look, m_dir.path() / "outside.cube"})
        {
            std::ofstream out(file);
            out << "LUT_3D_SIZE 2\n";
            for (int i = 0; i < 8; ++i)
            {
                out << "1.0 0.0 0.0\n";
            }
        }
        CubeLoader::setSandboxRoots({m_assets});
    }

    void TearDown() override
    {
        CubeLoader::setSandboxRoots(m_rootsBefore);
    }

    /// One run of the editor: its own renderer and File menu.
    struct Session
    {
        explicit Session(const fs::path& assets)
        {
            EXPECT_TRUE(renderer.loadShaders(assets.string()));
            renderer.initFramebuffers(64, 64, 1);
            menu.setResourceManager(&resources);
            menu.setRenderer(&renderer);
        }

        ColorGradeLoad loadLook(const fs::path& file)
        {
            return renderer.loadColorGradingLut(file.string(), file.stem().string(),
                                                CubeFileSource::USER_CHOICE);
        }

        EventBus bus;
        Renderer renderer{bus};
        ResourceManager resources;
        Scene scene{"Look"};
        Selection selection;
        FileMenu menu;
    };

    nlohmann::json savedScene() const
    {
        std::ifstream in(m_scenePath);
        return nlohmann::json::parse(in);
    }

    Testing::ScopedTempDir m_dir{"scene_look"};
    fs::path m_assets = m_dir.path() / "assets";
    fs::path m_look = m_assets / "luts" / "evening.cube";
    fs::path m_scenePath = m_dir.path() / "look.scene";
    std::vector<fs::path> m_rootsBefore = CubeLoader::getSandboxRoots();
};

TEST_F(SceneColorLookTest, ALoadedLookIsBackAfterARestart_1838)
{
    {
        Session first(m_assets);
        ASSERT_EQ(first.loadLook(m_look), ColorGradeLoad::LOADED);
        first.menu.saveSceneTo(&first.scene, first.selection, m_scenePath);
    }
    EXPECT_EQ(savedScene()["color_look"]["file"], "luts/evening.cube")
        << "the path must hold on another computer";

    Session second(m_assets);
    ASSERT_FALSE(second.renderer.isColorGradingEnabled());
    second.menu.openSceneFile(&second.scene, second.selection, m_scenePath);
    EXPECT_TRUE(second.renderer.isColorGradingEnabled());
    EXPECT_EQ(second.renderer.getColorGradingPresetName(), "evening");
    EXPECT_EQ(second.menu.getLoadProblem(), "");

    // A new scene does not take the look of the last one.
    second.menu.newScene(&second.scene, second.selection);
    EXPECT_FALSE(second.renderer.isColorGradingEnabled());
    EXPECT_EQ(second.renderer.getColorGradingPresetName(), "Neutral");
}

TEST_F(SceneColorLookTest, AMissingLookIsNamedAndTheSceneKeepsItsPath_1838)
{
    {
        Session first(m_assets);
        ASSERT_EQ(first.loadLook(m_look), ColorGradeLoad::LOADED);
        first.menu.saveSceneTo(&first.scene, first.selection, m_scenePath);
    }
    fs::remove(m_look);

    Session second(m_assets);
    second.renderer.setColorGradingEnabled(true);
    second.renderer.nextColorGradingPreset();
    second.menu.openSceneFile(&second.scene, second.selection, m_scenePath);
    EXPECT_NE(second.menu.getLoadProblem().find("evening.cube"), std::string::npos)
        << second.menu.getLoadProblem();
    EXPECT_FALSE(second.renderer.isColorGradingEnabled());
    EXPECT_EQ(second.renderer.getColorGradingPresetName(), "Neutral");

    second.menu.saveScene(&second.scene);
    EXPECT_EQ(savedScene()["color_look"]["file"], "luts/evening.cube");

    // Once the user picks another look, the missing one is forgotten.
    second.renderer.setColorGradingEnabled(true);
    second.menu.saveScene(&second.scene);
    EXPECT_FALSE(savedScene().contains("color_look"));
}

TEST_F(SceneColorLookTest, AnOlderSceneOpensAsBefore_1838)
{
    Session session(m_assets);
    session.menu.saveSceneTo(&session.scene, session.selection, m_scenePath);
    nlohmann::json older = savedScene();
    EXPECT_FALSE(older.contains("color_look"));
    older["vestige_scene"]["format_version"] = 4;
    std::ofstream(m_scenePath) << older.dump();

    session.renderer.setColorGradingEnabled(true);
    session.renderer.nextColorGradingPreset();
    const std::string builtIn = session.renderer.getColorGradingPresetName();
    session.menu.openSceneFile(&session.scene, session.selection, m_scenePath);
    EXPECT_EQ(session.menu.getLoadProblem(), "");
    EXPECT_TRUE(session.renderer.isColorGradingEnabled());
    EXPECT_EQ(session.renderer.getColorGradingPresetName(), builtIn);
}

TEST_F(SceneColorLookTest, ASceneMayNotReadALookOutsideTheAssets_1838)
{
    const fs::path outside = m_dir.path() / "outside.cube";
    EXPECT_NE(colorLookOutsideAssetsNote(outside).find("outside the assets folder"),
              std::string::npos);
    EXPECT_EQ(colorLookOutsideAssetsNote(m_look), "");

    Session session(m_assets);
    const std::string problem = applyColorLook({outside.string()}, session.renderer);
    EXPECT_NE(problem.find("outside the assets folder"), std::string::npos) << problem;
    EXPECT_FALSE(session.renderer.isColorGradingEnabled());
}

TEST(SceneColorLookJson, ADamagedBlockCountsAsNoLook_1838)
{
    ColorLookSceneSettings look{"old.cube"};
    EXPECT_EQ(colorLookFromJson(nlohmann::json::object(), look), 0);
    EXPECT_EQ(look.file, "");
    for (const char* damaged : {R"({"color_look": 3})", R"({"color_look": {}})",
                                R"({"color_look": {"file": 7}})"})
    {
        look.file = "old.cube";
        EXPECT_EQ(colorLookFromJson(nlohmann::json::parse(damaged), look), 1) << damaged;
        EXPECT_EQ(look.file, "");
    }
}

} // namespace Vestige::Test
