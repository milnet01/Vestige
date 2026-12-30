// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_cleanup.cpp
/// @brief Carrying files out of, and deleting, the version an update replaced.
#include "update/update_cleanup.h"

#include "core/logger.h"
#include "update/update_carry.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

/// `<path><suffix>`, whatever language the path is in.
fs::path withSuffix(fs::path path, const std::string& suffix)
{
    path += suffix;
    return path;
}

bool isRealFolder(const fs::path& path)
{
    std::error_code ec;
    return fs::symlink_status(path, ec).type() == fs::file_type::directory;
}

constexpr const char* PROGRAM_NAME = "vestige.exe";

/// Whether @a folder holds Vestige's program or its release manifest. A name like
/// `<install>.old` proves nothing: the user, or another program, may have such a folder.
bool isVestigeFolder(const fs::path& folder)
{
    std::error_code ec;
    if (fs::is_regular_file(fs::symlink_status(folder / PROGRAM_NAME, ec)))
    {
        return true;
    }
    std::ifstream in(folder / RELEASE_MANIFEST_NAME, std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(in), {});
    return parseReleaseManifest(text).count(PROGRAM_NAME) > 0;
}

/// The folders named `<prefix><number>`, highest number first.
std::vector<fs::path> numberedFolders(const fs::path& prefix)
{
    const fs::path::string_type start = prefix.filename().native();
    std::vector<std::pair<unsigned long, fs::path>> found;
    std::error_code ec;
    fs::directory_iterator it(prefix.parent_path(), ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        const fs::path::string_type name = it->path().filename().native();
        if (name.size() <= start.size() || name.size() > start.size() + 6
            || name.compare(0, start.size(), start) != 0)
        {
            continue;
        }
        unsigned long number = 0;
        bool digitsOnly = true;
        for (std::size_t i = start.size(); i < name.size(); ++i)
        {
            digitsOnly = digitsOnly && name[i] >= '0' && name[i] <= '9';
            number = number * 10 + static_cast<unsigned long>(name[i] - '0');
        }
        if (digitsOnly && isRealFolder(it->path()))
        {
            found.emplace_back(number, it->path());
        }
    }
    std::sort(found.begin(), found.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<fs::path> folders;
    for (auto& entry : found)
    {
        folders.push_back(std::move(entry.second));
    }
    return folders;
}

/// Previous versions that may hold the user's files, newest first: the one the
/// last update replaced, then those the swap helper moved aside.
std::vector<fs::path> previousInstalls(const fs::path& installDir)
{
    std::vector<fs::path> folders = numberedFolders(withSuffix(installDir, ".old-kept-"));
    const fs::path latest = withSuffix(installDir, ".old");
    if (isRealFolder(latest))
    {
        folders.insert(folders.begin(), latest);
    }
    const auto isAnothers = [](const fs::path& folder)
    {
        const bool isOurs = isVestigeFolder(folder);
        if (!isOurs)
        {
            Logger::info("Update: a folder beside Vestige is named like a previous version but is"
                         " not known to be one, so it is left alone");
        }
        return !isOurs;
    };
    folders.erase(std::remove_if(folders.begin(), folders.end(), isAnothers), folders.end());
    return folders;
}

/// Deletes @a path and what it holds. A link is deleted, never followed. The program and
/// the manifest go last, so that a delete cut short leaves the proof of whose it is.
void deleteTree(const fs::path& path, const StopSignal& stop)
{
    std::error_code ec;
    const fs::file_type type = fs::symlink_status(path, ec).type();
    if (type == fs::file_type::directory)
    {
        fs::permissions(path, fs::perms::owner_all, fs::perm_options::add, ec);
        std::vector<fs::path> entries;
        fs::directory_iterator it(path, ec);
        for (; !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            entries.push_back(it->path());
        }
        const auto isNoProof = [](const fs::path& entry)
        { return entry.filename() != PROGRAM_NAME && entry.filename() != RELEASE_MANIFEST_NAME; };
        const auto proofs = std::partition(entries.begin(), entries.end(), isNoProof);
        bool isEmpty = true;
        for (auto entry = entries.begin(); entry != proofs; ++entry)
        {
            deleteTree(*entry, stop);
            isEmpty = isEmpty && !fs::exists(fs::symlink_status(*entry, ec));
        }
        if (!isEmpty)
        {
            return;
        }
        std::for_each(proofs, entries.end(),
                      [&stop](const fs::path& proof) { deleteTree(proof, stop); });
    }
    if (stop.requested())
    {
        return;
    }
    fs::remove(path, ec);
    if (ec && type == fs::file_type::regular)
    {
        // Windows refuses to delete a read-only file.
        fs::permissions(path, fs::perms::owner_write, fs::perm_options::add, ec);
        fs::remove(path, ec);
    }
}

/// Previous versions whose files were all carried, renamed so that a delete
/// cut short is never mistaken for a folder to carry from.
void deleteCarriedInstalls(const fs::path& installDir, const StopSignal& stop)
{
    for (const fs::path& folder : numberedFolders(withSuffix(installDir, ".old-done-")))
    {
        if (isVestigeFolder(folder) || fs::is_empty(folder))
        {
            deleteTree(folder, stop);
        }
    }
}

bool renameToDone(const fs::path& folder, const fs::path& installDir)
{
    std::error_code ec;
    fs::path done;
    int n = 1;
    do
    {
        done = withSuffix(installDir, ".old-done-" + std::to_string(n++));
    } while (fs::symlink_status(done, ec).type() != fs::file_type::not_found);
    fs::rename(folder, done, ec);
    return !ec;
}

/// A new folder beside the install for unfinished copies. Its name is one
/// sweepStaleUpdateFiles() removes, should this process be killed.
fs::path unfinishedCopiesDir(const fs::path& installDir)
{
    std::random_device random;
    return withSuffix(installDir, ".update-carry-" + std::to_string(random()));
}

}  // namespace

void cleanupAfterUpdate(InstallKind kind, const fs::path& installDir, StopSignal& stop,
                        std::chrono::milliseconds watchTime)
{
    if (kind != InstallKind::WindowsZip || installDir.empty())
    {
        return;
    }
    deleteCarriedInstalls(installDir, stop);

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

    if (carried.empty() || !stop.waitFor(watchTime))
    {
        return;
    }
    for (const auto& [oldDir, plan] : carried)
    {
        carryLinks(plan, oldDir, installDir);
        if (!renameToDone(oldDir, installDir))
        {
            Logger::warning("Update: the previous version's folder is in use; the next start"
                            " deletes it");
        }
    }
    deleteCarriedInstalls(installDir, stop);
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
