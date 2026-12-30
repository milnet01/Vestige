// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_cleanup.h
/// @brief What a new version does about the one it replaced: carries the
///        user's files across, then deletes the old folder (3D_E-0729, spec
///        §4.6).
#pragma once

#include "update/stop_signal.h"
#include "update/update_installer.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

namespace Vestige::Update
{

/// How long this process runs before it may delete the previous version. The
/// update helper, in every released version, watches a new build for its first
/// 20 seconds and needs the old folder if it has to go back. A build it starts a
/// second time is watched for 20 seconds again, and is a new process whose time
/// here starts again too.
inline constexpr std::chrono::milliseconds UPDATE_WATCH_TIME{40'000};

/// @brief Windows zip only; no-op elsewhere. Copies the user's files out of
///        `<install>.old` and every `<install>.old-kept-<n>`, waits for
///        @a watchTime, then deletes each folder whose files are all in the
///        install folder. The others stay for the next start. Folders that are
///        not proven to be Vestige's (update_folders.h) are left alone. Returns
///        early, deleting nothing more, when @a stop is requested.
void cleanupAfterUpdate(InstallKind kind, const std::filesystem::path& installDir,
                        StopSignal& stop,
                        std::chrono::milliseconds watchTime = UPDATE_WATCH_TIME);

/// @brief Call before anything of the install is read: a file that putBackFiles() has yet
///        to move from `<install>.old` may be one Vestige cannot start without. The thread
///        below does the rest. One look at that folder where there is nothing to do.
///
/// No update can be at work then: that folder has the note, and no program, only once
/// the update helper has put the old program back.
/// @param openLog Called first when there is something to do.
void putBackAtStart(InstallKind kind, const std::filesystem::path& installDir,
                    const std::function<void()>& openLog = [] {});

/// @brief Runs showVersionInAppList(), sweepStaleUpdateFiles() and cleanupAfterUpdate()
///        on a thread of its own: they wait far longer than a job-system worker should
///        be held.
class UpdateCleanup
{
public:
    /// @param installDir   Folder holding vestige.exe; used for a Windows zip only.
    /// @param appimagePath The AppImage; may be empty.
    /// @param version      This version, for Windows' list of apps; may be empty.
    UpdateCleanup(InstallKind kind, std::filesystem::path installDir,
                  std::filesystem::path appimagePath, std::string version = {},
                  std::chrono::milliseconds watchTime = UPDATE_WATCH_TIME);

    /// Stops the work where it is; the next start finishes it.
    ~UpdateCleanup();

    UpdateCleanup(const UpdateCleanup&) = delete;
    UpdateCleanup& operator=(const UpdateCleanup&) = delete;

private:
    StopSignal m_stop;
    std::thread m_thread;
};

}  // namespace Vestige::Update
