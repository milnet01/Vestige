// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_messages.h
/// @brief What the setup helper tells the user when it did not simply succeed.
#pragma once

#include "update/setup_folders.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace Vestige::Update
{

/// @brief The text for @a result of @a verb, in UTF-8. It says only what holds for
///        every way to that result, and names what is in the way as the disk is now.
std::string setupMessage(SetupExit result, std::string_view verb,
                         const std::filesystem::path& outer);

}  // namespace Vestige::Update
