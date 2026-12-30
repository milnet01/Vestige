// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_actions.cpp
/// @brief vestige-setup-actions.dll: what Windows Installer calls from inside the .msi
///        (3D_E-S0803, spec §4.4). packaging/windows/vestige.wxs names the functions.
///
/// The work is the setup helper's (setup_helper.cpp), which is in this file as a resource.
/// It needs its own process: only there is UTF-8 the 8-bit text, which its file names rely
/// on. This file starts it, and gives its message to Windows Installer, which shows it in
/// front, with the keyboard, where a window is wanted, and always writes it to its log. A
/// window of the helper's own opened behind the installer's.
///
/// Windows Installer loads it alone, so it must need no DLL but Windows' own.
#include "setup_actions_resource.h"
#include "update/setup_folders.h"
#include "update/setup_msi.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
  #define NOMINMAX
#endif
#include <windows.h>
#include <msi.h>
#include <msiquery.h>

#include <string>
#include <string_view>

using Vestige::Update::HelperTrouble;
using Vestige::Update::SetupExit;
using Vestige::Update::volumeOf;

namespace
{

/// What came of one verb.
struct Outcome
{
    SetupExit exit = SetupExit::Failed;
    std::wstring message;
};

/// Whether a verb is the first that changes anything, or comes after one that did.
enum class Turn
{
    First,
    Later
};

std::wstring wide(std::string_view utf8)
{
    const int size = static_cast<int>(utf8.size());
    std::wstring text(
        static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0)),
        L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, text.data(), static_cast<int>(text.size()));
    return text;
}

std::wstring property(MSIHANDLE session, const wchar_t* name)
{
    wchar_t none[] = L"";
    DWORD length = 0;
    if (::MsiGetPropertyW(session, name, none, &length) != ERROR_MORE_DATA)
    {
        return {};
    }
    std::wstring value(++length, L'\0');
    if (::MsiGetPropertyW(session, name, value.data(), &length) != ERROR_SUCCESS)
    {
        return {};
    }
    value.resize(length);
    return value;
}

/// Windows Installer shows an error or a note only where its user wants windows: not with
/// /quiet or /passive.
void tell(MSIHANDLE session, INSTALLMESSAGE kind, const std::wstring& text)
{
    const MSIHANDLE record = ::MsiCreateRecord(1);
    ::MsiRecordSetStringW(record, 0, L"[1]");
    ::MsiRecordSetStringW(record, 1, text.c_str());
    ::MsiProcessMessage(session, kind, record);
    ::MsiCloseHandle(record);
}

void tellError(MSIHANDLE session, const std::wstring& text)
{
    tell(session, INSTALLMESSAGE(INSTALLMESSAGE_ERROR | MB_OK | MB_ICONWARNING), text);
}

/// Not an error, which would make Windows Installer go back.
void tellNote(MSIHANDLE session, const std::wstring& text)
{
    tell(session, INSTALLMESSAGE(INSTALLMESSAGE_USER | MB_OK | MB_ICONINFORMATION), text);
}

HMODULE thisLibrary()
{
    HMODULE module = nullptr;
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                             | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&thisLibrary), &module);
    return module;
}

/// The helper as a file of its own, in the user's temporary folder; deleted at the end.
class HelperFile
{
public:
    HelperFile()
    {
        const HMODULE module = thisLibrary();
        const HRSRC found = ::FindResourceW(module, MAKEINTRESOURCEW(SETUP_HELPER_RESOURCE),
                                              MAKEINTRESOURCEW(10));  // RT_RCDATA, but wide
        const HGLOBAL loaded = found ? ::LoadResource(module, found) : nullptr;
        const void* bytes = loaded ? ::LockResource(loaded) : nullptr;
        wchar_t folder[MAX_PATH + 1] = {};
        if (!bytes || ::GetTempPathW(MAX_PATH + 1, folder) == 0)
        {
            return;
        }
        m_path = std::wstring(folder) + L"vestige-setup-" + std::to_wstring(::GetCurrentProcessId())
                 + L"-" + std::to_wstring(::GetTickCount64()) + L".exe";
        // CREATE_NEW: a file that somebody put there is not run.
        const HANDLE file = ::CreateFileW(m_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            m_path.clear();
            return;
        }
        DWORD written = 0;
        const DWORD size = ::SizeofResource(module, found);
        m_isWhole = ::WriteFile(file, bytes, size, &written, nullptr) && written == size;
        ::CloseHandle(file);
    }
    ~HelperFile()
    {
        // A virus scanner may hold a program that has just run.
        for (int tries = 0; !m_path.empty() && tries < 50 && !::DeleteFileW(m_path.c_str())
                            && ::GetLastError() != ERROR_FILE_NOT_FOUND; ++tries)
        {
            ::Sleep(100);
        }
    }
    HelperFile(const HelperFile&) = delete;
    HelperFile& operator=(const HelperFile&) = delete;

    bool isWhole() const { return m_isWhole; }
    const std::wstring& path() const { return m_path; }

private:
    std::wstring m_path;
    bool m_isWhole = false;
};

/// Runs the helper to its end. @a output gets all it writes. False when it did not start.
bool runToEnd(const std::wstring& program, std::wstring commandLine, std::string& output,
              DWORD& exitCode)
{
    SECURITY_ATTRIBUTES forChild = {sizeof(forChild), nullptr, TRUE};
    HANDLE readEnd = nullptr;
    HANDLE writeEnd = nullptr;
    if (!::CreatePipe(&readEnd, &writeEnd, &forChild, 0))
    {
        return false;
    }
    ::SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW start = {};
    start.cb = sizeof(start);
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = writeEnd;
    start.hStdError = writeEnd;
    PROCESS_INFORMATION process = {};
    const bool isStarted = ::CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr,
                                            TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process)
                           != FALSE;
    ::CloseHandle(writeEnd);
    if (isStarted)
    {
        char part[4096];
        DWORD length = 0;
        while (::ReadFile(readEnd, part, sizeof(part), &length, nullptr) && length > 0)
        {
            output.append(part, length);
        }
        ::WaitForSingleObject(process.hProcess, INFINITE);
        ::GetExitCodeProcess(process.hProcess, &exitCode);
        ::CloseHandle(process.hThread);
        ::CloseHandle(process.hProcess);
    }
    ::CloseHandle(readEnd);
    return isStarted;
}

Outcome runHelper(MSIHANDLE session, const std::wstring& verb, const std::wstring& outer, Turn turn)
{
    Outcome outcome;
    const HelperFile helper;
    std::string output;
    DWORD exitCode = 0;
    // The dot: the folder ends in a backslash, which would swallow the closing quote.
    if (outer.empty() || !helper.isWhole()
        || !runToEnd(helper.path(), L"\"" + helper.path() + L"\" " + verb + L" \"" + outer + L".\" --say",
                     output, exitCode))
    {
        outcome.message = Vestige::Update::helperTroubleMessage(HelperTrouble::NotStarted,
                                                                turn == Turn::First, outer);
        return outcome;
    }
    outcome.exit = static_cast<SetupExit>(exitCode);
    const std::size_t end = output.rfind('\0');
    if (end != std::string::npos)
    {
        outcome.message = wide(std::string_view(output).substr(end + 1));
        output.resize(end);
    }
    else if (outcome.exit != SetupExit::Done)
    {
        outcome.message = Vestige::Update::helperTroubleMessage(HelperTrouble::StoppedEarly,
                                                                turn == Turn::First, outer);
    }
    tell(session, INSTALLMESSAGE_INFO, L"Vestige's setup helper, " + verb + L": "
                                           + std::to_wstring(exitCode) + L"\n" + wide(output));
    return outcome;
}

/// For what runs once Windows Installer cannot stop any more, or already goes back.
UINT finish(MSIHANDLE session, const wchar_t* verb)
{
    const Outcome outcome =
        runHelper(session, verb, property(session, L"CustomActionData"), Turn::Later);
    if (outcome.exit != SetupExit::Done)
    {
        tellNote(session, outcome.message);
    }
    return ERROR_SUCCESS;
}

bool isThere(const std::wstring& folder)
{
    return ::GetFileAttributesW(folder.c_str()) != INVALID_FILE_ATTRIBUTES;
}

/// Whether @a folder is on a network, or on a drive that Windows shows to this user only: a
/// network drive, or one made by subst. Windows Installer's service, which has an account of
/// its own, cannot keep its copies there, and so neither upgrade nor uninstall.
bool isForThisUserOnly(const std::wstring& folder)
{
    const std::wstring volume = volumeOf(folder);
    if (volume.rfind(L"\\\\", 0) == 0)
    {
        return ::GetDriveTypeW(volume.c_str()) == DRIVE_REMOTE;
    }
    // "Global" has the drives that every account sees. Windows' own is always among them;
    // if not, this way of asking does not work here, and nothing is refused.
    const std::wstring everyones = L"\\\\?\\Global\\";
    wchar_t windows[MAX_PATH + 1] = {};
    return ::GetWindowsDirectoryW(windows, MAX_PATH + 1) != 0
           && isThere(everyones + volumeOf(windows)) && isThere(volume) && !isThere(everyones + volume);
}

/// No C++ exception may reach Windows Installer. Only a lack of memory would throw one.
template <typename Action>
UINT guarded(Action action)
{
    try
    {
        return action();
    }
    catch (...)
    {
        return ERROR_INSTALL_FAILURE;
    }
}

}  // namespace

// The names are exported as they are here, by setup_actions.def.

/// Whether the folder of the earlier install is on a drive that is not there now. Then the
/// property FOLDERAWAY is set, and nothing is asked of that folder.
extern "C" UINT __stdcall FindEarlierFolder(MSIHANDLE session)
{
    return guarded([session]() -> UINT
    {
        const std::wstring folder = property(session, L"EARLIERFOLDER");
        const bool isAway = !folder.empty() && !isThere(volumeOf(folder));
        ::MsiSetPropertyW(session, L"FOLDERAWAY", isAway ? L"1" : L"");
        return ERROR_SUCCESS;
    });
}

/// Before Windows Installer changes anything: whether this can go on.
extern "C" UINT __stdcall Rehearse(MSIHANDLE session)
{
    return guarded([session]() -> UINT
    {
        const bool isInstalled = !property(session, L"Installed").empty();
        const bool isAway = !property(session, L"FOLDERAWAY").empty();
        const std::wstring earlier = property(session, L"EARLIERFOLDER");
        const std::wstring outer = property(session, L"INSTALLFOLDER");
        if (isInstalled && isAway)
        {
            tellError(session, L"Vestige is installed on a drive that is not connected now:\n\n"
                                   + earlier
                                   + L"\n\nConnect it, and try again. Or remove Vestige and install"
                                     L" it in another folder. Your files on that drive stay.");
            return ERROR_INSTALL_FAILURE;
        }
        if (!isInstalled && (isAway || earlier.empty()) && isForThisUserOnly(outer))
        {
            tellError(session, L"Vestige cannot be installed on a network, or on a drive that only"
                               L" your account sees:\n\n"
                                   + outer
                                   + L"\n\nWindows could neither update nor remove it there. Choose a"
                                     L" folder on a drive of this computer. Nothing was changed.");
            return ERROR_INSTALL_FAILURE;
        }
        const Outcome outcome = runHelper(session, L"rehearse", outer, Turn::First);
        if (outcome.exit != SetupExit::Done)
        {
            tellError(session, outcome.message);
            return ERROR_INSTALL_FAILURE;
        }
        return ERROR_SUCCESS;
    });
}

extern "C" UINT __stdcall SetAside(MSIHANDLE session)
{
    return guarded([session]() -> UINT
    {
        const Outcome outcome =
            runHelper(session, L"set-aside", property(session, L"CustomActionData"), Turn::First);
        if (outcome.exit != SetupExit::Done)
        {
            tellError(session, outcome.message);
            return ERROR_INSTALL_FAILURE;
        }
        return ERROR_SUCCESS;
    });
}

extern "C" UINT __stdcall GoBack(MSIHANDLE session)
{
    return guarded([session] { return finish(session, L"go-back"); });
}

extern "C" UINT __stdcall Carry(MSIHANDLE session)
{
    return guarded([session] { return finish(session, L"carry"); });
}

extern "C" UINT __stdcall Remove(MSIHANDLE session)
{
    return guarded([session] { return finish(session, L"remove"); });
}

/// After an upgrade or uninstall that did not find the earlier install's drive.
extern "C" UINT __stdcall TellFolderLeft(MSIHANDLE session)
{
    return guarded([session]() -> UINT
    {
        tellNote(session, L"The folder of Vestige is on a drive that is not connected now. It was"
                          L" left as it is, with any files of yours in it:\n\n"
                              + property(session, L"CustomActionData"));
        return ERROR_SUCCESS;
    });
}
