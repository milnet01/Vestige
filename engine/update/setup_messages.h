// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_messages.h
/// @brief What the setup helper tells the user when it did not simply succeed.
#pragma once

#include "update/setup_folders.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace Vestige::Update
{

/// Of the text without the names of folders in it. The wizard's box for it has room for
/// this and a long name (ErrorDlg in scripts/msi_wizard_layout.py).
constexpr std::size_t LONGEST_SETUP_MESSAGE = 330;

/// @brief The text for @a result of @a verb, in UTF-8. It says only what holds for
///        every way to that result, and names what is in the way as the computer is now.
std::string setupMessage(SetupExit result, std::string_view verb,
                         const std::filesystem::path& outer, const SetupHost& host = {});

}  // namespace Vestige::Update
