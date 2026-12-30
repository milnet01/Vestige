// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_cleanup.cpp
/// @brief Carrying files out of, and deleting, the version an update replaced.
#include "update/update_cleanup.h"

#include "core/logger.h"
#include "update/setup_session.h"
#include "update/update_carry.h"
#include "update/update_folders.h"
#include "update/windows_app_list.h"

#include <algorithm>
#include <exception>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

/// How long to try again where another program holds a file for a moment.
constexpr std::chrono::milliseconds PATIENCE{1'000};

}  // namespace

void cleanupAfterUpdate(InstallKind kind, const fs::path& installDir, StopSignal& stop,
                        std::chrono::milliseconds watchTime)
{
    if (kind != InstallKind::WindowsZip || installDir.empty())
    {
        return;
    }
    // The Windows installers copy into `app` file by file, so it can be half-made.
    // Setup then needs the previous version to go back to.
    const bool isFromSetup = isInstallersFolder(installDir);
    // The installer may still fail, and then needs app.old and its mark.
    if (isFromSetup && isAnotherSetupAtWork(installDir.parent_path(), {}))
    {
        Logger::info("Vestige's setup is still at work; what it leaves is tidied at the next"
                     " start");
        return;
    }
    // Before the look at the manifest, which may be one of these files.
    std::vector<fs::path> notPutBack;
    for (const fs::path& folder : previousInstalls(installDir))
    {
        if (!putBackFiles(folder, installDir, stop))
        {
            notPutBack.push_back(folder);
        }
    }
    if (isFromSetup)
    {
        if (!isCompleteInstall(installDir))
        {
            Logger::warning("Some of Vestige's own files are missing; run its setup again");
            return;
        }
        // The copy is whole. With the note, a file missing later would make it look cut off.
        removeNote(installDir);
    }
    for (const fs::path& other : unprovenFolders(installDir))
    {
        Logger::info("Update: " + nameForLog(other.filename())
                     + " beside Vestige is not known to be Vestige's, so it is left alone");
    }
    deleteDoneFolders(installDir, stop);

    std::vector<CarrySource> sources;
    for (const fs::path& folder : previousInstalls(installDir))
    {
        // What is still to be put back must not go to your-files-from-<n> meanwhile.
        const bool isPutBack =
            std::find(notPutBack.begin(), notPutBack.end(), folder) == notPutBack.end();
        sources.push_back(
            {folder, isPutBack ? planCarry(folder, installDir, stop) : CarryPlan()});
    }
    const fs::path tempDir = unfinishedCopiesDir(installDir);
    const CarryResult result = carryUserFiles(sources, installDir, tempDir, stop);
    std::error_code ec;
    fs::remove_all(tempDir, ec);
    if (result.copied > 0)
    {
        Logger::info("Update: copied " + std::to_string(result.copied)
                     + " of your files from the previous version");
    }
    // Setup's helper may have copied them, where the user could not see it. Said
    // until the old folder goes, so once for a Vestige that runs that long.
    if (result.keptBeside > 0)
    {
        Logger::warning("Update: " + std::to_string(result.keptBeside)
                        + " file(s) you made or changed did not replace the ones now in use. Yours"
                          " are in the folders your-files-from-1 and on, in the Vestige folder");
    }
    if (isFromSetup && !stop.requested())
    {
        clearSetAsideMark(installDir.parent_path(), PATIENCE);
    }

    const auto isIncomplete = [](const CarrySource& source) { return !source.hasArrived; };
    const auto kept = std::remove_if(sources.begin(), sources.end(), isIncomplete);
    if (kept != sources.end() && !stop.requested())
    {
        Logger::warning("Update: a previous version's folder is kept, because not every file"
                        " in it could be copied; the next start tries again");
    }
    sources.erase(kept, sources.end());
    if (sources.empty() || !stop.waitFor(watchTime))
    {
        return;
    }
    for (const CarrySource& source : sources)
    {
        if (!moveLinks(source, installDir))
        {
            // The link waits there for the next start. The files go: they would bring
            // back what the user has since deleted.
            noteAsVestiges(source.folder);
            deleteTree(source.folder, stop, Links::Keep);
        }
        else if (!renameToDone(source.folder, installDir, PATIENCE))
        {
            Logger::warning("Update: the previous version's folder is in use; the next start"
                            " deletes it");
        }
    }
    deleteDoneFolders(installDir, stop);
}

void putBackAtStart(InstallKind kind, const fs::path& installDir,
                    const std::function<void()>& openLog)
{
    const fs::path old = withSuffix(installDir, ".old");
    if (kind != InstallKind::WindowsZip || !isLeftByGoingBack(old)
        || (isInstallersFolder(installDir) && isAnotherSetupAtWork(installDir.parent_path(), {})))
    {
        return;
    }
    // Nothing here may keep Vestige from starting: without this it may still work.
    try
    {
        openLog();
        if (!putBackFiles(old, installDir, StopSignal()))
        {
            Logger::warning("Update: some of Vestige's own files are still in "
                            + nameForLog(old.filename())
                            + ", because another program has a file open; the next start tries again");
        }
    }
    catch (const std::exception& e)
    {
        Logger::warning(std::string("Update: putting files back stopped early: ") + e.what());
    }
}

UpdateCleanup::UpdateCleanup(InstallKind kind, fs::path installDir, fs::path appimagePath,
                             std::string version, std::chrono::milliseconds watchTime)
{
    m_thread = std::thread([this, kind, installDir = std::move(installDir),
                            appimagePath = std::move(appimagePath), version = std::move(version),
                            watchTime]()
    {
        // An exception leaving a thread would end the program.
        try
        {
            if (kind == InstallKind::WindowsZip)
            {
                showVersionInAppList(installDir, version);
            }
            sweepStaleUpdateFiles(appimagePath,
                                  kind == InstallKind::WindowsZip ? installDir : fs::path());
            cleanupAfterUpdate(kind, installDir, m_stop, watchTime);
        }
        catch (const std::exception& e)
        {
            Logger::warning(std::string("Update: cleaning up stopped early: ") + e.what());
        }
    });
}

UpdateCleanup::~UpdateCleanup()
{
    m_stop.request();
    m_thread.join();
}

}  // namespace Vestige::Update
