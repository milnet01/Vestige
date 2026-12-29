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

void cleanupAfterUpdate(InstallKind kind, const fs::path& installDir, StopSignal& stop,
                        std::chrono::milliseconds watchTime)
{
    if (kind != InstallKind::WindowsZip || installDir.empty())
    {
        return;
    }
    // The Windows installers' mark (setup_folders.h). They put Vestige in `app`.
    const fs::path outer = installDir.parent_path();
    const bool isMarked =
        installDir.filename() == "app" && readSetAsideMark(outer) != SetAsideMark::None;
    if (isMarked && !isCompleteInstall(installDir))
    {
        Logger::warning("Setup was cut off; run it again to finish installing Vestige");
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
    if (isMarked && !stop.requested())
    {
        clearSetAsideMark(outer, std::chrono::seconds(1));
    }

    if (carried.empty() || !stop.waitFor(watchTime))
    {
        return;
    }
    for (const auto& [oldDir, plan] : carried)
    {
        if (!carryLinks(plan, oldDir, installDir))
        {
            continue;  // carryLinks has logged it; the next start tries again
        }
        if (!renameToDone(oldDir, installDir))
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
