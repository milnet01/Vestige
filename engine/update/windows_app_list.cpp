// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file windows_app_list.cpp
/// @brief Correcting the version in Windows' list of apps.
#include "update/windows_app_list.h"

#ifdef _WIN32
#include "core/logger.h"
#include "update/update_folders.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <system_error>
#endif

namespace Vestige::Update
{

std::string setupAppListKey()
{
    return std::string("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\") + SETUP_APP_ID
           + "_is1";
}

#ifdef _WIN32
namespace
{

/// The text value @a name; empty when there is none.
std::wstring readText(HKEY key, const wchar_t* name)
{
    DWORD bytes = 0;
    if (::RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS)
    {
        return {};
    }
    std::wstring text(bytes / sizeof(wchar_t), L'\0');
    if (::RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, text.data(), &bytes)
        != ERROR_SUCCESS)
    {
        return {};
    }
    text.resize(bytes / sizeof(wchar_t));
    while (!text.empty() && text.back() == L'\0')
    {
        text.pop_back();
    }
    return text;
}

}  // namespace

void showVersionInAppList(const std::filesystem::path& installDir, const std::string& version,
                          const std::string& key)
{
    if (version.empty() || !isInstallersFolder(installDir))
    {
        return;
    }
    HKEY entry = nullptr;
    // The key and the version are plain ASCII.
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, std::wstring(key.begin(), key.end()).c_str(), 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, &entry)
        != ERROR_SUCCESS)
    {
        return;
    }
    const std::wstring wanted(version.begin(), version.end());
    std::error_code ec;
    // Asks the disk, for the entry ends in a backslash and may differ in case.
    if (std::filesystem::equivalent(readText(entry, L"InstallLocation"), installDir.parent_path(), ec)
        && !ec && readText(entry, L"DisplayVersion") != wanted)
    {
        const LSTATUS result = ::RegSetValueExW(
            entry, L"DisplayVersion", 0, REG_SZ, reinterpret_cast<const BYTE*>(wanted.c_str()),
            static_cast<DWORD>((wanted.size() + 1) * sizeof(wchar_t)));
        if (result != ERROR_SUCCESS)
        {
            Logger::warning("Windows' list of apps keeps showing another version of Vestige: "
                            + std::system_category().message(static_cast<int>(result)));
        }
    }
    ::RegCloseKey(entry);
}
#else
void showVersionInAppList(const std::filesystem::path&, const std::string&, const std::string&) {}
#endif

}  // namespace Vestige::Update
