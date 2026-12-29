// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_cleanup.cpp
/// @brief Carrying files out of, and deleting, the version an update replaced.
#include "update/update_cleanup.h"

#include "core/logger.h"
#include "update/update_carry.h"
#include "update/update_folders.h"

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
    if (isFromSetup && !isCompleteInstall(installDir))
    {
        Logger::warning("Some of Vestige's own files are missing; run its setup again");
        return;
    }
    deleteDoneFolders(installDir, stop);

    std::vector<std::pair<fs::path, CarryPlan>> carried;
    const fs::path tempDir = unfinishedCopiesDir(installDir);
    for (const fs::path& oldDir : previousInstalls(installDir))
    {
        CarryPlan plan = planCarry(oldDir, installDir, stop);
        const CarryResult result = carryUserFiles(plan, oldDir, installDir, tempDir, stop);
        if (result.copied > 0)
        {
            Logger::info("Update: copied " + std::to_string(result.copied)
                         + " of your files from the previous version's folder, "
                         + std::to_string(result.keptBeside) + " of them under another name");
        }
        if (stop.requested())
        {
            break;
        }
        if (result.complete)
        {
            carried.emplace_back(oldDir, std::move(plan));
        }
        else
        {
            Logger::warning("Update: the previous version's folder is kept, because not every file"
                            " in it could be copied; the next start tries again");
        }
    }
    std::error_code ec;
    fs::remove_all(tempDir, ec);
    if (isFromSetup && !stop.requested())
    {
        clearSetAsideMark(installDir.parent_path(), PATIENCE);
    }

    if (carried.empty() || !stop.waitFor(watchTime))
    {
        return;
    }
    for (const auto& [oldDir, plan] : carried)
    {
        // A link that stays behind is logged with its target and goes too. Kept for
        // it, the folder would bring files back that the user has since deleted.
        moveLinks(plan, oldDir, installDir);
        if (!renameToDone(oldDir, installDir, PATIENCE))
        {
            Logger::warning("Update: the previous version's folder is in use; the next start"
                            " deletes it");
        }
    }
    deleteDoneFolders(installDir, stop);
}

UpdateCleanup::UpdateCleanup(InstallKind kind, fs::path installDir, fs::path appimagePath,
                             std::chrono::milliseconds watchTime)
{
    m_thread = std::thread([this, kind, installDir = std::move(installDir),
                            appimagePath = std::move(appimagePath), watchTime]()
    {
        // An exception leaving a thread would end the program.
        try
        {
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
