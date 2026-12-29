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
/// Only `app`, `app.*` and `set-aside.txt` in the outer folder are touched, and
/// no link or junction in it is followed.
#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string_view>

namespace Vestige::Update
{

/// In the outer folder from setAside() until the install, or going back, is
/// finished. Only its presence counts.
inline constexpr const char* SET_ASIDE_MARKER_NAME = "set-aside.txt";

/// @brief The setup helper's exit codes. The installers' scripts read them, so
///        the numbers do not change.
enum class SetupExit
{
    Done = 0,
    Failed = 1,
    Running = 2,         ///< Vestige runs, or a file in `app` is held open.
    NotVestige = 3,      ///< `app` belongs to something else.
    FilesLeft = 10,      ///< removeInstall(): the user's files are in `app`.
    FilesNotCopied = 11  ///< removeInstall(): some are still in an old folder.
};

/// @brief Whether any process was started from a program inside @a folder.
///        Windows renames a folder whose program is running without an error,
///        so the rename cannot tell.
bool anyProcessRunsFrom(const std::filesystem::path& folder);

/// @brief What setAside() and goBack() need from the computer; tests replace it.
struct SetupHost
{
    std::function<bool(const std::filesystem::path&)> runsFrom = anyProcessRunsFrom;
    /// How long to retry a rename: a virus scanner holds new files open for a
    /// moment.
    std::chrono::milliseconds patience{5'000};
};

/// @brief Moves `app` out of the way, to `app.old`, and writes the marker.
///
/// When an earlier run was cut off (marker and `app.old` both there), `app` is
/// its half-made copy: that goes to `app.old-kept-<n>`, and `app.old` stays the
/// version to go back to. On any exit but Done, `app` is where it was and there
/// is no marker, so goBack() then changes nothing.
SetupExit setAside(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Undoes setAside() and what was copied since. Without the marker it
///        does nothing.
SetupExit goBack(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Copies the user's files into the new `app` and deletes the marker. The
///        old folders stay for UpdateCleanup, which also tries again what could
///        not be copied (Failed).
SetupExit carryBack(const std::filesystem::path& outer);

/// @brief After setAside(): leaves only the user's files and, with them, the
///        release manifest, by which a later install knows a changed shipped
///        file is the user's.
SetupExit removeInstall(const std::filesystem::path& outer);

/// @brief Runs `set-aside`, `go-back`, `carry` or `remove`. Failed, with nothing
///        touched, for another verb or an @a outer that is not absolute.
SetupExit runSetupVerb(std::string_view verb, const std::filesystem::path& outer,
                       const SetupHost& host = {});

}  // namespace Vestige::Update
