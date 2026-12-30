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
/// While another installer the mark names still runs, each function changes nothing:
/// rehearse(), setAside() and goBack() are Running then, the other two Failed.
///
/// The power can go at any moment. Each function changes the disk in steps after
/// any of which every file of the user is still in one of those folders, and any
/// of the functions may run next.
#pragma once

#include "update/setup_session.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Vestige::Update
{

/// @brief The setup helper's exit codes. The installers' scripts read them, so
///        the numbers do not change.
enum class SetupExit
{
    Done = 0,
    Failed = 1,           ///< It was not finished, or what runs cannot be told.
    Running = 2,          ///< Vestige runs or is updating, another installer is at work, or
                          ///< a file in `app` is held open. setAside() then changed nothing.
    NotVestige = 3,       ///< whatIsNotVestiges() names something. It was not touched.
    SystemFolder = 4,     ///< rehearse(): a first install into a folder of the system.
    FilesLeft = 10,       ///< removeInstall(): the user's files are in `app`.
    FilesNotCopied = 11,  ///< removeInstall(), carryBack(): some are still in an old folder.
    FolderLeft = 12,      ///< removeInstall(), goBack(): all is done, but something of
                          ///< Vestige's could not be deleted.
    NotPutBack = 13       ///< rehearse(): the install is not where it was. No file is lost.
};

/// @brief Whether any process was started from a program inside @a folder, which
///        may have been renamed since. Empty when that cannot be told. Windows
///        renames a folder whose program is running without an error, so the
///        rename cannot tell.
std::optional<bool> anyProcessRunsFrom(const std::filesystem::path& folder);

/// @brief The folders of Windows itself and of programs for all users. Vestige saves files
///        in its own folder, and in one of these it could not. Empty on other platforms.
std::vector<std::filesystem::path> foldersOfTheSystem();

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
    /// The installer that runs this verb, as the mark names it.
    std::function<std::string()> installer = callingProgram;
    /// Whether an installer the mark names still runs.
    std::function<bool(const std::string&)> isRunning = isStillRunning;
    std::function<std::vector<std::filesystem::path>()> systemFolders = foldersOfTheSystem;
    /// False when another helper kept working for too long. runSetupVerb() then does
    /// nothing: Failed for `remove` and `carry`, else Running.
    std::function<bool()> hasTurn = [] { return true; };
};

/// @brief What in @a outer has a name setup needs and is not proven to be Vestige's
///        (update_folders.h): `vestige-setup.txt`, `app` or a folder named like an old
///        one. Empty when there is nothing of the kind.
std::optional<std::filesystem::path> whatIsNotVestiges(const std::filesystem::path& outer);

/// @brief Moves `app` out of the way, to `app.old`, writes the mark, and makes a new
///        `app` that holds only the note, so that whatever an installer copies into it is
///        known as Vestige's from the first file on.
///
/// A half-made `app`, left by an install that was cut off, goes to
/// `app.old-kept-<n>` instead, and `app.old` stays the version to go back to.
/// On any exit but Done, `app` is where it was and there is no mark, or it is the mark
/// of another installer at work, so goBack() then changes nothing.
SetupExit setAside(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Undoes setAside() and what was copied since. An `app` that holds a
///        file of the user's is kept as `app.old-kept-<n>`, never deleted. Does
///        nothing without the mark, or when the disk does not match it. FolderLeft when
///        the new copy could not be deleted.
SetupExit goBack(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Copies the user's files into the new `app` and deletes the mark. The
///        old folders stay for UpdateCleanup, which also tries again what could
///        not be copied (FilesNotCopied). Failed when `app` is not whole.
SetupExit carryBack(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief After setAside(): leaves only the user's files and, with them, the
///        release manifest, by which a later install knows a changed shipped
///        file is the user's. On Failed the mark stays, and an uninstall that starts
///        again with setAside() finishes the work.
SetupExit removeInstall(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief setAside() and at once goBack(): whether an install, repair or uninstall can
///        begin. Windows Installer asks before it changes anything, for it cannot undo all
///        it does. Refuses as setAside() does, and with SystemFolder.
SetupExit rehearse(const std::filesystem::path& outer, const SetupHost& host = {});

/// @brief Runs `rehearse`, `set-aside`, `go-back`, `carry` or `remove`. Failed, with nothing
///        touched, for another verb, and for an @a outer that is not absolute or holds a
///        quotation mark, which means the caller quoted it wrongly.
SetupExit runSetupVerb(std::string_view verb, const std::filesystem::path& outer,
                       const SetupHost& host = {});

}  // namespace Vestige::Update
