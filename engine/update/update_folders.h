// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_folders.h
/// @brief The folders beside a Windows install: how they are named, found and
///        deleted. Shared by the clean-up after an update and the setup helper.
///
/// `<install>.old` is the version last replaced, `<install>.old-kept-<n>` an
/// earlier one that may still hold the user's files, and
/// `<install>.old-done-<n>` one whose files were all carried.
///
/// Whose folder: a name proves nothing. A folder is Vestige's when it holds
/// Vestige's program, its release manifest or its note, or holds nothing. Any other
/// is left alone: not copied from, not renamed, not deleted.
///
/// Whose file, in a folder that is Vestige's: planCarry() (update_carry.h). A file is
/// Vestige's when a release manifest lists it with this content, and else the user's.
#pragma once

#include "update/update_carry.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace Vestige::Update
{

class StopSignal;

/// @brief `<path><suffix>`, whatever language the path is in.
std::filesystem::path withSuffix(std::filesystem::path path, const std::string& suffix);

/// @brief Whether @a name begins with @a start, as the system compares names: on
///        Windows `App` and `app` are the same.
bool startsWithName(const std::filesystem::path::string_type& name,
                    const std::filesystem::path::string_type& start);

/// @brief Whether @a installDir is the `app` of the Windows installers.
bool isInstallersFolder(const std::filesystem::path& installDir);

/// @brief Calls @a attempt until it returns true or @a patience is over, at least
///        once: a virus scanner holds new files open for a moment.
bool tryFor(std::chrono::milliseconds patience, const std::function<bool()>& attempt);

/// @brief Renames @a from, trying again for @a patience. @a to must be free.
std::error_code renamePatiently(const std::filesystem::path& from,
                                const std::filesystem::path& to,
                                std::chrono::milliseconds patience);

/// @brief A folder itself; false for a link or a junction to one.
bool isRealFolder(const std::filesystem::path& path);

/// @brief Something has this name, a link whose target is gone included.
bool isTaken(const std::filesystem::path& path);

/// @brief A file itself, not a link to one.
bool isPlainFile(const std::filesystem::path& path);

/// @brief @a path in UTF-8 with forward slashes, for a log; a substitute where its name
///        is not valid Unicode.
std::string nameForLog(const std::filesystem::path& path);

/// In a folder that setup or an update made, so that a copy or a delete that was cut
/// off is still known as Vestige's.
inline constexpr const char* VESTIGE_FOLDER_NOTE_NAME = "vestige-folder.txt";

/// The file that the Windows .msi puts beside `app` (packaging/windows/vestige.wxs).
inline constexpr const char* INSTALLED_BY_MSI_NAME = "installed-by-msi.txt";

/// @brief Whether @a file is the note Vestige writes. A file of the user's with that
///        name, or a note the user wrote in, is not.
bool isVestigesNote(const std::filesystem::path& file);

/// @brief Whether @a folder is what the update helper left of `<install>.old` when it put
///        the old version back file by file: its note, no program, and the files whose
///        places in the install folder were held open.
bool isLeftByGoingBack(const std::filesystem::path& folder);

/// @brief The release manifest in @a folder; empty when there is none, or a file of that
///        name that lists nothing.
std::optional<ReleaseManifest> readManifest(const std::filesystem::path& folder);

/// @brief Whether @a folder holds a version of Vestige, or the user's files an
///        uninstall left with the manifest. False where only a leftover is.
bool isVersionFolder(const std::filesystem::path& folder);

/// @brief Whether @a folder, a real one, is empty or holds only the note.
bool isFreeFolder(const std::filesystem::path& folder);

/// @brief Whether @a folder is proven to be Vestige's: see the top of this file.
bool isVestigeFolder(const std::filesystem::path& folder);

/// @brief What is named `<install>.old` or `<install>.old-kept-<n>` and is not proven to
///        be Vestige's.
std::vector<std::filesystem::path> unprovenFolders(const std::filesystem::path& installDir);

/// @brief Puts the note in @a folder. Returns whether it is there.
bool noteAsVestiges(const std::filesystem::path& folder);

/// @brief Deletes the note in @a folder, but no file of the user's with that name.
void removeNote(const std::filesystem::path& folder);

/// @brief Whether @a folder holds every file its release manifest lists. The
///        user may have changed some.
bool isCompleteInstall(const std::filesystem::path& folder);

/// In the outer folder from setAside() until the install, or going back, is finished.
inline constexpr const char* SET_ASIDE_MARKER_NAME = "vestige-setup.txt";

/// @brief What `vestige-setup.txt`, beside `app`, says. The Windows installers
///        write it (setup_folders.h) and delete it once the install is finished.
enum class SetAsideMark
{
    None,            ///< No such file: no installer is at work or was cut off.
    FirstInstall,    ///< There was no earlier version.
    EarlierVersion,  ///< The earlier version is, or was about to be, in `app.old`.
    Foreign,         ///< Not written by setup. Never overwritten or deleted.
    Unknown          ///< It could not be opened.
};

/// @brief Reads the mark, trying for @a patience to open it.
SetAsideMark readSetAsideMark(const std::filesystem::path& outer,
                              std::chrono::milliseconds patience = {});

/// @brief Writes FirstInstall or EarlierVersion, over a mark or where nothing is.
/// @param installer The program at work, as callingProgram() (setup_session.h) names it.
bool writeSetAsideMark(const std::filesystem::path& outer, SetAsideMark mark,
                       const std::string& installer = {});

/// @brief The installer the mark in @a outer names; empty when it names none.
std::string readInstallerInMark(const std::filesystem::path& outer);

/// @brief Deletes the mark, trying again for @a patience. Returns whether there is
///        none afterwards.
bool clearSetAsideMark(const std::filesystem::path& outer, std::chrono::milliseconds patience);

/// @brief The folders named `<prefix><number>`, highest number first.
std::vector<std::filesystem::path> numberedFolders(const std::filesystem::path& prefix);

/// @brief A name `<prefix><n>` nothing has, with a number above every folder
///        numbered so far, so the highest number stays the newest.
std::filesystem::path nextNumberedPath(const std::filesystem::path& prefix);

/// @brief Previous versions that may hold the user's files, newest first: the
///        one last replaced, then those moved aside earlier. Only folders proven to be
///        Vestige's.
std::vector<std::filesystem::path> previousInstalls(const std::filesystem::path& installDir);

/// @brief The updater's own folders beside the install, `<install>.update-<version>`
///        and those for its unfinished work. By name only: before deleting one, ask
///        isVestigeFolder().
std::vector<std::filesystem::path> updaterFolders(const std::filesystem::path& installDir);

/// @brief What deleteTree() does with a link. It never follows one.
enum class Links
{
    Delete,
    Keep
};

/// @brief Deletes @a path and what it holds. The manifest and the note go last, and only
///        with the rest gone.
void deleteTree(const std::filesystem::path& path, const StopSignal& stop,
                Links links = Links::Delete);

/// @brief Renames a folder that is no longer needed to `<install>.old-done-<n>`,
///        so that a delete cut short is never mistaken for a folder to carry
///        files from. Returns false when Windows refuses the rename for all of
///        @a patience.
bool renameToDone(const std::filesystem::path& folder, const std::filesystem::path& installDir,
                  std::chrono::milliseconds patience);

/// @brief Deletes every `<install>.old-done-<n>` that is Vestige's, and calls
///        @a beforeChange before each. False, and a line in the log, when one stays.
bool deleteDoneFolders(const std::filesystem::path& installDir, const StopSignal& stop,
                       const std::function<void()>& beforeChange = [] {});

/// @brief A new folder beside the install for unfinished copies. Its name is one
///        sweepStaleUpdateFiles() removes, should this process be killed.
std::filesystem::path unfinishedCopiesDir(const std::filesystem::path& installDir);

}  // namespace Vestige::Update
