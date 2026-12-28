// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_visual_test_runner.cpp
/// @brief VisualTestRunner's capture file names and run folders (no GL).

#include "testing/visual_test_runner.h"

#include "test_helpers.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace Vestige;

TEST(VisualTestRunner, CaptureNameShowsTheRotationInWholeDegrees)
{
    EXPECT_EQ(VisualTestRunner::captureBasename(0, "gate_exterior", 1, 45.0f),
              "01_gate_exterior_rot045");
    // lane-23 lead visual_test_runner.cpp:127: the angle was truncated before
    // multiplying, so 22.5-degree steps read 022 and 044 for 22.5 and 45.
    EXPECT_EQ(VisualTestRunner::captureBasename(2, "pond", 1, 22.5f), "03_pond_rot023");
    EXPECT_EQ(VisualTestRunner::captureBasename(2, "pond", 2, 22.5f), "03_pond_rot045");
}

// Two runs started in one second must not overwrite each other's captures.
TEST(VisualTestRunner, EachRunGetsItsOwnFolder)
{
    const Testing::ScopedTempDir temp("visual_test");
    const std::string base = (temp.path() / "runs").string();
    // Three starts take far less than two seconds, so two share a time stamp.
    std::string folders[3];
    for (std::string& folder : folders)
    {
        VisualTestRunner runner;
        runner.addViewpoint({"spot", glm::vec3(0.0f)});
        runner.start(base);
        EXPECT_TRUE(runner.isRunning());
        folder = runner.outputDir();
        EXPECT_TRUE(std::filesystem::is_directory(folder)) << folder;
    }
    EXPECT_NE(folders[0], folders[1]);
    EXPECT_NE(folders[1], folders[2]);
    EXPECT_NE(folders[0], folders[2]);
}

// A folder that cannot be made ended the engine with an uncaught filesystem
// error. The run ends without a picture, which the engine reports as a failure.
TEST(VisualTestRunner, AnUnusableFolderEndsTheRunWithoutThrowing)
{
    const Testing::ScopedTempDir temp("visual_test");
    const std::filesystem::path notAFolder = temp.path() / "file.txt";
    std::ofstream(notAFolder) << "x";

    VisualTestRunner runner;
    runner.addViewpoint({"spot", glm::vec3(0.0f)});
    EXPECT_NO_THROW(runner.start((notAFolder / "runs").string()));
    EXPECT_TRUE(runner.isComplete());
    EXPECT_TRUE(runner.outputDir().empty());
    EXPECT_TRUE(runner.isMissingPictures());
}
