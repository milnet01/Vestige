// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_color_look.cpp
/// @brief 3D_E-1838: a loaded colour look is saved with its scene and is back
///        when a new session opens it.
#include "core/event_bus.h"
#include "core/system_events.h"
#include "editor/command_history.h"
#include "editor/file_menu.h"
#include "editor/play_session.h"
#include "editor/scene_color_look.h"
#include "editor/scene_serializer.h"
#include "editor/selection.h"
#include "gl_test_fixture.h"
#include "physics/physics_world.h"
#include "renderer/color_grading_lut.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "test_helpers.h"
#include "utils/cube_loader.h"
#include "utils/load_guard.h"

#include <nlohmann/json.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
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
        g_guardedLoadProbe = nullptr;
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
            menu.setCommandHistory(&history);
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
        CommandHistory history;
        FileMenu menu;

        std::string shown() const
        {
            return renderer.isColorGradingEnabled() ? renderer.getColorGradingPresetName() : "off";
        }

        void open(const fs::path& path) { menu.openSceneFile(&scene, selection, path); }

        /// A change of look as the menu and F8 make it in Edit mode.
        /// @return Whether it left the scene marked as changed.
        template <typename Change>
        bool edit(Change change)
        {
            menu.markClean();
            const ColorLookSceneSettings before = captureColorLook(renderer);
            change();
            menu.markIfColorLookChanged(before);
            return menu.isDirty();
        }
        bool tick(bool on) { return edit([&] { renderer.setColorGradingEnabled(on); }); }
        bool pressF8() { return edit([&] { renderer.nextColorGradingPreset(); }); }
    };

    /// A scene file that uses the look evening.cube.
    void saveSceneWithLook()
    {
        Session session(m_assets);
        ASSERT_EQ(session.loadLook(m_look), ColorGradeLoad::LOADED);
        session.menu.saveSceneTo(&session.scene, session.selection, m_scenePath);
        ASSERT_FALSE(savedScene()["color_look"].contains("in_use"));
    }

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
    second.renderer.nextColorGradingPreset();
    second.menu.openSceneFile(&second.scene, second.selection, m_scenePath);
    EXPECT_NE(second.menu.getLoadProblem().find("evening.cube"), std::string::npos)
        << second.menu.getLoadProblem();
    EXPECT_FALSE(second.renderer.isColorGradingEnabled());
    EXPECT_EQ(second.renderer.getColorGradingPresetName(), "Neutral");

    second.menu.saveScene(&second.scene);
    EXPECT_EQ(savedScene()["color_look"]["file"], "luts/evening.cube");

    EXPECT_FALSE(savedScene()["color_look"].contains("in_use"));

    // A built-in look shows instead: the missing one stays, not in use.
    EXPECT_TRUE(second.pressF8());
    second.menu.saveScene(&second.scene);
    EXPECT_EQ(savedScene()["color_look"]["file"], "luts/evening.cube");
    EXPECT_EQ(savedScene()["color_look"]["in_use"], false);
}

TEST_F(SceneColorLookTest, ALookTurnedOffStaysWithTheScene_1838)
{
    ASSERT_NO_FATAL_FAILURE(saveSceneWithLook());
    {
        Session session(m_assets);
        session.open(m_scenePath);
        ASSERT_EQ(session.shown(), "evening");
        EXPECT_FALSE(session.menu.isDirty());
        EXPECT_TRUE(session.tick(false)) << "the change is not marked as unsaved";
        session.menu.saveScene(&session.scene);
        EXPECT_EQ(savedScene()["color_look"]["file"], "luts/evening.cube");
        EXPECT_EQ(savedScene()["color_look"]["in_use"], false);
        EXPECT_TRUE(session.tick(true));
        EXPECT_EQ(session.shown(), "evening") << "the tick turned another look on";
        session.tick(false);
    }
    Session later(m_assets);
    later.renderer.nextColorGradingPreset();  // a built-in look of this session
    later.open(m_scenePath);
    EXPECT_EQ(later.shown(), "off") << "not the picture that was saved";
    EXPECT_FALSE(later.menu.isDirty());
    later.tick(true);
    EXPECT_EQ(later.shown(), "evening");
}

TEST_F(SceneColorLookTest, CyclingAwayFromALookKeepsItWithTheScene_1838)
{
    ASSERT_NO_FATAL_FAILURE(saveSceneWithLook());
    Session session(m_assets);
    session.open(m_scenePath);
    EXPECT_TRUE(session.pressF8());
    EXPECT_EQ(session.shown(), "off") << "a loaded look is the last of the round";
    session.menu.saveScene(&session.scene);
    EXPECT_EQ(savedScene()["color_look"]["file"], "luts/evening.cube");
    EXPECT_EQ(savedScene()["color_look"]["in_use"], false);

    EXPECT_FALSE(session.pressF8()) << "a built-in look is not saved, so nothing is unsaved";
    EXPECT_EQ(session.shown(), "Warm Golden");
    session.tick(false);
    session.tick(true);
    EXPECT_EQ(session.shown(), "Warm Golden") << "the tick brings back what it turned off";
    for (int i = 0; i < 3; ++i)
    {
        session.pressF8();
    }
    EXPECT_TRUE(session.pressF8());
    EXPECT_EQ(session.shown(), "evening");
}

TEST_F(SceneColorLookTest, ALookGoesWithItsScene_1838)
{
    ASSERT_NO_FATAL_FAILURE(saveSceneWithLook());
    Session session(m_assets);
    session.open(m_scenePath);
    session.menu.newScene(&session.scene, session.selection);
    EXPECT_EQ(session.renderer.getColorGradingLut()->getPresetCount(), 5) << "a look of the last scene";
    session.menu.saveSceneTo(&session.scene, session.selection, m_dir.path() / "new.scene");
    std::ifstream in(m_dir.path() / "new.scene");
    EXPECT_FALSE(nlohmann::json::parse(in).contains("color_look"));
}

TEST_F(SceneColorLookTest, StopUndoesALookChangedInPlay_1838)
{
    Session session(m_assets);
    SceneManager scenes;
    scenes.createScene("Play");
    scenes.setActiveScene("Play");
    PhysicsWorld physics;
    PlaySession play(scenes, session.resources, physics);
    play.setRenderer(&session.renderer);
    play.attach(session.bus);
    ASSERT_EQ(session.loadLook(m_look), ColorGradeLoad::LOADED);
    session.menu.markClean();
    session.bus.publish(ScenePlaybackChangedEvent(false));
    session.bus.publish(ScenePlaybackChangedEvent(true));
    session.renderer.nextColorGradingPreset();
    session.renderer.nextColorGradingPreset();
    ASSERT_EQ(session.shown(), "Warm Golden");
    session.bus.publish(ScenePlaybackChangedEvent(false));
    EXPECT_EQ(session.shown(), "evening");
    EXPECT_FALSE(session.menu.isDirty());
}

// Running out of memory here would end the program, with the scene just opened.
TEST_F(SceneColorLookTest, ALookWhoseReadingThrowsIsRefused_1838)
{
    ASSERT_NO_FATAL_FAILURE(saveSceneWithLook());
    Session session(m_assets);
    g_guardedLoadProbe = [](const std::string& path)
    {
        if (path.find("evening.cube") != std::string::npos)
        {
            throw std::bad_alloc();
        }
    };
    session.open(m_scenePath);
    EXPECT_NE(session.menu.getLoadProblem().find("evening.cube"), std::string::npos);
    EXPECT_EQ(session.shown(), "off");
    EXPECT_EQ(captureColorLook(session.renderer).file, "luts/evening.cube");
}

TEST_F(SceneColorLookTest, AnOlderSceneOpensAsBefore_1838)
{
    Session session(m_assets);
    session.menu.saveSceneTo(&session.scene, session.selection, m_scenePath);
    nlohmann::json older = savedScene();
    EXPECT_FALSE(older.contains("color_look"));
    older["vestige_scene"]["format_version"] = 4;
    std::ofstream(m_scenePath) << older.dump();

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
    const std::string problem = applyColorLook({outside.string(), true}, session.renderer);
    EXPECT_NE(problem.find("outside the assets folder"), std::string::npos) << problem;
    EXPECT_FALSE(session.renderer.isColorGradingEnabled());
}

TEST(SceneColorLookJson, ADamagedBlockCountsAsNoLook_1838)
{
    ColorLookSceneSettings look;
    look.file = "old.cube";
    EXPECT_EQ(colorLookFromJson(nlohmann::json::object(), look), 0);
    EXPECT_EQ(look.file, "");
    for (const char* damaged : {R"({"color_look": 3})", R"({"color_look": {}})",
                                R"({"color_look": {"file": 7}})"})
    {
        look.file = "old.cube";
        EXPECT_EQ(colorLookFromJson(nlohmann::json::parse(damaged), look), 1) << damaged;
        EXPECT_EQ(look.file, "");
    }
    // The file is read all the same, and in use.
    EXPECT_EQ(colorLookFromJson(nlohmann::json::parse(
                  R"({"color_look": {"file": "a.cube", "in_use": 0}})"), look), 1);
    EXPECT_EQ(look.file, "a.cube");
    EXPECT_TRUE(look.isInUse);
}

} // namespace Vestige::Test
