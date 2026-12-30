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
#include "update/setup_messages.h"
#include "utils/config_path.h"

#include <cstdlib>
#include <cwchar>
#include <filesystem>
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

std::wstring wide(const std::string& utf8)
{
    const int size = static_cast<int>(utf8.size());
    std::wstring text(
        static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0)),
        L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, text.data(), static_cast<int>(text.size()));
    return text;
}

/// Moves this thread's message box to the top of the screen, once it is open. Windows
/// Installer starts this program from a service. Windows then opens the box behind the
/// installer's own window, in the middle of the screen, and refuses to put it in front.
void CALLBACK moveMessageUp(HWND, UINT, UINT_PTR timer, DWORD)
{
    ::KillTimer(nullptr, timer);
    ::EnumThreadWindows(
        ::GetCurrentThreadId(),
        [](HWND window, LPARAM) -> BOOL
        {
            RECT box = {};
            MONITORINFO screen = {};
            screen.cbSize = sizeof(screen);
            if (::IsWindowVisible(window) && ::GetWindowRect(window, &box)
                && ::GetMonitorInfoW(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                                     &screen))
            {
                ::SetWindowPos(window, nullptr, box.left, screen.rcWork.top, 0, 0,
                               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return TRUE;
        },
        0);
}

/// Runs the verb once no other helper runs, for two installers may be at work.
SetupExit runAlone(const std::string& verb, const std::filesystem::path& outer)
{
    constexpr DWORD FIVE_MINUTES = 300'000;  // copying a large library takes a while
    const HANDLE turn = ::CreateMutexW(nullptr, FALSE, L"Local\\VestigeSetupHelper");
    const bool isOurs = !turn || ::WaitForSingleObject(turn, FIVE_MINUTES) != WAIT_TIMEOUT;
    Vestige::Update::SetupHost host;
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
    const SetupExit result = runAlone(verb, std::filesystem::path(arguments[2]));
    Vestige::Logger::info("Setup: " + verb + " ended with "
                          + std::to_string(static_cast<int>(result)));
    if (result != SetupExit::Done && !isQuiet)
    {
        const UINT icon = result == SetupExit::FilesLeft ? MB_ICONINFORMATION : MB_ICONWARNING;
        const std::string text = Vestige::Update::setupMessage(
            result, verb, std::filesystem::path(arguments[2]).lexically_normal());
        ::SetTimer(nullptr, 0, 100, moveMessageUp);
        ::MessageBoxW(nullptr, wide(text).c_str(), L"Vestige", MB_OK | MB_SETFOREGROUND | icon);
    }
    return static_cast<int>(result);
}
