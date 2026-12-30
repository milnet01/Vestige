// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_session.cpp
/// @brief Telling whether the installer that made the mark still runs.
#include "update/setup_session.h"

#include "update/update_folders.h"

#include <map>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <tlhelp32.h>
#else
  #include <fstream>
  #include <unistd.h>
#endif

namespace Vestige::Update
{

namespace
{

#ifdef _WIN32
struct Process
{
    DWORD parent = 0;
    std::string label;  ///< `<process id> <file name>`
};

std::map<DWORD, Process> allProcesses()
{
    std::map<DWORD, Process> processes;
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return processes;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = ::Process32FirstW(snapshot, &entry); more;
         more = ::Process32NextW(snapshot, &entry))
    {
        std::string label = std::to_string(entry.th32ProcessID) + ' ';
        for (const wchar_t* letter = entry.szExeFile; *letter != L'\0'; ++letter)
        {
            label += *letter < 128 ? static_cast<char>(*letter) : '?';
        }
        processes[entry.th32ProcessID] = {entry.th32ParentProcessID, label};
    }
    ::CloseHandle(snapshot);
    return processes;
}

/// The program that started this one, for 1; the one that started that, for 2.
std::string programAbove(int steps)
{
    const std::map<DWORD, Process> processes = allProcesses();
    auto process = processes.find(::GetCurrentProcessId());
    for (; steps > 0 && process != processes.end(); --steps)
    {
        process = processes.find(process->second.parent);
    }
    return process == processes.end() ? std::string() : process->second.label;
}
#else
std::string labelOf(const std::string& processId)
{
    std::ifstream in("/proc/" + processId + "/comm");
    std::string name;
    return std::getline(in, name) ? processId + ' ' + name : std::string();
}

std::string parentOf(const std::string& processId)
{
    std::ifstream in("/proc/" + processId + "/status");
    for (std::string word; in >> word;)
    {
        if (word == "PPid:" && in >> word)
        {
            return word;
        }
    }
    return {};
}
#endif

}  // namespace

std::string callingProgram()
{
#ifdef _WIN32
    return programAbove(1);
#else
    return labelOf(std::to_string(::getppid()));
#endif
}

std::string callerOfCallingProgram()
{
#ifdef _WIN32
    return programAbove(2);
#else
    return labelOf(parentOf(std::to_string(::getppid())));
#endif
}

bool isStillRunning(const std::string& program)
{
    const std::string processId = program.substr(0, program.find(' '));
    if (processId.empty() || processId.size() > 10
        || processId.find_first_not_of("0123456789") != std::string::npos)
    {
        return false;
    }
#ifdef _WIN32
    const std::map<DWORD, Process> processes = allProcesses();
    const auto found = processes.find(static_cast<DWORD>(std::stoull(processId)));
    return found != processes.end() && found->second.label == program;
#else
    return labelOf(processId) == program;
#endif
}

bool isAnotherSetupAtWork(const std::filesystem::path& outer, const std::string& caller,
                          const std::function<bool(const std::string&)>& isRunning)
{
    const std::string installer = readInstallerInMark(outer);
    return !installer.empty() && installer != caller && isRunning(installer);
}

}  // namespace Vestige::Update
