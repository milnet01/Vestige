// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_helper.cpp
/// @brief vestige-setup-helper.exe: what the Windows installers run for the
///        user's files (3D_E-S0803, spec §4.2).
///
/// `vestige-setup-helper.exe <verb> <outer folder> [--quiet]`. The verbs and
/// exit codes are in update/setup_folders.h. The installers unpack it alone into
/// a temporary folder, so it must need no DLL but Windows' own: do not link it
/// against vestige_engine or anything built with the shared C++ runtime.
#include "core/logger.h"
#include "update/setup_folders.h"
#include "update/update_folders.h"
#include "utils/config_path.h"

#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>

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

/// The first old folder still in @a outer: a version that could not be deleted.
std::wstring leftFolder(const std::filesystem::path& outer)
{
    const std::filesystem::path app = outer / "app";
    std::vector<std::filesystem::path> folders = Vestige::Update::previousInstalls(app);
    const auto done = Vestige::Update::numberedFolders(Vestige::Update::withSuffix(app, ".old-done-"));
    folders.insert(folders.end(), done.begin(), done.end());
    return folders.empty() ? std::wstring() : folders.front().wstring();
}

std::wstring messageFor(SetupExit result, const std::string& verb, const std::wstring& folder)
{
    switch (result)
    {
    case SetupExit::Running:
        return L"Vestige is running or updating, or another program has one of its files"
               L" open.\n\nClose it and try again in a few minutes. Nothing was changed.";
    case SetupExit::NotVestige:
        return L"This folder holds a folder named app or app.old that is not Vestige's:\n\n" + folder
               + L"\n\nChoose another folder. Nothing was changed.";
    case SetupExit::FilesLeft:
        return L"Vestige was removed. The files you made or changed are still in:\n\n" + folder
               + L"\\app";
    case SetupExit::FilesNotCopied:
        return L"Vestige was removed, but some of your files could not be copied. All your files"
               L" are in the folders whose names begin with app, in:\n\n"
               + folder;
    case SetupExit::Done:
    case SetupExit::Failed:
        break;
    }
    if (verb == "carry")
    {
        return L"Vestige was installed, but some of your files could not be copied into it."
               L" Vestige tries again each time it starts. Until then they are in the folders"
               L" whose names begin with app.old, in:\n\n"
               + folder;
    }
    if (const std::wstring left = verb == "remove" ? leftFolder(folder) : L""; !left.empty())
    {
        return L"Vestige was removed, but this folder of it could not be deleted, because"
               L" another program has a file in it open:\n\n" + left
               + L"\n\nYour own files, if there are any, are in the folder app beside it.";
    }
    return L"Vestige's setup could not work in this folder:\n\n" + folder
           + L"\n\nIf it was cut off, run it again.";
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    const int count = __argc;
    wchar_t** const arguments = __wargv;
    // A quotation mark means the caller's quoting went wrong and may have taken
    // --quiet with it. Nobody may be there to close a message box.
    const bool isMisquoted = count > 2 && std::wcschr(arguments[2], L'"') != nullptr;
    const bool isQuiet =
        isMisquoted || (count > 1 && std::wcscmp(arguments[count - 1], L"--quiet") == 0);
    if (isMisquoted || count != (isQuiet ? 4 : 3))
    {
        if (!isQuiet)
        {
            ::MessageBoxW(nullptr, L"Vestige's installers run this program. It is not for use by hand.",
                          L"Vestige", MB_OK | MB_ICONINFORMATION);
        }
        return static_cast<int>(SetupExit::Failed);
    }

    const std::string verb = asciiVerb(arguments[1]);
    // It names each file of the user's that got another place.
    Vestige::Logger::openLogFile(
        Vestige::ConfigPath::getLogDir(Vestige::ConfigPath::getConfigDir()));
    const SetupExit result =
        Vestige::Update::runSetupVerb(verb, std::filesystem::path(arguments[2]));
    Vestige::Logger::info("Setup: " + verb + " ended with "
                          + std::to_string(static_cast<int>(result)));
    if (result != SetupExit::Done && !isQuiet)
    {
        const UINT icon = result == SetupExit::FilesLeft ? MB_ICONINFORMATION : MB_ICONWARNING;
        ::MessageBoxW(nullptr, messageFor(result, verb, arguments[2]).c_str(), L"Vestige",
                      MB_OK | MB_SETFOREGROUND | icon);
    }
    return static_cast<int>(result);
}
