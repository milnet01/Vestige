// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_msi.h
/// @brief What app/setup_actions.cpp, the .msi's side of the setup, decides without
///        Windows (3D_E-S0803, spec §4.4).
#pragma once

#include <string>
#include <string_view>

namespace Vestige::Update
{

/// @brief How the setup helper came to no end of its own.
enum class HelperTrouble
{
    NotStarted,
    StoppedEarly
};

/// @brief The text for it. "Nothing was changed" stands in it only for a helper that never
///        started and was the first to change anything (@a isFirst). Else it names @a outer.
std::wstring helperTroubleMessage(HelperTrouble trouble, bool isFirst, const std::wstring& outer);

/// @brief The part of a Windows path that is a drive or a shared folder, with a backslash at
///        its end: `C:\`, `\\server\share\`. Empty when there is none.
std::wstring volumeOf(std::wstring_view folder);

}  // namespace Vestige::Update
