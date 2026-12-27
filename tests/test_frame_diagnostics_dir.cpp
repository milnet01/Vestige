// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_frame_diagnostics_dir.cpp
/// @brief Screenshot output folder: default choice and creation.
#include "renderer/frame_diagnostics.h"

#include <gtest/gtest.h>

#include <filesystem>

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
    const fs::path root = fs::temp_directory_path() / "vestige_c092_test";
    fs::remove_all(root);
    const fs::path nested = root / "a" / "b";
    EXPECT_TRUE(FrameDiagnostics::ensureOutputDir(nested.string()));
    EXPECT_TRUE(fs::is_directory(nested));
    fs::remove_all(root);
}
