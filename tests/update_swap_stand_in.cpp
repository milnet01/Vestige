// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_swap_stand_in.cpp
/// @brief A harmless vestige.exe for scripts/wintest_update_swap.sh.
/// 
/// Reads `stand-in.txt` beside itself, "<role> <milliseconds> <exit code>
/// [<an option it does not know>]", and adds its role to `started.txt` in the folder above, and to `arguments.txt`
/// there "<role>|<working folder>|<each argument>...". It first puts
/// back what a failed update left, as main.cpp does. One that is told to run for ten seconds or more runs the clean-up, from three seconds in, as
/// the engine does. Given
/// the option it does not know, it exits with 2 at once, as the engine does.
/// 
/// Two arguments, for the installers' tests, write nothing: `--help` exits 0 at
/// once, `--stay <milliseconds>` exits 0 after that long.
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
    const std::string option = argc > 1 ? argv[1] : "";
    if (option == "--help")
    {
        return 0;
    }
    if (option == "--stay" && argc > 2)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(argv[2])));
        return 0;
    }

    const std::filesystem::path folder = Vestige::executableDir();
    std::string role;
    int milliseconds = 0;
    int exitCode = 0;
    std::string unknownOption;
    std::ifstream(folder / "stand-in.txt") >> role >> milliseconds >> exitCode >> unknownOption;
    if (role.empty())
    {
        return 1;
    }
    std::ofstream(folder.parent_path() / "started.txt", std::ios::app) << role << '\n';
    std::string started = role + '|' + std::filesystem::current_path().string();
    bool isRefused = false;
    for (int i = 1; i < argc; ++i)
    {
        started += std::string("|") + argv[i];
        isRefused = isRefused || argv[i] == unknownOption;
    }
    std::ofstream(folder.parent_path() / "arguments.txt", std::ios::app) << started << '\n';
    if (isRefused)
    {
        return 2;
    }

    Vestige::Update::putBackAtStart(Vestige::Update::InstallKind::WindowsZip, folder);
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    std::unique_ptr<Vestige::Update::UpdateCleanup> cleanup;
    if (milliseconds >= 10'000)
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
