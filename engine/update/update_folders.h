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
/// A folder that only has such a name may be somebody else's, so
/// isVestigeFolder() is asked before one is copied from or deleted.
#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

namespace Vestige::Update
{

class StopSignal;

/// @brief `<path><suffix>`, whatever language the path is in.
std::filesystem::path withSuffix(std::filesystem::path path, const std::string& suffix);

/// @brief A folder itself; false for a link or a junction to one.
bool isRealFolder(const std::filesystem::path& path);

/// @brief Something has this name, a link whose target is gone included.
bool isTaken(const std::filesystem::path& path);

/// @brief A file itself, not a link to one.
bool isPlainFile(const std::filesystem::path& path);

/// In a folder of Vestige's that need not hold anything else that says so: a
/// copy that was cut off, or a delete that was. planCarry() leaves it out.
inline constexpr const char* VESTIGE_FOLDER_NOTE_NAME = "vestige-folder.txt";

/// @brief Whether @a folder is Vestige's: a real folder that holds the release
///        manifest, vestige.exe or the note.
bool isVestigeFolder(const std::filesystem::path& folder);

/// @brief Puts the note in @a folder. Returns whether it is there.
bool noteAsVestiges(const std::filesystem::path& folder);

/// @brief Whether @a folder holds every file its release manifest lists. The
///        user may have changed some.
bool isCompleteInstall(const std::filesystem::path& folder);

/// In the outer folder from setAside() until the install, or going back, is finished.
inline constexpr const char* SET_ASIDE_MARKER_NAME = "set-aside.txt";

/// @brief What `set-aside.txt`, beside `app`, says. The Windows installers write
///        it (setup_folders.h) and delete it once the install is finished.
enum class SetAsideMark
{
    None,            ///< No such file: no installer is at work or was cut off.
    FirstInstall,    ///< There was no earlier version.
    EarlierVersion,  ///< The earlier version is, or was about to be, in `app.old`.
    Unreadable
};

SetAsideMark readSetAsideMark(const std::filesystem::path& outer);

/// @brief Writes FirstInstall or EarlierVersion.
bool writeSetAsideMark(const std::filesystem::path& outer, SetAsideMark mark);

/// @brief Deletes the mark, trying again for @a patience. Returns whether it is gone.
bool clearSetAsideMark(const std::filesystem::path& outer, std::chrono::milliseconds patience);

/// @brief The folders named `<prefix><number>`, highest number first.
std::vector<std::filesystem::path> numberedFolders(const std::filesystem::path& prefix);

/// @brief A name `<prefix><n>` nothing has, with a number above every folder
///        numbered so far, so the highest number stays the newest.
std::filesystem::path nextNumberedPath(const std::filesystem::path& prefix);

/// @brief Previous versions that may hold the user's files, newest first: the
///        one last replaced, then those moved aside earlier. Only folders that
///        are Vestige's.
std::vector<std::filesystem::path> previousInstalls(const std::filesystem::path& installDir);

/// @brief Deletes @a path and what it holds, the note last. A link is deleted,
///        never followed.
void deleteTree(const std::filesystem::path& path, const StopSignal& stop);

/// @brief Renames a folder that is no longer needed to `<install>.old-done-<n>`,
///        so that a delete cut short is never mistaken for a folder to carry
///        files from. Returns false when Windows refuses the rename.
bool renameToDone(const std::filesystem::path& folder, const std::filesystem::path& installDir);

/// @brief Deletes every `<install>.old-done-<n>`.
void deleteDoneFolders(const std::filesystem::path& installDir, const StopSignal& stop);

/// @brief A new folder beside the install for unfinished copies. Its name is one
///        sweepStaleUpdateFiles() removes, should this process be killed.
std::filesystem::path unfinishedCopiesDir(const std::filesystem::path& installDir);

}  // namespace Vestige::Update
