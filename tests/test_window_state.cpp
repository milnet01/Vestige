// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_window_state.cpp
/// @brief Saved window state: parsing never throws, negative positions
///        restore (lane-02 leads window.cpp:258 and :274). A window that
///        cannot open says why.

#include "core/logger.h"
#include "core/window.h"
#include "core/window_state.h"

#include "gl_test_fixture.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

using namespace Vestige;

TEST(WindowState, ReadsAWellFormedFile)
{
    const auto s = parseWindowState(R"({"width":1600,"height":900,"x":-1820,"y":40,"maximized":true})");
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->width, 1600);
    EXPECT_EQ(s->height, 900);
    EXPECT_TRUE(s->hasPosition);
    EXPECT_EQ(s->x, -1820);
    EXPECT_TRUE(s->maximized);
}

TEST(WindowState, TheSettingsSizeSurvivesTheFile_1560)
{
    WindowState state;
    state.width = 1000;
    state.height = 700;
    state.x = -40;
    state.maximized = true;
    state.settingsWidth = 1920;
    state.settingsHeight = 1080;
    const auto read = parseWindowState(windowStateText(state));
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->width, 1000);
    EXPECT_EQ(read->height, 700);
    EXPECT_EQ(read->x, -40);
    EXPECT_TRUE(read->maximized);
    EXPECT_EQ(read->settingsWidth, 1920);
    EXPECT_EQ(read->settingsHeight, 1080);
}

// Which size a start opens at: the window's own or the settings'.
TEST(WindowState, TheSavedSizeStandsUnlessItNoLongerApplies_1560)
{
    const std::vector<MonitorRect> monitors = {{0, 0, 1920, 1080}, {1920, 0, 1280, 1024}};
    WindowState saved;
    saved.width = 1000;
    saved.height = 700;
    saved.settingsWidth = 1600;
    saved.settingsHeight = 900;
    EXPECT_TRUE(keepsSavedSize(saved, 1600, 900, monitors));
    EXPECT_FALSE(keepsSavedSize(saved, 1280, 720, monitors)) << "the settings changed since";

    WindowState tooBig = saved;
    tooBig.width = 3840;
    tooBig.height = 2160;
    EXPECT_FALSE(keepsSavedSize(tooBig, 1600, 900, monitors)) << "its monitor is gone";
    EXPECT_FALSE(keepsSavedSize(saved, 1600, 900, {}));
    EXPECT_EQ(sizeToRestore(saved, monitors), glm::ivec2(1000, 700));

    WindowState maximised = tooBig;  // on a 4K monitor, unplugged since
    maximised.maximized = true;
    EXPECT_TRUE(keepsSavedSize(maximised, 1600, 900, monitors)) << "it came back un-maximised";
    EXPECT_EQ(sizeToRestore(maximised, monitors), glm::ivec2(1600, 900))
        << "the size it goes back to is off the screen";
    EXPECT_FALSE(keepsSavedSize(maximised, 1280, 720, monitors)) << "the settings changed since";

    WindowState older;  // a file without the settings' size
    older.width = 1000;
    older.height = 700;
    EXPECT_TRUE(keepsSavedSize(older, 1280, 720, monitors));
    older.width = 1280;
    older.height = 1024;
    EXPECT_FALSE(keepsSavedSize(older, 1280, 720, monitors)) << "written in fullscreen";
    older.maximized = true;
    EXPECT_TRUE(keepsSavedSize(older, 1280, 720, monitors));
}

// The failed window shuts GLFW down, so it gets a process of its own.
TEST(WindowFailure, SaysWhatGlfwSaid_1565)
{
    if (!Vestige::Test::GLTestEnvironment::wasInitialized())
    {
        GTEST_SKIP() << "no display";
    }
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            EventBus bus;
            WindowConfig config;
            config.width = 0;
            try
            {
                Window window(config, bus);
            }
            catch (const std::exception&)
            {
                // Tried again below: the same error is logged once.
            }
            try
            {
                Window window(config, bus);
            }
            catch (const std::exception& e)
            {
                int errors = 0;
                for (const LogEntry& entry : Logger::getEntries())
                {
                    std::fprintf(stderr, "log: %s\n", entry.message.c_str());
                    errors += entry.message == "GLFW: Invalid window size 0x720" ? 1 : 0;
                }
                std::fprintf(stderr, "caught: %s\n", e.what());
                // Two exit codes, not one pattern over several lines: the
                // regular expressions of a Windows build have no such thing.
                std::_Exit(errors == 1 ? 3 : 4);
            }
            std::_Exit(0);
        },
        ::testing::ExitedWithCode(3), "caught: .*Invalid window size");
}

TEST(WindowState, FileOverTheSizeCapIsIgnored)
{
    const std::filesystem::path dir = std::filesystem::temp_directory_path()
        / ("vestige_window_state_" + Testing::vestigeTestStamp());
    std::filesystem::create_directories(dir);
    const std::string good = (dir / "good.json").string();
    const std::string big = (dir / "big.json").string();
    {
        std::ofstream(good) << R"({"width":1600,"height":900})";
        std::ofstream out(big);
        out << R"({"width":1600,"height":900})" << std::string(200 * 1024, ' ');
    }

    EXPECT_TRUE(loadWindowStateFile(good).has_value());
    EXPECT_FALSE(loadWindowStateFile(big).has_value());

    std::filesystem::remove_all(dir);
}

// window.cpp:258: value() threw type_error on these, which ended start-up.
TEST(WindowState, MalformedFilesAreIgnoredNotThrown)
{
    for (const char* text : {R"({"width":"x","height":900})", "[]", "5", "null",
                             "{not json", R"({"width":1600,"height":900,"maximized":"yes"})"})
    {
        EXPECT_NO_THROW({
            const auto s = parseWindowState(text);
            if (s)
            {
                EXPECT_FALSE(s->maximized) << text;
            }
        }) << text;
    }
    EXPECT_FALSE(parseWindowState(R"({"width":"x","height":900})").has_value());
    EXPECT_FALSE(parseWindowState("[]").has_value());
}

TEST(WindowState, SizeOutsideTheSaneRangeIsRefused)
{
    EXPECT_FALSE(parseWindowState(R"({"width":100,"height":900})").has_value());
    EXPECT_FALSE(parseWindowState(R"({"width":1600,"height":9000})").has_value());
}

TEST(WindowState, MissingPositionIsNotAPosition)
{
    const auto s = parseWindowState(R"({"width":1600,"height":900})");
    ASSERT_TRUE(s.has_value());
    EXPECT_FALSE(s->hasPosition);
}

// window.cpp:274: "x >= 0 && y >= 0" dropped a window saved on a monitor to
// the left of the primary one.
TEST(WindowState, NegativePositionOnALeftMonitorIsKept)
{
    const std::vector<MonitorRect> monitors = {{-1920, 0, 1920, 1080}, {0, 0, 2560, 1440}};
    WindowState onLeft;
    onLeft.width = 1600;
    onLeft.height = 900;
    onLeft.x = -1820;
    onLeft.y = 40;
    EXPECT_TRUE(titleBarOnAMonitor(onLeft, monitors));

    WindowState offEverything = onLeft;
    offEverything.x = -5000;
    EXPECT_FALSE(titleBarOnAMonitor(offEverything, monitors));
}


// C-419: a position that does not fit an int is dropped, not narrowed to
// some small number that would put the window in the wrong place.
TEST(WindowState, PositionOutsideIntRangeIsDropped)
{
    const auto s = parseWindowState(
        R"({"width":1600,"height":900,"x":4294967396,"y":40})");
    ASSERT_TRUE(s.has_value());
    EXPECT_FALSE(s->hasPosition);
}

TEST(WindowState, TitleBarCheckNearIntMaxDoesNotWrap)
{
    WindowState far;
    far.width = 4096;
    far.height = 900;
    far.x = 2147483647;
    far.y = 0;
    const std::vector<MonitorRect> monitors = {{0, 0, 2560, 1440}};
    EXPECT_FALSE(titleBarOnAMonitor(far, monitors));
}

#ifndef _WIN32
// C-212: window.json lives in the engine's config folder (the one settings
// uses), so Windows gets %LOCALAPPDATA%, not a \tmp folder.
TEST(WindowState, StatePathIsInTheEngineConfigFolder)
{
    const char* old = std::getenv("VESTIGE_CONFIG_DIR");
    const std::string saved = old ? old : "";
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("vestige_ws_" + Vestige::Testing::vestigeTestStamp());
    setenv("VESTIGE_CONFIG_DIR", dir.string().c_str(), 1);
    const std::filesystem::path got = windowStatePath();
    if (old)
    {
        setenv("VESTIGE_CONFIG_DIR", saved.c_str(), 1);
    }
    else
    {
        unsetenv("VESTIGE_CONFIG_DIR");
    }
    EXPECT_EQ(got, dir / "window.json");
}
#endif
