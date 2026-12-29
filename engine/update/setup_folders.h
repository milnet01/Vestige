// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_folders.h
/// @brief What the Windows installers do with the user's files (3D_E-S0803,
///        spec §4.2). `app/setup_helper.cpp` is the program around it.
///
/// Both installers put Vestige in `<outer>/app`. An install, upgrade or repair
/// is: setAside(), copy the new files, then carryBack(), or goBack() when it
/// failed. An uninstall is: setAside(), then removeInstall(). Works on plain
/// folders, so it runs and is tested on every platform.
///
/// Only `app`, `app.*` and `vestige-setup.txt` in the outer folder are touched, no
/// link or junction in it is followed, and a folder that is not Vestige's
/// (update_folders.h) is left alone whatever its name.
///
/// The power can go at any moment. Each function changes the disk in steps after
/// any of which every file of the user is still in one of those folders, and any
/// of the functions may run next.
#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>

namespace Vestige::Update
{

/// @brief The setup helper's exit codes. The installers' scripts read them, so
///        the numbers do not change.
enum class SetupExit
{
    Done = 0,
    Failed = 1,          ///< Also when what runs cannot be told, or a version could not be deleted.
    Running = 2,         ///< Vestige runs or is updating, or a file in `app` is held open.
    NotVestige = 3,      ///< `app`, or a folder named like an old one, is not Vestige's.
    FilesLeft = 10,      ///< removeInstall(): the user's files are in `app`.
    FilesNotCopied = 11  ///< removeInstall(): some are still in an old folder.
};

/// @brief Whether any process was started from a program inside @a folder, which
///        may have been renamed since. Empty when that cannot be told. Windows
///        renames a folder whose program is running without an error, so the
///        rename cannot tell.
std::optional<bool> anyProcessRunsFrom(const std::filesystem::path& folder);

/// @brief What these functions need from the computer; tests replace it.
struct SetupHost
{
    std::function<std::optional<bool>(const std::filesystem::path&)> runsFrom = anyProcessRunsFrom;
    /// How long to retry a rename: a virus scanner holds new files open for a
    /// moment.
    std::chrono::milliseconds patience{5'000};
    /// Called before each change to the disk. A test throws here, as if the
    /// power went.
    std::function<void()> beforeChange = [] {};
};

/// @brief Moves `app` out of the way, to `app.old`, and writes the mark.
///
/// A half-made `app`, left by an install that was cut off, goes to
/// `app.old-kept-<n>` instead, and `app.old` stays the version to go back to.
/// On any exit but Done, `app` is where it was and there is no mark, so goBack()
/// then changes nothing.
SetupExit setAside(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Undoes setAside() and what was copied since. An `app` that holds a
///        file of the user's is kept as `app.old-kept-<n>`, never deleted. Does
///        nothing without the mark, or when the disk does not match it.
SetupExit goBack(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Copies the user's files into the new `app` and deletes the mark. The
///        old folders stay for UpdateCleanup, which also tries again what could
///        not be copied (Failed).
SetupExit carryBack(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief After setAside(): leaves only the user's files and, with them, the
///        release manifest, by which a later install knows a changed shipped
///        file is the user's.
SetupExit removeInstall(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Runs `set-aside`, `go-back`, `carry` or `remove`. Failed, with nothing
///        touched, for another verb, and for an @a outer that is not absolute or holds a
///        quotation mark, which means the caller quoted it wrongly.
SetupExit runSetupVerb(std::string_view verb, const std::filesystem::path& outer,
                       const SetupHost& host = {});

}  // namespace Vestige::Update
