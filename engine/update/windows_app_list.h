// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file windows_app_list.h
/// @brief Vestige's entry in Windows' list of apps, which the setup .exe makes
///        (3D_E-S0803, spec §4.5).
#pragma once

#include <filesystem>
#include <string>

namespace Vestige::Update
{

/// The `AppId` of packaging/windows/vestige.iss. Every released setup .exe finds
/// earlier installs by it, so it never changes.
inline constexpr const char* SETUP_APP_ID = "{F85A0794-4979-4402-8556-F80B699EBCCB}";

/// @brief The key of that entry below HKEY_CURRENT_USER, as Inno Setup names it.
std::string setupAppListKey();

/// @brief Writes @a version as the one Windows' list of apps shows, for an update
///        swaps the folder without telling Windows. Does nothing unless the entry
///        was made for the folder above @a installDir, so that another copy of
///        Vestige changes nothing; nothing on other systems.
/// @param key Below HKEY_CURRENT_USER; a test passes its own.
void showVersionInAppList(const std::filesystem::path& installDir, const std::string& version,
                          const std::string& key = setupAppListKey());

}  // namespace Vestige::Update
