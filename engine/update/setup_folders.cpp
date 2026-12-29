// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_folders.cpp
/// @brief Setting a Windows install aside, going back, carrying and removing.
#include "update/setup_folders.h"

#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "update/update_folders.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <tlhelp32.h>
#endif

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

fs::path appFolder(const fs::path& outer)
{
    return outer / "app";
}

/// Something has this name, a link whose target is gone included.
bool isTaken(const fs::path& path)
{
    std::error_code ec;
    return fs::exists(fs::symlink_status(path, ec));
}

bool isPlainFile(const fs::path& path)
{
    std::error_code ec;
    return fs::symlink_status(path, ec).type() == fs::file_type::regular;
}

// ------------------------------------------------------------------- marker

bool isMarked(const fs::path& outer)
{
    return isPlainFile(outer / SET_ASIDE_MARKER_NAME);
}

bool mark(const fs::path& outer)
{
    if (isMarked(outer))
    {
        return true;
    }
    const fs::path marker = outer / SET_ASIDE_MARKER_NAME;
    // Writing through a link of this name would change the file it points at.
    std::error_code ec;
    fs::remove(marker, ec);
    if (ec)
    {
        return false;
    }
    std::ofstream out(marker);
    out << "Vestige's installer is at work, or was cut off. Run it again to finish.\n";
    out.close();
    return static_cast<bool>(out);
}

bool unmark(const fs::path& outer)
{
    std::error_code ec;
    fs::remove(outer / SET_ASIDE_MARKER_NAME, ec);
    return !ec;
}

// ------------------------------------------------------------------ folders

/// Renames @a from, trying again for @a patience. @a to must be free.
std::error_code renamePatiently(const fs::path& from, const fs::path& to,
                                std::chrono::milliseconds patience)
{
    constexpr std::chrono::milliseconds PAUSE{100};
    const auto end = std::chrono::steady_clock::now() + patience;
    while (true)
    {
        std::error_code ec;
        fs::rename(from, to, ec);
        if (!ec || std::chrono::steady_clock::now() >= end)
        {
            return ec;
        }
        std::this_thread::sleep_for(PAUSE);
    }
}

/// Windows refuses to rename a folder while a file in it is open.
SetupExit exitForRename(const std::error_code& ec)
{
#ifdef _WIN32
    if (ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION)
    {
        return SetupExit::Running;
    }
#endif
    return ec ? SetupExit::Failed : SetupExit::Done;
}

/// Whether `app` may be moved: an earlier install, or a folder with nothing in it.
bool isVestiges(const fs::path& app, bool isCutOff)
{
    if (!isRealFolder(app))
    {
        return false;
    }
    std::error_code ec;
    return isCutOff || fs::is_empty(app, ec) || isPlainFile(app / RELEASE_MANIFEST_NAME)
           || isPlainFile(app / "vestige.exe");
}

/// The renames of setAside(). A step that fails undoes those before it.
SetupExit moveAside(const fs::path& outer, bool isCutOff, std::chrono::milliseconds patience)
{
    const fs::path app = appFolder(outer);
    const fs::path old = withSuffix(app, ".old");
    const fs::path kept = nextNumberedPath(withSuffix(app, ".old-kept-"));
    if (isCutOff && isRealFolder(old))
    {
        return exitForRename(renamePatiently(app, kept, patience));
    }

    const bool hadOld = isTaken(old);
    if (hadOld)
    {
        const std::error_code ec = renamePatiently(old, kept, patience);
        if (ec)
        {
            return exitForRename(ec);
        }
    }
    SetupExit result = exitForRename(renamePatiently(app, old, patience));
    if (result == SetupExit::Done && !mark(outer))
    {
        renamePatiently(old, app, patience);
        result = SetupExit::Failed;
    }
    if (result != SetupExit::Done && hadOld)
    {
        renamePatiently(kept, old, patience);
    }
    return result;
}

void removeIfEmpty(const fs::path& folder)
{
    // fs::remove would delete a link to a folder, whatever that holds.
    std::error_code ec;
    if (isRealFolder(folder) && fs::is_empty(folder, ec) && !ec)
    {
        fs::remove(folder, ec);
    }
}

/// `app.update-*`: what a cut-off update or carry left.
void deleteUpdateFolders(const fs::path& app, const StopSignal& stop)
{
    const fs::path::string_type start = withSuffix(app.filename(), ".update-").native();
    std::vector<fs::path> found;
    std::error_code ec;
    fs::directory_iterator it(app.parent_path(), ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        if (it->path().filename().native().compare(0, start.size(), start) == 0)
        {
            found.push_back(it->path());
        }
    }
    for (const fs::path& path : found)
    {
        deleteTree(path, stop);
    }
}

/// Copies the manifest of @a from into `app`, unless `app` has one.
bool keepManifest(const fs::path& from, const fs::path& app)
{
    const fs::path target = app / RELEASE_MANIFEST_NAME;
    if (isTaken(target))
    {
        return true;
    }
    std::error_code ec;
    fs::create_directories(app, ec);
    return fs::copy_file(from / RELEASE_MANIFEST_NAME, target, ec) && !ec;
}

/// The program file each running process was started from.
std::vector<fs::path> runningPrograms()
{
    std::vector<fs::path> programs;
#ifdef _WIN32
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return programs;
    }
    constexpr DWORD LONGEST_PATH = 32'768;
    std::wstring name(LONGEST_PATH, L'\0');
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = ::Process32FirstW(snapshot, &entry); more;
         more = ::Process32NextW(snapshot, &entry))
    {
        const HANDLE process =
            ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process)
        {
            continue;  // Windows' own, or another user's
        }
        DWORD length = LONGEST_PATH;
        if (::QueryFullProcessImageNameW(process, 0, name.data(), &length))
        {
            programs.emplace_back(name.substr(0, length));
        }
        ::CloseHandle(process);
    }
    ::CloseHandle(snapshot);
#else
    std::error_code ec;
    fs::directory_iterator it("/proc", ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        std::error_code linkEc;
        fs::path program = fs::read_symlink(it->path() / "exe", linkEc);
        if (!linkEc)
        {
            programs.push_back(std::move(program));
        }
    }
#endif
    return programs;
}

}  // namespace

bool anyProcessRunsFrom(const fs::path& folder)
{
    // Compared as folders on disk, not as text: Windows may report a program by
    // a short name (VESTIG~1) or through another drive letter.
    std::set<fs::path> checked;
    for (const fs::path& program : runningPrograms())
    {
        for (fs::path parent = program.parent_path(); checked.insert(parent).second;
             parent = parent.parent_path())
        {
            std::error_code ec;
            if (fs::equivalent(parent, folder, ec) && !ec)
            {
                return true;
            }
        }
    }
    return false;
}

SetupExit setAside(const fs::path& outer, const SetupHost& host)
{
    const fs::path app = appFolder(outer);
    if (!isTaken(app))
    {
        std::error_code ec;
        fs::create_directories(outer, ec);
        return mark(outer) ? SetupExit::Done : SetupExit::Failed;
    }

    const bool isCutOff = isMarked(outer);
    SetupExit result = SetupExit::NotVestige;
    if (isVestiges(app, isCutOff))
    {
        result = host.runsFrom(app) ? SetupExit::Running : moveAside(outer, isCutOff, host.patience);
    }
    if (result != SetupExit::Done)
    {
        // An earlier run's marker would let goBack() put an older version back.
        unmark(outer);
    }
    return result;
}

SetupExit goBack(const fs::path& outer, const SetupHost& host)
{
    if (!isMarked(outer))
    {
        return SetupExit::Done;
    }
    StopSignal neverStopped;
    const fs::path app = appFolder(outer);
    const fs::path old = withSuffix(app, ".old");
    if (isTaken(app))
    {
        // Out of the way first, so the earlier version is back before a delete
        // that may be slow or cut short.
        const fs::path done = nextNumberedPath(withSuffix(app, ".old-done-"));
        if (!isRealFolder(app) || renamePatiently(app, done, host.patience))
        {
            return SetupExit::Failed;
        }
    }
    if (isRealFolder(old) && renamePatiently(old, app, host.patience))
    {
        return SetupExit::Failed;
    }
    const bool isUnmarked = unmark(outer);
    deleteDoneFolders(app, neverStopped);
    removeIfEmpty(outer);
    return isUnmarked ? SetupExit::Done : SetupExit::Failed;
}

SetupExit carryBack(const fs::path& outer)
{
    const fs::path app = appFolder(outer);
    if (!isRealFolder(app))
    {
        return SetupExit::Failed;
    }
    StopSignal neverStopped;
    const fs::path tempDir = unfinishedCopiesDir(app);
    bool isComplete = true;
    for (const fs::path& old : previousInstalls(app))
    {
        const CarryPlan plan = planCarry(old, app, neverStopped);
        isComplete = carryUserFiles(plan, old, app, tempDir, neverStopped).complete && isComplete;
        carryLinks(plan, old, app);
    }
    deleteTree(tempDir, neverStopped);
    return unmark(outer) && isComplete ? SetupExit::Done : SetupExit::Failed;
}

SetupExit removeInstall(const fs::path& outer)
{
    const fs::path app = appFolder(outer);
    if (!isMarked(outer) || (isTaken(app) && !isRealFolder(app)))
    {
        return SetupExit::Failed;
    }
    StopSignal neverStopped;
    const std::vector<fs::path> oldFolders = previousInstalls(app);
    const auto newestWithManifest =
        std::find_if(oldFolders.begin(), oldFolders.end(), [](const fs::path& folder)
                     { return isPlainFile(folder / RELEASE_MANIFEST_NAME); });
    const bool hasManifest = newestWithManifest != oldFolders.end();

    // Every plan first: a folder without a manifest is compared with another
    // one, and moving the links below changes the folders.
    std::vector<CarryPlan> plans;
    for (const fs::path& old : oldFolders)
    {
        plans.push_back(planCarry(old, hasManifest ? *newestWithManifest : app, neverStopped));
    }
    const fs::path tempDir = unfinishedCopiesDir(app);
    std::vector<bool> hasArrived;
    for (std::size_t i = 0; i < oldFolders.size(); ++i)
    {
        const bool filesArrived =
            carryUserFiles(plans[i], oldFolders[i], app, tempDir, neverStopped).complete;
        hasArrived.push_back(moveLinks(plans[i], oldFolders[i], app) && filesArrived);
    }

    const bool isFileMissing =
        std::find(hasArrived.begin(), hasArrived.end(), false) != hasArrived.end();
    if (hasManifest && (isTaken(app) || isFileMissing) && !keepManifest(*newestWithManifest, app))
    {
        // Its folder is then the only place that says what Vestige shipped.
        hasArrived[static_cast<std::size_t>(newestWithManifest - oldFolders.begin())] = false;
    }

    bool isOldLeft = false;
    bool isDeleteRefused = false;
    for (std::size_t i = 0; i < oldFolders.size(); ++i)
    {
        isOldLeft = isOldLeft || !hasArrived[i];
        isDeleteRefused = (hasArrived[i] && !renameToDone(oldFolders[i], app)) || isDeleteRefused;
    }
    deleteDoneFolders(app, neverStopped);
    deleteUpdateFolders(app, neverStopped);
    isDeleteRefused = !unmark(outer) || isDeleteRefused
                      || !numberedFolders(withSuffix(app, ".old-done-")).empty();
    removeIfEmpty(app);
    removeIfEmpty(outer);

    if (isOldLeft)
    {
        return SetupExit::FilesNotCopied;
    }
    if (isTaken(app))
    {
        return SetupExit::FilesLeft;
    }
    return isDeleteRefused ? SetupExit::Failed : SetupExit::Done;
}

SetupExit runSetupVerb(std::string_view verb, const fs::path& outer, const SetupHost& host)
{
    if (!outer.is_absolute())
    {
        return SetupExit::Failed;
    }
    try
    {
        // "X\." is how a script passes a folder that ends in a backslash: a
        // backslash before the closing quote would swallow the quote.
        fs::path folder = outer.lexically_normal();
        if (!folder.has_filename())
        {
            folder = folder.parent_path();
        }
        if (verb == "set-aside")
        {
            return setAside(folder, host);
        }
        if (verb == "go-back")
        {
            return goBack(folder, host);
        }
        if (verb == "carry")
        {
            return carryBack(folder);
        }
        if (verb == "remove")
        {
            return removeInstall(folder);
        }
    }
    catch (const std::exception&)
    {
        return SetupExit::Failed;
    }
    return SetupExit::Failed;
}

}  // namespace Vestige::Update
