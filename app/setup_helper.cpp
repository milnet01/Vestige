// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_helper.cpp
/// @brief vestige-setup-helper.exe: what the Windows installers run for the
///        user's files (3D_E-S0803, spec §4.2).
///
/// `vestige-setup-helper.exe <verb> <outer folder> --quiet`, or with `--say` in its place:
/// then its output ends with a zero byte and, in UTF-8, what to tell the user, when it did
/// not simply succeed. It never opens a window. The verbs and exit codes are in update/setup_folders.h.
/// The installers run it alone from a temporary folder, so it must need no DLL but Windows'
/// own: do not link it against vestige_engine or anything built with the shared C++ runtime.
#include "core/logger.h"
#include "update/setup_folders.h"
#include "update/setup_messages.h"
#include "utils/config_path.h"

#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <iostream>
#include <string>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
  #define NOMINMAX
#endif
#include <windows.h>

using Vestige::Update::SetupExit;

namespace
{

/// The verbs are plain ASCII. Anything else becomes a verb nobody knows.
std::string asciiVerb(const wchar_t* text)
{
    std::string verb;
    for (; *text != L'\0'; ++text)
    {
        verb += *text < 128 ? static_cast<char>(*text) : '?';
    }
    return verb;
}

/// Hands @a text to the program that reads this one's output. The log's lines come there
/// too, so a zero byte tells where the text begins.
void say(const std::string& text)
{
    std::cout << '\0' << text << std::flush;
}

/// Runs the verb once no other helper runs, for two installers may be at work.
SetupExit runAlone(const std::string& verb, const std::filesystem::path& outer,
                   Vestige::Update::SetupHost host)
{
    constexpr DWORD FIVE_MINUTES = 300'000;  // copying a large library takes a while
    const HANDLE turn = ::CreateMutexW(nullptr, FALSE, L"Local\\VestigeSetupHelper");
    const bool isOurs = !turn || ::WaitForSingleObject(turn, FIVE_MINUTES) != WAIT_TIMEOUT;
    host.hasTurn = [isOurs] { return isOurs; };
    const SetupExit result = Vestige::Update::runSetupVerb(verb, outer, host);
    if (turn && isOurs)
    {
        ::ReleaseMutex(turn);
    }
    if (turn)
    {
        ::CloseHandle(turn);
    }
    return result;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    const int count = __argc;
    wchar_t** const arguments = __wargv;
    if (count != 4)
    {
        return static_cast<int>(SetupExit::Failed);
    }
    const std::string verb = asciiVerb(arguments[1]);
    const std::filesystem::path outer = arguments[2];
    const bool isForMsi = std::wcscmp(arguments[3], L"--say") == 0;

    // It names each file of the user's that got another place.
    const std::string logs =
        Vestige::ConfigPath::getLogDir(Vestige::ConfigPath::getConfigDir());
    Vestige::Logger::openLogFile(logs);
    Vestige::Update::SetupHost host;
    if (isForMsi)
    {
        // setup_actions.cpp starts this program, in a process of Windows Installer that may
        // end between two verbs. The service above that one stays.
        host.installer = Vestige::Update::callerOfCallingProgram;
    }
    const SetupExit result = runAlone(verb, outer, host);
    Vestige::Logger::info("Setup: " + verb + " ended with "
                          + std::to_string(static_cast<int>(result)));
    if (isForMsi && result != SetupExit::Done)
    {
        say(Vestige::Update::setupMessage(result, verb, outer.lexically_normal(), host)
            + (result == SetupExit::Failed ? "\n\nThe log is in:\n\n" + logs : ""));
    }
    return static_cast<int>(result);
}
