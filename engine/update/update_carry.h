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
/// Every file is the user's, unless the release manifest in @a oldDir lists it with
/// this content. Without a manifest there the one in @a otherDir is asked, so what
/// that version does not ship counts as the user's: rather a copy too many than a
/// file lost.
CarryPlan planCarry(const std::filesystem::path& oldDir, const std::filesystem::path& otherDir,
                    const StopSignal& stop);

/// @brief A previous version's folder, and what is to be carried from it.
struct CarrySource
{
    std::filesystem::path folder;
    CarryPlan plan;
    bool hasArrived = false;  ///< Every planned file is in the new folder.
};

/// @brief What carryUserFiles() did.
struct CarryResult
{
    int copied = 0;      ///< Files copied, those kept beside included.
    int keptBeside = 0;  ///< Files in `your-files-from-<n>/`, also from an earlier call.
};

/// @brief Copies @a source to @a target, which must not exist, through @a temp on
///        the same disk. True once the copy is on the disk and reads back the
///        same, so the original may be deleted.
bool copyFile(const std::filesystem::path& source, const std::filesystem::path& temp,
              const std::filesystem::path& target, const StopSignal& stop);

/// @brief Copies the planned files into @a newDir, the last changed first, so that
///        of several versions of a file the newest takes its path. A path already
///        taken by other content is never overwritten: that file goes to
///        `your-files-from-<n>/<path>`. Safe to run again after a stop.
/// @param tempDir A folder on the same disk as @a newDir, for unfinished
///        copies. Created when needed; the caller removes it.
CarryResult carryUserFiles(std::vector<CarrySource>& sources, const std::filesystem::path& newDir,
                           const std::filesystem::path& tempDir, const StopSignal& stop);

/// @brief Puts the version's own files that the update helper could not put back, because
///        their places were held open, in those places. What stands there is moved to
///        `your-files-from-<n>/`, for it may be the user's by now.
///
/// Does nothing unless isLeftByGoingBack(@a oldDir) and @a installDir holds the program
/// that version shipped. False when one is still to be put back: @a oldDir must then stay.
bool putBackShippedFiles(const std::filesystem::path& oldDir,
                         const std::filesystem::path& installDir,
                         const std::filesystem::path& tempDir, const StopSignal& stop);

/// @brief Moves the planned links to @a newDir; one whose place is taken goes to
///        `your-files-from-<n>/`, as a file does. A move, because Windows does not
///        let every account make a link. Returns false, and logs where the link
///        pointed, when one is still in the old folder.
///
/// Call it only once nothing goes back to the old folder: that would delete the new
/// folder, and the delete must not find a link to the user's other folders.
bool moveLinks(const CarrySource& source, const std::filesystem::path& newDir);

}  // namespace Vestige::Update
