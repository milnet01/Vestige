// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file setup_folders.cpp
/// @brief Setting a Windows install aside, going back, carrying and removing.
#include "update/setup_folders.h"

#include "core/logger.h"
#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "update/update_folders.h"

#include <algorithm>
#include <exception>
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
  #include <shlobj.h>
  #include <tlhelp32.h>
#endif

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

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

/// Deletes a folder that is empty or holds only the note.
void removeIfFree(const fs::path& folder)
{
    if (isFreeFolder(folder))
    {
        removeNote(folder);
        std::error_code ec;
        fs::remove(folder, ec);
    }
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

/// Between leaving Vestige and starting the new one the updater's script swaps
/// the folders, and no process runs from them. Its own folder is new then.
bool isUpdating(const fs::path& app)
{
    constexpr auto AN_UPDATE_TAKES = std::chrono::minutes(5);
    // Unfinished copies of carryUserFiles(), which no script waits for.
    const fs::path::string_type carry = withSuffix(app.filename(), ".update-carry-").native();
    for (const fs::path& folder : updaterFolders(app))
    {
        std::error_code ec;
        const auto age = fs::file_time_type::clock::now() - fs::last_write_time(folder, ec);
        if (!ec && age >= age.zero() && age < AN_UPDATE_TAKES
            && folder.filename().native().compare(0, carry.size(), carry) != 0)
        {
            return true;
        }
    }
    return false;
}

/// The program file each running process was started from. Empty when Windows
/// does not give the list.
std::optional<std::vector<fs::path>> runningPrograms()
{
    std::vector<fs::path> programs;
#ifdef _WIN32
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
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
    if (ec)
    {
        return std::nullopt;
    }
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

/// Whether @a program lies in a folder with exactly the name @a folder.
bool isNamedUnder(const fs::path& program, const fs::path& folder)
{
#ifdef _WIN32
    const std::wstring name = folder.native() + L'\\';
    const std::wstring start = program.native().substr(0, name.size());
    return ::CompareStringOrdinal(start.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
    const std::string name = folder.native() + '/';
    return program.native().compare(0, name.size(), name) == 0;
#endif
}

/// Whether @a folder is one of @a others or lies in one, also by way of a link or a short
/// name.
bool isInOneOf(const fs::path& folder, const std::vector<fs::path>& others)
{
    const auto whole = [](const fs::path& path)
    {
        std::error_code ec;
        const fs::path real = fs::weakly_canonical(path, ec);
        return ec ? path : real;
    };
    const fs::path inside = whole(folder) / "app";
    return std::any_of(others.begin(), others.end(), [&](const fs::path& other)
                       { return isNamedUnder(inside, whole(other)); });
}

// ----------------------------------------------------------------- one verb

/// The folders and the host of one call.
class SetupRun
{
public:
    SetupRun(const fs::path& outer, const SetupHost& host)
        : m_outer(outer), m_app(outer / "app"), m_old(withSuffix(m_app, ".old")), m_host(host),
          m_mark(readSetAsideMark(outer, host.patience))
    {
    }

    SetupExit setAside();
    SetupExit goBack();
    SetupExit carryBack();
    SetupExit removeInstall();

private:
    bool rename(const fs::path& from, const fs::path& to)
    {
        m_host.beforeChange();
        return !renamePatiently(from, to, m_host.patience);
    }
    bool writeMark(SetAsideMark mark)
    {
        m_host.beforeChange();
        const bool isWritten = writeSetAsideMark(m_outer, mark, m_host.installer());
        m_mark = isWritten ? mark : m_mark;
        return isWritten;
    }
    bool clearMark()
    {
        if (m_mark == SetAsideMark::None)
        {
            return true;
        }
        m_host.beforeChange();
        const bool isCleared = clearSetAsideMark(m_outer, m_host.patience);
        m_mark = isCleared ? SetAsideMark::None : m_mark;
        return isCleared;
    }
    /// Makes an `app` that holds only the note, or puts the note in the one there.
    bool prepareApp()
    {
        m_host.beforeChange();
        std::error_code ec;
        fs::create_directories(m_app, ec);
        m_host.beforeChange();
        return noteAsVestiges(m_app);
    }
    fs::path nextKept() const { return nextNumberedPath(withSuffix(m_app, ".old-kept-")); }

    bool isAnothersWork() const;
    SetupExit whyRunning() const;
    std::vector<CarrySource> planOldFolders(const fs::path& compareWith) const;
    bool isHalfMade() const;
    void refuse();
    SetupExit moveToOld();
    SetupExit keepHalfMade();
    SetupExit putAppAway();
    bool keepManifest(const fs::path& from, const fs::path& tempDir);

    fs::path m_outer;
    fs::path m_app;
    fs::path m_old;
    const SetupHost& m_host;
    SetAsideMark m_mark;
    StopSignal m_neverStopped;
};

/// Whether the mark, and so the folders, are those of another installer that still runs.
bool SetupRun::isAnothersWork() const
{
    const bool isAnothers = isAnotherSetupAtWork(m_outer, m_host.installer(), m_host.isRunning);
    if (isAnothers)
    {
        Logger::warning("Setup: another setup of Vestige is at work in this folder");
    }
    return isAnothers;
}

/// Done when nothing runs from `app` or `app.old`.
SetupExit SetupRun::whyRunning() const
{
    const std::optional<bool> fromApp = m_host.runsFrom(m_app);
    const std::optional<bool> fromOld = m_host.runsFrom(m_old);
    if (!fromApp || !fromOld)
    {
        return SetupExit::Failed;
    }
    return *fromApp || *fromOld ? SetupExit::Running : SetupExit::Done;
}

std::vector<CarrySource> SetupRun::planOldFolders(const fs::path& compareWith) const
{
    std::vector<CarrySource> sources;
    for (const fs::path& folder : previousInstalls(m_app))
    {
        sources.push_back({folder, planCarry(folder, compareWith, m_neverStopped)});
    }
    return sources;
}

/// Whether `app` is what a cut-off install copied, not a version. When it is
/// whole it is the newest version whatever the mark says: the user may have
/// started it since.
bool SetupRun::isHalfMade() const
{
    if (!isVestigeFolder(m_app) || isCompleteInstall(m_app))
    {
        return false;
    }
    // With the mark of an earlier version and no app.old, `app` is that version:
    // not yet moved, or back.
    return m_mark == SetAsideMark::FirstInstall
           || (m_mark == SetAsideMark::EarlierVersion && isVersionFolder(m_old))
           || isVestigesNote(m_app / VESTIGE_FOLDER_NOTE_NAME)
           // What the update helper could not delete when it had to leave the version in
           // app.old. Setup and the updater put no version here without its manifest.
           || (!readManifest(m_app) && isCompleteInstall(m_old));
}

/// Ends a setAside() that did not move `app`: no mark, or goBack() would undo an
/// earlier run. The note keeps a half-made `app` known as Vestige's.
void SetupRun::refuse()
{
    // Going back can only help then: it brings app.old back, once nothing of
    // another's has the name app.
    const bool isOldAllThereIs = m_mark == SetAsideMark::EarlierVersion && isVersionFolder(m_old)
                                 && !isVestigeFolder(m_app);
    if (!isTaken(m_app) || isFreeFolder(m_app) || isOldAllThereIs)
    {
        return;
    }
    if (isHalfMade())
    {
        m_host.beforeChange();
        if (!noteAsVestiges(m_app))
        {
            return;
        }
    }
    clearMark();
}

/// `app` is a whole version. An older one makes room for it first.
SetupExit SetupRun::moveToOld()
{
    const bool hadOld = isTaken(m_old);
    const fs::path kept = nextKept();
    if (hadOld)
    {
        m_host.beforeChange();
        const std::error_code ec = renamePatiently(m_old, kept, m_host.patience);
        if (ec)
        {
            return exitForRename(ec);
        }
    }
    // Before the rename: until then going back finds no app.old and does nothing.
    SetupExit result = SetupExit::Failed;
    if (writeMark(SetAsideMark::EarlierVersion))
    {
        m_host.beforeChange();
        result = exitForRename(renamePatiently(m_app, m_old, m_host.patience));
        if (result == SetupExit::Done)
        {
            result = whyRunning();  // it may have been started a moment ago
            if (result == SetupExit::Done && prepareApp())
            {
                return result;
            }
            result = result == SetupExit::Done ? SetupExit::Failed : result;
            removeIfFree(m_app);
            if (!rename(m_old, m_app))
            {
                return SetupExit::Failed;  // the mark stays, and going back finishes this
            }
        }
    }
    // The mark first: with it, an older app.old would be the one to go back to.
    const bool isBack = clearMark() && (!hadOld || rename(kept, m_old));
    return isBack ? result : SetupExit::Failed;
}

SetupExit SetupRun::keepHalfMade()
{
    if (!writeMark(isVersionFolder(m_old) ? SetAsideMark::EarlierVersion
                                          : SetAsideMark::FirstInstall))
    {
        return SetupExit::Failed;
    }
    m_host.beforeChange();
    noteAsVestiges(m_app);
    const fs::path kept = nextKept();
    m_host.beforeChange();
    SetupExit result = exitForRename(renamePatiently(m_app, kept, m_host.patience));
    if (result == SetupExit::Done)
    {
        result = whyRunning();
        if (result == SetupExit::Done && prepareApp())
        {
            return result;
        }
        result = result == SetupExit::Done ? SetupExit::Failed : result;
        removeIfFree(m_app);
        if (!rename(kept, m_app))
        {
            return SetupExit::Failed;
        }
    }
    return result;
}

SetupExit SetupRun::setAside()
{
    if (m_mark == SetAsideMark::Unknown)
    {
        return SetupExit::Failed;
    }
    if (isAnothersWork())
    {
        return SetupExit::Running;  // its mark and its folders stay as they are
    }
    if (const std::optional<fs::path> other = whatIsNotVestiges(m_outer))
    {
        Logger::warning("Setup: " + nameForLog(*other) + " is not known to be Vestige's");
        refuse();
        return SetupExit::NotVestige;
    }
    SetupExit result = whyRunning();
    if (result == SetupExit::Done && isUpdating(m_app))
    {
        result = SetupExit::Running;
    }
    if (result != SetupExit::Done)
    {
        refuse();
        return result;
    }
    m_host.beforeChange();
    removeIfFree(m_app);
    removeIfFree(m_old);
    if (isTaken(m_app))
    {
        result = isHalfMade() ? keepHalfMade() : moveToOld();
        if (result != SetupExit::Done)
        {
            refuse();
        }
        return result;
    }
    const bool wasMarked = m_mark != SetAsideMark::None;
    if (writeMark(isVersionFolder(m_old) ? SetAsideMark::EarlierVersion
                                         : SetAsideMark::FirstInstall)
        && prepareApp())
    {
        return SetupExit::Done;
    }
    removeIfFree(m_app);
    if (!wasMarked)
    {
        clearMark();
    }
    return SetupExit::Failed;
}

/// Makes room for the earlier version. Deletes `app`, later, only when all it holds
/// is shipped; otherwise it is kept, and its files are carried later.
SetupExit SetupRun::putAppAway()
{
    if (!isVestigeFolder(m_app))
    {
        return SetupExit::NotVestige;
    }
    const CarryPlan plan = planCarry(m_app, m_old, m_neverStopped);
    const bool hadNote = isVestigesNote(m_app / VESTIGE_FOLDER_NOTE_NAME);
    m_host.beforeChange();
    noteAsVestiges(m_app);
    const bool isAllShipped = plan.complete && plan.userFiles.empty() && plan.links.empty();
    const fs::path away =
        isAllShipped ? nextNumberedPath(withSuffix(m_app, ".old-done-")) : nextKept();
    if (!rename(m_app, away))
    {
        return SetupExit::Failed;
    }
    const SetupExit running = whyRunning();  // it may have been started a moment ago
    if (running != SetupExit::Done)
    {
        if (!rename(away, m_app))
        {
            return SetupExit::Failed;
        }
        if (!hadNote)
        {
            m_host.beforeChange();
            removeNote(m_app);
        }
    }
    return running;
}

SetupExit SetupRun::goBack()
{
    if (m_mark == SetAsideMark::None || m_mark == SetAsideMark::Foreign)
    {
        return SetupExit::Done;
    }
    if (m_mark == SetAsideMark::Unknown)
    {
        return SetupExit::Failed;
    }
    if (isAnothersWork())
    {
        return SetupExit::Running;
    }
    const bool hasOld = isVersionFolder(m_old);
    if (m_mark == SetAsideMark::EarlierVersion && isTaken(m_old) && !hasOld)
    {
        return SetupExit::Failed;  // it was a version when the mark was written
    }
    const bool isMatching = hasOld == (m_mark == SetAsideMark::EarlierVersion);
    if (isMatching)
    {
        const SetupExit running = whyRunning();
        if (running != SetupExit::Done)
        {
            return running;
        }
        if (isTaken(m_app))
        {
            const SetupExit away = putAppAway();
            if (away != SetupExit::Done)
            {
                return away;
            }
        }
        // Back before the delete below, which may be slow or cut off.
        if (hasOld && !rename(m_old, m_app))
        {
            return SetupExit::Failed;
        }
    }
    if (isCompleteInstall(m_app))
    {
        m_host.beforeChange();
        removeNote(m_app);
    }
    if (!clearMark())
    {
        return SetupExit::Failed;
    }
    const bool isDeleted =
        !isMatching || deleteDoneFolders(m_app, m_neverStopped, m_host.beforeChange);
    removeIfEmpty(m_outer);
    return isDeleted ? SetupExit::Done : SetupExit::FolderLeft;
}

SetupExit SetupRun::carryBack()
{
    if (isAnothersWork() || !isVestigeFolder(m_app))
    {
        return SetupExit::Failed;
    }
    const bool isWhole = isCompleteInstall(m_app);
    m_host.beforeChange();
    if (isWhole)
    {
        removeNote(m_app);  // it is no half-made copy any more, and never becomes one again
    }
    else if (!noteAsVestiges(m_app))
    {
        return SetupExit::Failed;
    }
    const fs::path tempDir = unfinishedCopiesDir(m_app);
    std::vector<CarrySource> sources = planOldFolders(m_app);
    m_host.beforeChange();
    carryUserFiles(sources, m_app, tempDir, m_neverStopped);
    bool hasArrived = true;
    for (const CarrySource& source : sources)
    {
        m_host.beforeChange();
        hasArrived = moveLinks(source, m_app) && source.hasArrived && hasArrived;
    }
    m_host.beforeChange();
    deleteTree(tempDir, m_neverStopped);
    if (!clearMark() || !isWhole)
    {
        return SetupExit::Failed;
    }
    return hasArrived ? SetupExit::Done : SetupExit::FilesNotCopied;
}

/// Copies the manifest of @a from into `app`, unless `app` has one, or a file of the
/// user's with that name.
bool SetupRun::keepManifest(const fs::path& from, const fs::path& tempDir)
{
    const fs::path target = m_app / RELEASE_MANIFEST_NAME;
    if (isTaken(target))
    {
        return true;
    }
    m_host.beforeChange();
    return copyFile(from / RELEASE_MANIFEST_NAME, tempDir / "unfinished", target, m_neverStopped);
}

SetupExit SetupRun::removeInstall()
{
    // After setAside() `app` holds the note and, where an earlier call was cut off,
    // files of the user's. With a program in it, it is a version, or half of one.
    if ((m_mark != SetAsideMark::FirstInstall && m_mark != SetAsideMark::EarlierVersion)
        || isAnothersWork() || (isTaken(m_app) && !isVestigeFolder(m_app)) || isTaken(m_app / "vestige.exe")
        || !prepareApp())
    {
        return SetupExit::Failed;
    }
    const std::vector<fs::path> oldFolders = previousInstalls(m_app);
    const auto newestWithManifest =
        std::find_if(oldFolders.begin(), oldFolders.end(), [](const fs::path& folder)
                     { return readManifest(folder).has_value(); });
    const bool hasManifest = newestWithManifest != oldFolders.end();

    // A folder without a manifest is compared with one that has it.
    std::vector<CarrySource> sources = planOldFolders(hasManifest ? *newestWithManifest : m_app);
    const fs::path tempDir = unfinishedCopiesDir(m_app);
    m_host.beforeChange();
    carryUserFiles(sources, m_app, tempDir, m_neverStopped);
    bool isOldLeft = false;
    for (CarrySource& source : sources)
    {
        m_host.beforeChange();
        source.hasArrived = moveLinks(source, m_app) && source.hasArrived;
        isOldLeft = isOldLeft || !source.hasArrived;
    }

    // By the manifest the next install knows which of the files left here are changed
    // ones of an earlier version. Nothing is deleted before it is there.
    const bool isManifestKept = !hasManifest || (isFreeFolder(m_app) && !isOldLeft)
                                || keepManifest(*newestWithManifest, tempDir);
    m_host.beforeChange();
    deleteTree(tempDir, m_neverStopped);
    if (!isManifestKept)
    {
        return SetupExit::Failed;
    }
    if (isVersionFolder(m_app))
    {
        m_host.beforeChange();
        removeNote(m_app);
    }

    bool isDeleted = true;
    for (const CarrySource& source : sources)
    {
        if (source.hasArrived)
        {
            m_host.beforeChange();
            isDeleted = renameToDone(source.folder, m_app, m_host.patience) && isDeleted;
        }
    }
    isDeleted = deleteDoneFolders(m_app, m_neverStopped, m_host.beforeChange) && isDeleted;
    for (const fs::path& folder : updaterFolders(m_app))
    {
        if (isVestigeFolder(folder))
        {
            m_host.beforeChange();
            deleteTree(folder, m_neverStopped);
            isDeleted = !isTaken(folder) && isDeleted;
        }
    }
    isDeleted = clearMark() && isDeleted;
    removeIfFree(m_app);
    removeIfEmpty(m_outer);

    if (isOldLeft)
    {
        return SetupExit::FilesNotCopied;
    }
    if (!isDeleted)
    {
        return SetupExit::FolderLeft;
    }
    return isTaken(m_app) ? SetupExit::FilesLeft : SetupExit::Done;
}

}  // namespace

std::optional<bool> anyProcessRunsFrom(const fs::path& folder)
{
    const std::optional<std::vector<fs::path>> programs = runningPrograms();
    if (!programs)
    {
        return std::nullopt;
    }
    std::set<fs::path> checked;
    for (const fs::path& program : *programs)
    {
        // Windows goes on giving the name from before a rename.
        if (isNamedUnder(program, folder))
        {
            return true;
        }
        // It may also give a short name (VESTIG~1) or another drive letter, so
        // the folders themselves are compared too.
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

std::vector<fs::path> foldersOfTheSystem()
{
    std::vector<fs::path> folders;
#ifdef _WIN32
    for (const KNOWNFOLDERID& id : {FOLDERID_ProgramFiles, FOLDERID_ProgramFilesX86, FOLDERID_Windows})
    {
        PWSTR path = nullptr;
        if (SUCCEEDED(::SHGetKnownFolderPath(id, 0, nullptr, &path)))
        {
            folders.emplace_back(path);
        }
        ::CoTaskMemFree(path);
    }
#endif
    return folders;
}

std::optional<fs::path> whatIsNotVestiges(const fs::path& outer)
{
    if (readSetAsideMark(outer) == SetAsideMark::Foreign)
    {
        return outer / SET_ASIDE_MARKER_NAME;
    }
    const fs::path app = outer / "app";
    if (isTaken(app) && !isVestigeFolder(app))
    {
        return app;
    }
    const std::vector<fs::path> others = unprovenFolders(app);
    return others.empty() ? std::nullopt : std::make_optional(others.front());
}

SetupExit setAside(const fs::path& outer, const SetupHost& host)
{
    return SetupRun(outer, host).setAside();
}

SetupExit goBack(const fs::path& outer, const SetupHost& host)
{
    return SetupRun(outer, host).goBack();
}

SetupExit carryBack(const fs::path& outer, const SetupHost& host)
{
    return SetupRun(outer, host).carryBack();
}

SetupExit removeInstall(const fs::path& outer, const SetupHost& host)
{
    return SetupRun(outer, host).removeInstall();
}

SetupExit rehearse(const fs::path& outer, const SetupHost& host)
{
    // An install that is there already can always be repaired and removed.
    if (!isVestigeFolder(outer / "app") && isInOneOf(outer, host.systemFolders()))
    {
        Logger::warning("Setup: " + nameForLog(outer) + " is a folder of the system");
        return SetupExit::SystemFolder;
    }
    const SetupExit result = setAside(outer, host);
    const SetAsideMark mark = readSetAsideMark(outer);
    const bool isAside = result == SetupExit::Done
                         || (result == SetupExit::Failed
                             && (mark == SetAsideMark::FirstInstall
                                 || mark == SetAsideMark::EarlierVersion));
    if (!isAside)
    {
        return result;
    }
    const SetupExit back = goBack(outer, host);
    // FolderLeft: an empty app, which the next start of Vestige or its setup clears away.
    return back == SetupExit::Done || back == SetupExit::FolderLeft ? result
                                                                   : SetupExit::NotPutBack;
}

SetupExit runSetupVerb(std::string_view verb, const fs::path& outer, const SetupHost& host)
{
    if (!outer.is_absolute()
        || outer.native().find(fs::path::value_type('"')) != fs::path::string_type::npos)
    {
        return SetupExit::Failed;
    }
    if (!host.hasTurn())
    {
        // The callers of these two take only Failed for "not finished".
        return verb == "remove" || verb == "carry" ? SetupExit::Failed : SetupExit::Running;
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
        if (verb == "rehearse")
        {
            return rehearse(folder, host);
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
            return carryBack(folder, host);
        }
        if (verb == "remove")
        {
            return removeInstall(folder, host);
        }
    }
    catch (const std::exception&)
    {
        return SetupExit::Failed;
    }
    return SetupExit::Failed;
}

}  // namespace Vestige::Update
