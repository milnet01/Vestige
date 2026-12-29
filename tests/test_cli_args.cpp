// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cli_args.cpp
/// @brief Unit tests for the Vestige CLI parser (app/cli_args.cpp) — verifies
///        the flag→EngineConfig mapping headlessly (no engine bring-up), with
///        focus on the meadow-scene flags --material-demo and --profile-log
///        (phase_10_meadow_benchmark_scene_design.md §11).

#include "../app/cli_args.h"
#include "core/engine.h"

#include "test_helpers.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace
{

// Runs parseArgs over a fake argv (argv[0] is a program name), returning the
// resulting config + success flag + exit code so tests can assert on them.
struct ParseResult
{
    Vestige::EngineConfig config;
    bool                  ok = false;
    int                   exitCode = -1;
};

ParseResult run(std::vector<std::string> args)
{
    std::vector<std::string> owned;
    owned.reserve(args.size() + 1);
    owned.emplace_back("vestige");  // argv[0]
    for (auto& a : args) owned.push_back(a);

    std::vector<char*> argv;
    argv.reserve(owned.size());
    for (auto& s : owned) argv.push_back(s.data());

    ParseResult r;
    r.exitCode = 0;
    r.ok = Vestige::parseArgs(static_cast<int>(argv.size()), argv.data(),
                              r.config, r.exitCode);
    return r;
}

} // namespace

// --- Defaults ---------------------------------------------------------------

TEST(CliArgs, NoArgsLeavesSceneFlagsOff)
{
    auto r = run({});
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.config.materialDemo);
    EXPECT_FALSE(r.config.biblicalDemo);
    EXPECT_TRUE(r.config.profileLogPath.empty());
    EXPECT_FALSE(r.config.startInPlayMode);
}

// --- --material-demo --------------------------------------------------------

TEST(CliArgs, MaterialDemoSetsFlag)
{
    auto r = run({"--material-demo"});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.config.materialDemo);
    EXPECT_FALSE(r.config.biblicalDemo);
}

TEST(CliArgs, MaterialAndBiblicalAreIndependentFlags)
{
    // Both may be set on the command line; precedence (biblical wins) is
    // resolved in Engine::initialize(), not in the parser.
    auto r = run({"--material-demo", "--biblical-demo"});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.config.materialDemo);
    EXPECT_TRUE(r.config.biblicalDemo);
}

// --- --street-demo (3D_E-1843) ----------------------------------------------

TEST(CliArgs, StreetDemoTakesTheNumberOfPeople_1843)
{
    EXPECT_FALSE(run({}).config.streetDemoPeople);
    EXPECT_EQ(run({"--street-demo"}).config.streetDemoPeople,
              Vestige::EngineConfig::DEFAULT_STREET_PEOPLE);
    EXPECT_EQ(run({"--street-demo=0"}).config.streetDemoPeople, 0);
    EXPECT_EQ(run({"--street-demo=40"}).config.streetDemoPeople, 40);
    for (const char* bad : {"--street-demo=", "--street-demo=-1", "--street-demo=201",
                            "--street-demo=4x", "--street-demo= 4",
                            "--street-demo=99999999999999"})
    {
        const auto r = run({bad});
        EXPECT_FALSE(r.ok) << bad;
        EXPECT_EQ(r.exitCode, 2) << bad;
    }
}

// --- --profile-log ----------------------------------------------------------

TEST(CliArgs, ProfileLogBareUsesNonEmptySentinel)
{
    auto r = run({"--profile-log"});
    EXPECT_TRUE(r.ok);
    // Bare form yields a non-empty sentinel (ProfileLog resolves it to a
    // timestamped default at open time); logging is therefore "on".
    EXPECT_FALSE(r.config.profileLogPath.empty());
}

TEST(CliArgs, ProfileLogWithPathTakesThePath)
{
    auto r = run({"--profile-log=/tmp/run42.csv"});
    EXPECT_TRUE(r.ok);
    EXPECT_EQ(r.config.profileLogPath, "/tmp/run42.csv");
}

TEST(CliArgs, FrameLogTakesThePath)
{
    auto r = run({"--frame-log=/tmp/run42.csv"});
    EXPECT_TRUE(r.ok);
    EXPECT_EQ(r.config.frameLogPath, "/tmp/run42.csv");
}

TEST(CliArgs, FrameLogWithEmptyPathIsAnError)
{
    auto r = run({"--frame-log="});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 2);
}

TEST(CliArgs, ProfileLogWithEmptyPathIsAnError)
{
    auto r = run({"--profile-log="});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 2);
}

// --- Existing flags still parse (regression) --------------------------------

TEST(CliArgs, PlayFlagSetsPlayMode)
{
    auto r = run({"--play"});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.config.startInPlayMode);
    EXPECT_FALSE(r.config.enableGameScreens);
}

TEST(CliArgs, PlayerFlagPlaysWithTheGameScreens)
{
    // 3D_E-0746 — the only way to reach the player menus from this binary.
    auto r = run({"--player"});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.config.startInPlayMode);
    EXPECT_TRUE(r.config.enableGameScreens);
}

TEST(CliArgs, EditorAfterPlayerRestoresTheEditorDefault)
{
    // 3D_E-0769 — --editor is the default, so it must undo all of --player.
    auto r = run({"--player", "--editor"});
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.config.startInPlayMode);
    EXPECT_FALSE(r.config.enableGameScreens);
}

TEST(CliArgs, SceneFlagTakesPathValue)
{
    auto r = run({"--scene", "my.scene"});
    EXPECT_TRUE(r.ok);
    EXPECT_EQ(r.config.startupScene, "my.scene");
}

TEST(CliArgs, OneBarePathIsTheStartupScene)
{
    // 3D_E-1050 — the desktop entry runs `vestige-editor %f`, which hands the
    // editor a bare path, not `--scene PATH`.
    auto r = run({"/home/me/walk.scene"});
    EXPECT_TRUE(r.ok);
    EXPECT_EQ(r.config.startupScene, "/home/me/walk.scene");
}

TEST(CliArgs, BarePathWorksBesideOptions)
{
    auto r = run({"--player", "walk.scene"});
    EXPECT_TRUE(r.ok);
    EXPECT_EQ(r.config.startupScene, "walk.scene");
    EXPECT_TRUE(r.config.enableGameScreens);
}

TEST(CliArgs, TwoScenePathsAreAnError)
{
    auto bareTwice = run({"a.scene", "b.scene"});
    EXPECT_FALSE(bareTwice.ok);
    EXPECT_EQ(bareTwice.exitCode, 2);

    auto mixed = run({"--scene", "a.scene", "b.scene"});
    EXPECT_FALSE(mixed.ok);
    EXPECT_EQ(mixed.exitCode, 2);
}

TEST(CliArgs, TestFailAfterWindowIsOffUnlessGiven)
{
    EXPECT_FALSE(run({}).config.testFailAfterWindow);
    auto r = run({"--test-fail-after-window"});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.config.testFailAfterWindow);
}

TEST(CliArgs, OptionMissingItsValueIsAnError)
{
    for (const char* option : {"--scene", "--assets", "--bake-acoustics", "--demo-capture", "--stills"})
    {
        auto r = run({option});
        EXPECT_FALSE(r.ok) << option;
        EXPECT_EQ(r.exitCode, 2) << option;
    }
}

TEST(CliArgs, TwoSceneOptionsAreAnError)
{
    // 3D_E-0769 — both write the startup scene; the parser refuses to pick one.
    auto both = run({"--scene", "a.scene", "--bake-acoustics", "b.scene"});
    EXPECT_FALSE(both.ok);
    EXPECT_EQ(both.exitCode, 2);

    auto twice = run({"--scene", "a.scene", "--scene", "b.scene"});
    EXPECT_FALSE(twice.ok);
    EXPECT_EQ(twice.exitCode, 2);
}

// --- --stills ---------------------------------------------------------------

namespace
{
// Removes a file when it goes out of scope, so a throw or a failed ASSERT in
// the test body cannot leave it behind.
struct ScopedFileRemover
{
    explicit ScopedFileRemover(std::filesystem::path p) : path(std::move(p)) {}
    ~ScopedFileRemover()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    ScopedFileRemover(const ScopedFileRemover&) = delete;
    ScopedFileRemover& operator=(const ScopedFileRemover&) = delete;

    std::filesystem::path path;
};
} // namespace

TEST(CliArgs, StillsReadsTheFileAndTurnsOnVisualTest)
{
    const auto path = std::filesystem::temp_directory_path()
                    / ("vestige_stills_" + Vestige::Testing::vestigeTestStamp() + ".txt");
    const ScopedFileRemover cleanup(path);
    {
        std::ofstream out(path);
        out << "rock_a 10 ~1.7 -4 -90 -15\n";
    }
    auto r = run({"--stills", path.string()});

    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.config.visualTestMode);
    ASSERT_EQ(r.config.stills.size(), 1u);
    EXPECT_EQ(r.config.stills.front().name, "rock_a");
    EXPECT_TRUE(r.config.stills.front().aboveGround);
}

TEST(CliArgs, StillsWithABadFileIsAnError)
{
    auto r = run({"--stills", "no/such/stills.txt"});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_FALSE(r.config.visualTestMode);
}

// --- --isolate-feature ------------------------------------------------------

TEST(CliArgs, IsolateFeatureAcceptsEveryListedName)
{
    for (const char* name : Vestige::EngineConfig::ISOLATE_FEATURE_NAMES)
    {
        auto r = run({std::string("--isolate-feature=") + name});
        EXPECT_TRUE(r.ok) << name;
        EXPECT_EQ(r.config.isolateFeature, name);
    }
}

TEST(CliArgs, IsolateFeatureWithEmptyNameIsAnError)
{
    // Same rule as --profile-log= (3D_E-0769).
    auto r = run({"--isolate-feature="});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 2);
}

TEST(CliArgs, IsolateFeatureWithUnknownNameIsAnError)
{
    auto r = run({"--isolate-feature=blom"});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 2);
}

TEST(CliArgs, NoVsyncFlagDisablesVsync)
{
    auto r = run({"--no-vsync"});
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.config.window.isVsyncEnabled);
}

// 3D_E-0704: a run could not ask for a window size, so a headless timing
// run was always 1280x720 whatever the saved settings said.
TEST(CliArgs, WindowSizeFlagSetsTheWindowSize)
{
    auto r = run({"--window-size=1920x1080"});
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.config.window.width, 1920);
    EXPECT_EQ(r.config.window.height, 1080);
    EXPECT_TRUE(r.config.window.isSizeFromCommandLine);

    EXPECT_FALSE(run({}).config.window.isSizeFromCommandLine);
}

TEST(CliArgs, WindowSizeFlagRefusesAMalformedOrAbsurdSize)
{
    for (const char* bad : {"--window-size=", "--window-size=1920", "--window-size=1920x",
                            "--window-size=x1080", "--window-size=0x1080",
                            "--window-size=1920x1080x2", "--window-size=-1920x1080",
                            "--window-size=1920 x 1080", "--window-size=99999x1080"})
    {
        auto r = run({bad});
        EXPECT_FALSE(r.ok) << bad;
        EXPECT_EQ(r.exitCode, 2) << bad;
    }
}

TEST(CliArgs, UnknownFlagFailsWithExit2)
{
    auto r = run({"--nope"});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 2);
}

TEST(CliArgs, HelpReturnsFalseWithExit0)
{
    auto r = run({"--help"});
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.exitCode, 0);
}

// C-196: a batch run never waits on the asset folder dialog.
TEST(CliArgs, BatchModesAreUnattended)
{
    EXPECT_FALSE(run({}).config.isUnattended());
    EXPECT_FALSE(run({"--play"}).config.isUnattended());
    EXPECT_TRUE(run({"--visual-test"}).config.isUnattended());
    EXPECT_TRUE(run({"--demo-flythrough"}).config.isUnattended());
    EXPECT_TRUE(run({"--bake-acoustics", "x.scene"}).config.isUnattended());
}
