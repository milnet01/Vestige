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

// ----------------------------------------------------------------- one verb

/// The folders and the host of one call.
class SetupRun
{
public:
    SetupRun(const fs::path& outer, const SetupHost& host)
        : m_outer(outer), m_app(outer / "app"), m_old(withSuffix(m_app, ".old")), m_host(host)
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
        return writeSetAsideMark(m_outer, mark);
    }
    bool clearMark()
    {
        if (readSetAsideMark(m_outer) == SetAsideMark::None)
        {
            return true;
        }
        m_host.beforeChange();
        return clearSetAsideMark(m_outer, m_host.patience);
    }
    fs::path nextKept() const { return nextNumberedPath(withSuffix(m_app, ".old-kept-")); }

    /// Vestige runs from `app` or `app.old`. Empty when that cannot be told.
    std::optional<bool> isRunning() const;
    SetupExit whyNotNow() const;
    std::vector<fs::path> ownPreviousInstalls() const;
    bool hasForeignFolder() const;
    bool isHalfMade() const;
    void refuse();
    SetupExit moveToOld();
    SetupExit keepHalfMade();
    bool putAppAway();
    bool deleteDoneFolders();
    bool keepManifest(const fs::path& from);

    fs::path m_outer;
    fs::path m_app;
    fs::path m_old;
    const SetupHost& m_host;
    StopSignal m_neverStopped;
};

std::optional<bool> SetupRun::isRunning() const
{
    const std::optional<bool> fromApp = m_host.runsFrom(m_app);
    const std::optional<bool> fromOld = m_host.runsFrom(m_old);
    if (!fromApp || !fromOld)
    {
        return std::nullopt;
    }
    return *fromApp || *fromOld;
}

/// Done when the folders may be renamed now.
SetupExit SetupRun::whyNotNow() const
{
    const std::optional<bool> running = isRunning();
    if (!running)
    {
        return SetupExit::Failed;
    }
    return *running || isUpdating(m_app) ? SetupExit::Running : SetupExit::Done;
}

std::vector<fs::path> SetupRun::ownPreviousInstalls() const
{
    std::vector<fs::path> folders = previousInstalls(m_app);
    folders.erase(std::remove_if(folders.begin(), folders.end(), isForeign), folders.end());
    return folders;
}

/// `app.old` or an `app.old-kept-<n>` that somebody else made.
bool SetupRun::hasForeignFolder() const
{
    const std::vector<fs::path> kept = numberedFolders(withSuffix(m_app, ".old-kept-"));
    return isForeign(m_old) || std::any_of(kept.begin(), kept.end(), isForeign);
}

/// Whether `app` is what a cut-off install copied, not a version. When it is
/// whole it is the newest version whatever the mark says: the user may have
/// started it since.
bool SetupRun::isHalfMade() const
{
    if (isCompleteInstall(m_app))
    {
        return false;
    }
    switch (readSetAsideMark(m_outer))
    {
    case SetAsideMark::FirstInstall:
        return true;
    case SetAsideMark::EarlierVersion:
        // Without app.old, `app` is the earlier version: not yet moved, or back.
        return isVersionFolder(m_old);
    case SetAsideMark::Foreign:
    case SetAsideMark::Unknown:
    case SetAsideMark::None:
        break;
    }
    // A refusal deletes the mark, and leaves the note or a previous version.
    return isPlainFile(m_app / VESTIGE_FOLDER_NOTE_NAME)
           || (!isVestigeFolder(m_app) && !ownPreviousInstalls().empty());
}

/// Ends a setAside() that did not move `app`: no mark, or goBack() would undo an
/// earlier run. The note keeps a half-made `app` known as Vestige's.
void SetupRun::refuse()
{
    if (!isTaken(m_app))
    {
        return;  // going back can only help: it brings app.old back
    }
    if (isRealFolder(m_app) && isHalfMade())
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
            if (isRunning() == false)
            {
                return SetupExit::Done;
            }
            result = SetupExit::Running;  // started a moment ago
            if (!rename(m_old, m_app))
            {
                return result;  // the mark stays, and going back finishes this
            }
        }
    }
    // The mark first: with it, an older app.old would be the one to go back to.
    if (clearMark() && hadOld)
    {
        rename(kept, m_old);
    }
    return result;
}

SetupExit SetupRun::keepHalfMade()
{
    m_host.beforeChange();
    if (!noteAsVestiges(m_app)
        || !writeMark(isVersionFolder(m_old) ? SetAsideMark::EarlierVersion
                                             : SetAsideMark::FirstInstall))
    {
        return SetupExit::Failed;
    }
    const fs::path kept = nextKept();
    m_host.beforeChange();
    const SetupExit result = exitForRename(renamePatiently(m_app, kept, m_host.patience));
    if (result == SetupExit::Done && isRunning() != false)
    {
        rename(kept, m_app);
        return SetupExit::Running;
    }
    return result;
}

SetupExit SetupRun::setAside()
{
    const SetAsideMark mark = readSetAsideMark(m_outer, m_host.patience);
    if (mark == SetAsideMark::Foreign || mark == SetAsideMark::Unknown)
    {
        return mark == SetAsideMark::Foreign ? SetupExit::NotVestige : SetupExit::Failed;
    }
    const bool isBlocked = hasForeignFolder();
    if (!isBlocked)
    {
        removeIfEmpty(m_app);
    }
    const bool hasApp = isTaken(m_app);
    const bool isOurs = !hasApp || isVestigeFolder(m_app) || (isRealFolder(m_app) && isHalfMade());
    if (!isOurs || isBlocked)
    {
        refuse();
        return SetupExit::NotVestige;
    }
    SetupExit result = whyNotNow();
    if (result == SetupExit::Done && hasApp)
    {
        result = isHalfMade() ? keepHalfMade() : moveToOld();
    }
    else if (result == SetupExit::Done)
    {
        const bool isMarked = writeMark(isVersionFolder(m_old) ? SetAsideMark::EarlierVersion
                                                               : SetAsideMark::FirstInstall);
        result = isMarked ? SetupExit::Done : SetupExit::Failed;
    }
    if (result != SetupExit::Done)
    {
        refuse();
    }
    return result;
}

/// Makes room for the earlier version. Deletes `app` only when all it holds is
/// shipped; otherwise it is kept, and its files are carried later.
bool SetupRun::putAppAway()
{
    const CarryPlan plan = planCarry(m_app, m_old, m_neverStopped);
    m_host.beforeChange();
    if (!noteAsVestiges(m_app))
    {
        return false;
    }
    if (!plan.complete || !plan.userFiles.empty() || !plan.links.empty())
    {
        return rename(m_app, nextKept());
    }
    return rename(m_app, nextNumberedPath(withSuffix(m_app, ".old-done-")));
}

/// Deletes the `app.old-done-<n>` that are Vestige's. False when one stays.
bool SetupRun::deleteDoneFolders()
{
    bool isGone = true;
    for (const fs::path& folder : numberedFolders(withSuffix(m_app, ".old-done-")))
    {
        if (isVestigeFolder(folder))
        {
            m_host.beforeChange();
            deleteTree(folder, m_neverStopped);
            isGone = isGone && !isTaken(folder);
        }
    }
    return isGone;
}

SetupExit SetupRun::goBack()
{
    const SetAsideMark mark = readSetAsideMark(m_outer, m_host.patience);
    if (mark == SetAsideMark::None || mark == SetAsideMark::Foreign)
    {
        return SetupExit::Done;
    }
    if (mark == SetAsideMark::Unknown)
    {
        return SetupExit::Failed;
    }
    const bool hasOld = isVersionFolder(m_old);
    const bool isMatching = hasOld == (mark == SetAsideMark::EarlierVersion);
    if (isMatching)
    {
        if (isRunning() == true)
        {
            return SetupExit::Running;
        }
        if (isTaken(m_app) && (!isRealFolder(m_app) || !putAppAway()))
        {
            return SetupExit::Failed;
        }
        // Back before the delete below, which may be slow or cut off.
        if (hasOld && !rename(m_old, m_app))
        {
            return SetupExit::Failed;
        }
    }
    const bool isCleared = clearMark();
    if (isMatching)
    {
        deleteDoneFolders();
    }
    removeIfEmpty(m_outer);
    return isCleared ? SetupExit::Done : SetupExit::Failed;
}

SetupExit SetupRun::carryBack()
{
    if (!isRealFolder(m_app))
    {
        return SetupExit::Failed;
    }
    const fs::path tempDir = unfinishedCopiesDir(m_app);
    bool isComplete = true;
    for (const fs::path& old : ownPreviousInstalls())
    {
        const CarryPlan plan = planCarry(old, m_app, m_neverStopped);
        m_host.beforeChange();
        isComplete =
            carryUserFiles(plan, old, m_app, tempDir, m_neverStopped).complete && isComplete;
        m_host.beforeChange();
        isComplete = moveLinks(plan, old, m_app) && isComplete;
    }
    m_host.beforeChange();
    deleteTree(tempDir, m_neverStopped);
    if (!isVestigeFolder(m_app))
    {
        noteAsVestiges(m_app);  // called on a half-made copy: without the mark only this tells
    }
    return clearMark() && isComplete ? SetupExit::Done : SetupExit::Failed;
}

/// Copies the manifest of @a from into `app`, unless `app` has one.
bool SetupRun::keepManifest(const fs::path& from)
{
    const fs::path target = m_app / RELEASE_MANIFEST_NAME;
    if (isTaken(target))
    {
        return true;
    }
    m_host.beforeChange();
    std::error_code ec;
    fs::create_directories(m_app, ec);
    return fs::copy_file(from / RELEASE_MANIFEST_NAME, target, ec) && !ec;
}

SetupExit SetupRun::removeInstall()
{
    const SetAsideMark mark = readSetAsideMark(m_outer, m_host.patience);
    if ((mark != SetAsideMark::FirstInstall && mark != SetAsideMark::EarlierVersion)
        || (isTaken(m_app) && !isRealFolder(m_app)))
    {
        return SetupExit::Failed;
    }
    const std::vector<fs::path> oldFolders = ownPreviousInstalls();
    const auto newestWithManifest =
        std::find_if(oldFolders.begin(), oldFolders.end(), [](const fs::path& folder)
                     { return isPlainFile(folder / RELEASE_MANIFEST_NAME); });
    const bool hasManifest = newestWithManifest != oldFolders.end();

    // Every plan first: a folder without a manifest is compared with another
    // one, and moving the links below changes the folders.
    std::vector<CarryPlan> plans;
    for (const fs::path& old : oldFolders)
    {
        plans.push_back(planCarry(old, hasManifest ? *newestWithManifest : m_app, m_neverStopped));
    }
    const fs::path tempDir = unfinishedCopiesDir(m_app);
    std::vector<bool> hasArrived;
    for (std::size_t i = 0; i < oldFolders.size(); ++i)
    {
        m_host.beforeChange();
        const bool filesArrived =
            carryUserFiles(plans[i], oldFolders[i], m_app, tempDir, m_neverStopped).complete;
        m_host.beforeChange();
        hasArrived.push_back(moveLinks(plans[i], oldFolders[i], m_app) && filesArrived);
    }

    // What the next install needs to know what is left here.
    const bool isFileMissing =
        std::find(hasArrived.begin(), hasArrived.end(), false) != hasArrived.end();
    if (hasManifest && (isTaken(m_app) || isFileMissing) && !keepManifest(*newestWithManifest))
    {
        hasArrived[static_cast<std::size_t>(newestWithManifest - oldFolders.begin())] = false;
    }
    else if (!hasManifest && isTaken(m_app))
    {
        noteAsVestiges(m_app);
    }

    bool isOldLeft = false;
    bool isDeleted = true;
    for (std::size_t i = 0; i < oldFolders.size(); ++i)
    {
        isOldLeft = isOldLeft || !hasArrived[i];
        if (hasArrived[i])
        {
            m_host.beforeChange();
            isDeleted = renameToDone(oldFolders[i], m_app, m_host.patience) && isDeleted;
        }
    }
    isDeleted = deleteDoneFolders() && isDeleted;
    for (const fs::path& folder : updaterFolders(m_app))
    {
        m_host.beforeChange();
        deleteTree(folder, m_neverStopped);
    }
    isDeleted = clearMark() && isDeleted;
    removeIfEmpty(m_app);
    removeIfEmpty(m_outer);

    if (isOldLeft)
    {
        return SetupExit::FilesNotCopied;
    }
    if (isTaken(m_app))
    {
        return SetupExit::FilesLeft;
    }
    return isDeleted ? SetupExit::Done : SetupExit::Failed;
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

SetupExit runSetupVerb(std::string_view verb, const fs::path& outer, const SetupHost& host)
{
    if (!outer.is_absolute()
        || outer.native().find(fs::path::value_type('"')) != fs::path::string_type::npos)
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
