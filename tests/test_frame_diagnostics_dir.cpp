// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_frame_diagnostics_dir.cpp
/// @brief Screenshot output folder, and a picture the disk has no room for.
#include "renderer/frame_diagnostics.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace Vestige;
namespace fs = std::filesystem;

TEST(FrameDiagnosticsDirTest, DefaultDirWithoutHomeIsNotHardcodedTmp_C092)
{
    const std::string dir = FrameDiagnostics::defaultOutputDir(nullptr);
    // Through a child: on Windows the temp path itself ends in a separator.
    EXPECT_EQ(fs::path(dir).parent_path(), (fs::temp_directory_path() / "x").parent_path());
    EXPECT_EQ(FrameDiagnostics::defaultOutputDir("/home/x"), "/home/x/Pictures/Screenshots");
}

TEST(FrameDiagnosticsDirTest, EnsureOutputDirCreatesMissingFolders_C092)
{
    const Testing::ScopedTempDir root("c092");
    const fs::path nested = root.path() / "a" / "b";
    EXPECT_TRUE(FrameDiagnostics::ensureOutputDir(nested.string()));
    EXPECT_TRUE(fs::is_directory(nested));
}

#ifndef _WIN32
// A picture cut off by a full disk was reported as saved.
TEST(FrameDiagnosticsDirTest, APictureThatDoesNotFitOnTheDiskIsNotSaved)
{
    const Testing::ScopedTempDir root("full_disk");
    const std::string path = (root.path() / "picture.png").string();
    const std::vector<unsigned char> pixels(8 * 8 * 3, 90);
    ASSERT_TRUE(FrameDiagnostics::writeRgbPng(path, 8, 8, pixels));
    EXPECT_GT(fs::file_size(path), 16u);

    bool saved = true;
    {
        const Testing::ScopedFileSizeLimit fullDisk(16);
        saved = FrameDiagnostics::writeRgbPng(path, 8, 8, pixels);
    }
    EXPECT_FALSE(saved);
    EXPECT_FALSE(fs::exists(path)) << "a cut-off picture was left behind";
}
#endif
