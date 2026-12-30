// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_session.h
/// @brief Which installer is at work beside an install (3D_E-S0803, spec §4.2).
///
/// An installer runs the setup helper several times and copies files between
/// those runs. So the mark (update_folders.h) names the installer, and while
/// that program runs no other installer, and no Vestige, touches the folders.
#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace Vestige::Update
{

/// @brief The program that started this one, as `<process id> <file name>`. Empty
///        when that cannot be told. Not its path: Windows Installer's service does
///        not let a normal account ask for it.
std::string callingProgram();

/// @brief The program that started the one that started this one, in the same way.
std::string callerOfCallingProgram();

/// @brief Whether @a program, as callingProgram() names it, still runs.
bool isStillRunning(const std::string& program);

/// @brief Whether an installer other than @a caller set `app` in @a outer aside
///        and still runs.
bool isAnotherSetupAtWork(const std::filesystem::path& outer, const std::string& caller,
                          const std::function<bool(const std::string&)>& isRunning = isStillRunning);

}  // namespace Vestige::Update
