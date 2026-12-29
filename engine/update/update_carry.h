// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_carry.h
/// @brief Copies the files a user added to the install folder from the
///        previous version into the new one (3D_E-0729, spec §4.6).
/// 
/// Works on plain folders, so it runs and is tested on every platform. It
/// never changes the old folder: the update helper may still go back to it.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Vestige::Update
{

class StopSignal;

/// Lists every file a release shipped. Written into the zip's top folder by
/// scripts/write_release_manifest.py.
inline constexpr const char* RELEASE_MANIFEST_NAME = "release-manifest.txt";

/// Path with forward slashes, in UTF-8 -> SHA-256 in lower-case hexadecimal.
using ReleaseManifest = std::map<std::string, std::string>;

/// @brief Reads `<sha256>  <path>` lines. A line it cannot read is left out,
///        so the file that line named counts as the user's and is kept.
ReleaseManifest parseReleaseManifest(std::string_view text);

/// @brief What the old folder holds that the new one needs. Paths are
///        relative to the old folder.
struct CarryPlan
{
    std::vector<std::filesystem::path> userFiles;
    std::vector<std::filesystem::path> links;  ///< Links and junctions; never followed.
    bool complete = false;  ///< False when something could not be read, or on a stop.
};

/// @brief Finds the user's files in @a oldDir.
///
/// With a manifest in @a oldDir: a file it does not list, or whose content
/// differs from its hash. Without one: a file @a newDir does not have, other
/// than an .exe or .dll beside the program, and a file in a folder the editor
/// saves into whose content differs from the new one's.
CarryPlan planCarry(const std::filesystem::path& oldDir, const std::filesystem::path& newDir,
                    const StopSignal& stop);

/// @brief What carryUserFiles() did.
struct CarryResult
{
    int copied = 0;         ///< Files copied, those kept beside included.
    int keptBeside = 0;     ///< Files copied to `your-files-from-<n>/`.
    bool complete = false;  ///< Every planned file is in the new folder.
};

/// @brief Copies the planned files into @a newDir. A path already taken by
///        other content is never overwritten: that file goes to
///        `your-files-from-<n>/<path>`. Safe to run again after a stop.
/// @param tempDir A folder on the same disk as @a newDir, for unfinished
///        copies. Created when needed; the caller removes it.
CarryResult carryUserFiles(const CarryPlan& plan, const std::filesystem::path& oldDir,
                           const std::filesystem::path& newDir,
                           const std::filesystem::path& tempDir, const StopSignal& stop);

/// @brief Makes the planned links again in @a newDir. Returns false, and logs
///        it, when one is not there afterwards: @a oldDir then holds the only
///        copy of that link. A junction needs no rights; a Windows symbolic
///        link does. Call it only once the update
///        helper's watch is over: going back deletes the new folder, and that
///        delete must not find a link to the user's other folders.
bool carryLinks(const CarryPlan& plan, const std::filesystem::path& oldDir,
                const std::filesystem::path& newDir);

/// @brief Moves the planned links to @a newDir, for an uninstall, which deletes
///        @a oldDir next. A move needs none of the rights Windows asks for to
///        make a link. Returns true when each link is in @a newDir.
bool moveLinks(const CarryPlan& plan, const std::filesystem::path& oldDir,
               const std::filesystem::path& newDir);

}  // namespace Vestige::Update
