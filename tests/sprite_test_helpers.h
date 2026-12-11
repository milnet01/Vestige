// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file sprite_test_helpers.h
/// @brief Shared sprite-test scratch-dir helper.
#pragma once

#include "test_helpers.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace Vestige::Testing
{

/// @brief Writes @p content to
///        `<temp>/vestige_<area>_<pid>_<test-name>/<fileName>` and returns
///        the path. Every directory made here is removed when the test
///        binary exits; the path a test reads must outlive the call, so a
///        scope guard cannot own it.
inline std::string writeAtlasJsonScratch(const std::string& area,
                                         const std::string& fileName,
                                         const std::string& content)
{
    struct DirsRemovedAtExit
    {
        std::vector<std::filesystem::path> dirs;
        ~DirsRemovedAtExit()
        {
            std::error_code ec;
            for (const auto& dir : dirs)
            {
                std::filesystem::remove_all(dir, ec);
            }
        }
    };
    static DirsRemovedAtExit made;

    const auto dir = std::filesystem::temp_directory_path()
                   / ("vestige_" + area + "_" + vestigeTestStamp());
    std::filesystem::create_directories(dir);
    if (std::find(made.dirs.begin(), made.dirs.end(), dir) == made.dirs.end())
    {
        made.dirs.push_back(dir);
    }
    const auto path = dir / fileName;
    std::ofstream out(path);
    out << content;
    return path.string();
}

}  // namespace Vestige::Testing
