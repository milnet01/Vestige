// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_folders.cpp
/// @brief Naming, finding and deleting the folders beside a Windows install.
#include "update/update_folders.h"

#include "core/logger.h"
#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "update/update_version.h"
#include "utils/atomic_write.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

constexpr const char* PROGRAM_NAME = "vestige.exe";
constexpr const char* FIRST_INSTALL_LINE = "earlier version: none";
constexpr const char* EARLIER_VERSION_LINE = "earlier version: app.old";

constexpr const char* INSTALLER_LINE_START = "installer: ";
/// What a note says. The update helper's script writes the second one.
constexpr const char* NOTE_TEXTS[] = {"Vestige's setup made this folder and may delete it.",
                                      "Vestige's update made this folder and may delete it."};

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

/// The note without its line end; empty where the file is not a plain one.
std::string readNote(const fs::path& file)
{
    const std::string text = isPlainFile(file) ? readFile(file) : std::string();
    return text.substr(0, text.find_last_not_of("\r\n") + 1);
}

SetAsideMark markFromText(const std::string& text)
{
    const std::string_view firstLine = std::string_view(text).substr(0, text.find_first_of("\r\n"));
    if (firstLine == FIRST_INSTALL_LINE)
    {
        return SetAsideMark::FirstInstall;
    }
    return firstLine == EARLIER_VERSION_LINE ? SetAsideMark::EarlierVersion : SetAsideMark::Foreign;
}

/// Whether the updater names a folder `<install>.update-<ending>`: for a version, for
/// unfinishedCopiesDir(), and "failed" while its script puts the old version back.
bool isUpdaterEnding(const std::string& ending)
{
    constexpr std::string_view COPIES = "carry-";
    if (std::string_view(ending).substr(0, COPIES.size()) == COPIES)
    {
        return ending.size() > COPIES.size()
               && ending.find_first_not_of("0123456789", COPIES.size()) == std::string::npos;
    }
    return ending == "failed" || parseVersion(ending).has_value();
}

}  // namespace

fs::path withSuffix(fs::path path, const std::string& suffix)
{
    path += suffix;
    return path;
}

bool startsWithName(const fs::path::string_type& name, const fs::path::string_type& start)
{
#ifdef _WIN32
    return name.size() >= start.size()
           && ::CompareStringOrdinal(name.c_str(), static_cast<int>(start.size()), start.c_str(),
                                     static_cast<int>(start.size()), TRUE) == CSTR_EQUAL;
#else
    return name.compare(0, start.size(), start) == 0;
#endif
}

bool isInstallersFolder(const fs::path& installDir)
{
    const fs::path::string_type name = installDir.filename().native();
    const fs::path::string_type app = fs::path("app").native();
    return name.size() == app.size() && startsWithName(name, app);
}

bool tryFor(std::chrono::milliseconds patience, const std::function<bool()>& attempt)
{
    constexpr std::chrono::milliseconds PAUSE{100};
    const auto end = std::chrono::steady_clock::now() + patience;
    while (!attempt())
    {
        if (std::chrono::steady_clock::now() >= end)
        {
            return false;
        }
        std::this_thread::sleep_for(PAUSE);
    }
    return true;
}

std::error_code renamePatiently(const fs::path& from, const fs::path& to,
                                std::chrono::milliseconds patience)
{
    std::error_code ec;
    tryFor(patience, [&]
    {
        fs::rename(from, to, ec);
        return !ec;
    });
    return ec;
}

bool isRealFolder(const fs::path& path)
{
    std::error_code ec;
    return fs::symlink_status(path, ec).type() == fs::file_type::directory;
}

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

std::string nameForLog(const fs::path& path)
{
    try
    {
        return path.generic_u8string();
    }
    catch (const std::exception&)
    {
        return "(a name that cannot be shown)";  // not valid Unicode, which Windows allows
    }
}

// ------------------------------------------------------------ whose, how whole

std::optional<ReleaseManifest> readManifest(const fs::path& folder)
{
    const fs::path file = folder / RELEASE_MANIFEST_NAME;
    if (!isPlainFile(file))
    {
        return std::nullopt;
    }
    ReleaseManifest manifest = parseReleaseManifest(readFile(file));
    return manifest.empty() ? std::nullopt : std::make_optional(std::move(manifest));
}

bool isVestigesNote(const fs::path& file)
{
    return file.filename() == VESTIGE_FOLDER_NOTE_NAME
           && std::find(std::begin(NOTE_TEXTS), std::end(NOTE_TEXTS), readNote(file))
                  != std::end(NOTE_TEXTS);
}

bool isLeftByGoingBack(const fs::path& folder)
{
    return isRealFolder(folder) && !isTaken(folder / PROGRAM_NAME)
           && readNote(folder / VESTIGE_FOLDER_NOTE_NAME) == NOTE_TEXTS[1];
}

bool isVersionFolder(const fs::path& folder)
{
    if (!isRealFolder(folder))
    {
        return false;
    }
    const std::optional<ReleaseManifest> manifest = readManifest(folder);
    return isPlainFile(folder / PROGRAM_NAME) || (manifest && manifest->count(PROGRAM_NAME) > 0);
}

bool isFreeFolder(const fs::path& folder)
{
    if (!isRealFolder(folder))
    {
        return false;
    }
    std::error_code ec;
    fs::directory_iterator it(folder, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        if (!isVestigesNote(it->path()))
        {
            return false;
        }
    }
    return !ec;
}

bool isVestigeFolder(const fs::path& folder)
{
    return isVersionFolder(folder) || isFreeFolder(folder)
           || (isRealFolder(folder) && isVestigesNote(folder / VESTIGE_FOLDER_NOTE_NAME));
}

std::vector<fs::path> unprovenFolders(const fs::path& installDir)
{
    std::vector<fs::path> named = numberedFolders(withSuffix(installDir, ".old-kept-"));
    const fs::path latest = withSuffix(installDir, ".old");
    if (isTaken(latest))
    {
        named.insert(named.begin(), latest);
    }
    named.erase(std::remove_if(named.begin(), named.end(), isVestigeFolder), named.end());
    return named;
}

bool noteAsVestiges(const fs::path& folder)
{
    const fs::path note = folder / VESTIGE_FOLDER_NOTE_NAME;
    if (isTaken(note))
    {
        return isVestigesNote(note);
    }
    std::ofstream(note) << NOTE_TEXTS[0] << '\n';
    if (isVestigesNote(note))
    {
        return true;
    }
    std::error_code ec;
    fs::remove(note, ec);  // a full disk
    return false;
}

void removeNote(const fs::path& folder)
{
    const fs::path note = folder / VESTIGE_FOLDER_NOTE_NAME;
    if (isVestigesNote(note))
    {
        std::error_code ec;
        fs::remove(note, ec);
    }
}

bool isCompleteInstall(const fs::path& folder)
{
    const std::optional<ReleaseManifest> manifest = readManifest(folder);
    // A manifest that was itself cut off lists too few files.
    return manifest && manifest->count(PROGRAM_NAME) > 0
           && std::all_of(manifest->begin(), manifest->end(), [&folder](const auto& entry)
                          { return isPlainFile(folder / fs::u8path(entry.first)); });
}

// ------------------------------------------------------------------- the mark

SetAsideMark readSetAsideMark(const fs::path& outer, std::chrono::milliseconds patience)
{
    const fs::path file = outer / SET_ASIDE_MARKER_NAME;
    SetAsideMark mark = SetAsideMark::Unknown;
    tryFor(patience, [&]
    {
        if (!isPlainFile(file))
        {
            mark = isTaken(file) ? SetAsideMark::Foreign : SetAsideMark::None;
            return true;
        }
        std::ifstream in(file, std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(in), {});
        if (!in.is_open() || in.bad())
        {
            return false;
        }
        mark = markFromText(text);
        return true;
    });
    return mark;
}

std::string readInstallerInMark(const fs::path& outer)
{
    const SetAsideMark mark = readSetAsideMark(outer);
    if (mark != SetAsideMark::FirstInstall && mark != SetAsideMark::EarlierVersion)
    {
        return {};
    }
    std::istringstream lines(readFile(outer / SET_ASIDE_MARKER_NAME));
    const std::string_view start = INSTALLER_LINE_START;
    for (std::string line; std::getline(lines, line);)
    {
        if (line.compare(0, start.size(), start) == 0)
        {
            return line.substr(start.size());
        }
    }
    return {};
}

bool writeSetAsideMark(const fs::path& outer, SetAsideMark mark, const std::string& installer)
{
    const SetAsideMark present = readSetAsideMark(outer);
    if (present == SetAsideMark::Foreign || present == SetAsideMark::Unknown)
    {
        return false;
    }
    const std::string line =
        mark == SetAsideMark::EarlierVersion ? EARLIER_VERSION_LINE : FIRST_INSTALL_LINE;
    return AtomicWrite::wasWritten(AtomicWrite::writeFile(
        outer / SET_ASIDE_MARKER_NAME,
        line + "\nVestige's setup is at work, or was cut off. Run it again to finish.\n"
            + INSTALLER_LINE_START + installer + "\n"));
}

bool clearSetAsideMark(const fs::path& outer, std::chrono::milliseconds patience)
{
    const SetAsideMark mark = readSetAsideMark(outer, patience);
    if (mark == SetAsideMark::None || mark == SetAsideMark::Foreign)
    {
        return true;
    }
    return mark != SetAsideMark::Unknown && tryFor(patience, [&outer]
    {
        std::error_code ec;
        fs::remove(outer / SET_ASIDE_MARKER_NAME, ec);
        return !ec;
    });
}

// ------------------------------------------------------------------ the names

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
            || !startsWithName(name, start))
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

fs::path nextNumberedPath(const fs::path& prefix)
{
    const std::vector<fs::path> taken = numberedFolders(prefix);
    unsigned long n = 1;
    if (!taken.empty())
    {
        const fs::path::string_type name = taken.front().filename().native();
        n += std::stoul(name.substr(prefix.filename().native().size()));
    }
    fs::path path = withSuffix(prefix, std::to_string(n));
    while (isTaken(path))
    {
        path = withSuffix(prefix, std::to_string(++n));
    }
    return path;
}

std::vector<fs::path> previousInstalls(const fs::path& installDir)
{
    std::vector<fs::path> folders = numberedFolders(withSuffix(installDir, ".old-kept-"));
    const fs::path latest = withSuffix(installDir, ".old");
    if (isRealFolder(latest))
    {
        folders.insert(folders.begin(), latest);
    }
    const auto isUnproven = [](const fs::path& folder) { return !isVestigeFolder(folder); };
    folders.erase(std::remove_if(folders.begin(), folders.end(), isUnproven), folders.end());
    return folders;
}

std::vector<fs::path> updaterFolders(const fs::path& installDir)
{
    const fs::path::string_type start = withSuffix(installDir.filename(), ".update-").native();
    std::vector<fs::path> found;
    std::error_code ec;
    fs::directory_iterator it(installDir.parent_path(), ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        const fs::path::string_type name = it->path().filename().native();
        if (!startsWithName(name, start))
        {
            continue;
        }
        std::string ending;
        for (const fs::path::value_type letter : name.substr(start.size()))
        {
            const char narrow = static_cast<char>(letter);
            ending += narrow == letter ? narrow : '?';  // the updater uses no wide letter
        }
        if (isUpdaterEnding(ending) && isRealFolder(it->path()))
        {
            found.push_back(it->path());
        }
    }
    return found;
}

void deleteTree(const fs::path& path, const StopSignal& stop, Links links)
{
    std::error_code ec;
    const fs::file_type type = fs::symlink_status(path, ec).type();
    if (type == fs::file_type::directory)
    {
        fs::permissions(path, fs::perms::owner_all, fs::perm_options::add, ec);
        // Last, and only when all else is gone: by these it is known whose folder
        // it is, and whose the files in it are.
        const fs::path proofs[] = {path / RELEASE_MANIFEST_NAME, path / VESTIGE_FOLDER_NOTE_NAME};
        std::vector<fs::path> entries;
        fs::directory_iterator it(path, ec);
        for (; !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            entries.push_back(it->path());
        }
        bool isEmpty = true;
        for (const fs::path& entry : entries)
        {
            if (entry != proofs[0] && entry != proofs[1])
            {
                deleteTree(entry, stop, links);
                isEmpty = isEmpty && !isTaken(entry);
            }
        }
        if (!isEmpty)
        {
            return;
        }
        for (const fs::path& proof : proofs)
        {
            if (isTaken(proof))
            {
                deleteTree(proof, stop, links);
            }
        }
    }
    const bool isLink = type != fs::file_type::directory && type != fs::file_type::regular;
    if (stop.requested() || (isLink && links == Links::Keep))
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

bool deleteDoneFolders(const fs::path& installDir, const StopSignal& stop,
                       const std::function<void()>& beforeChange)
{
    bool isGone = true;
    for (const fs::path& folder : numberedFolders(withSuffix(installDir, ".old-done-")))
    {
        if (!isVestigeFolder(folder))
        {
            continue;
        }
        beforeChange();
        deleteTree(folder, stop);
        if (isTaken(folder) && !stop.requested())
        {
            isGone = false;
            Logger::warning("Update: could not delete " + nameForLog(folder.filename())
                            + " beside Vestige; another program may have a file in it open");
        }
    }
    return isGone;
}

bool renameToDone(const fs::path& folder, const fs::path& installDir,
                  std::chrono::milliseconds patience)
{
    noteAsVestiges(folder);
    return !renamePatiently(folder, nextNumberedPath(withSuffix(installDir, ".old-done-")),
                            patience);
}

fs::path unfinishedCopiesDir(const fs::path& installDir)
{
    std::random_device random;
    return withSuffix(installDir, ".update-carry-" + std::to_string(random()));
}

}  // namespace Vestige::Update
