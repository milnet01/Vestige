// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_swap_stand_in.cpp
/// @brief A harmless vestige.exe for scripts/wintest_update_swap.sh.
/// 
/// Reads `stand-in.txt` beside itself, "<role> <milliseconds> <exit code>", and
/// adds its role to `started.txt` in the folder above, and to `arguments.txt`
/// there "<role>|<working folder>|<each argument>...". The role "new" runs the
/// clean-up a new version runs, from three seconds in, as the engine does.
#include "update/update_cleanup.h"
#include "utils/asset_locator.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

int main(int argc, char** argv)
{
    const std::filesystem::path folder = Vestige::executableDir();
    std::string role;
    int milliseconds = 0;
    int exitCode = 0;
    std::ifstream(folder / "stand-in.txt") >> role >> milliseconds >> exitCode;
    if (role.empty())
    {
        return 1;
    }
    std::ofstream(folder.parent_path() / "started.txt", std::ios::app) << role << '\n';
    std::string started = role + '|' + std::filesystem::current_path().string();
    for (int i = 1; i < argc; ++i)
    {
        started += std::string("|") + argv[i];
    }
    std::ofstream(folder.parent_path() / "arguments.txt", std::ios::app) << started << '\n';

    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    std::unique_ptr<Vestige::Update::UpdateCleanup> cleanup;
    if (role == "new")
    {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        cleanup = std::make_unique<Vestige::Update::UpdateCleanup>(
            Vestige::Update::InstallKind::WindowsZip, folder, std::filesystem::path());
    }
    std::this_thread::sleep_until(end);
    if (exitCode != 0)
    {
        std::_Exit(exitCode);  // a crash: nothing is stopped or finished first
    }
    return 0;
}
