// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_folders.cpp
/// @brief Naming, finding and deleting the folders beside a Windows install.
#include "update/update_folders.h"

#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "update/update_version.h"
#include "utils/atomic_write.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <random>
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

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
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

// ------------------------------------------------------------ whose, how whole

bool isVersionFolder(const fs::path& folder)
{
    return isRealFolder(folder)
           && (isPlainFile(folder / RELEASE_MANIFEST_NAME) || isPlainFile(folder / PROGRAM_NAME));
}

bool isVestigeFolder(const fs::path& folder)
{
    return isVersionFolder(folder)
           || (isRealFolder(folder) && isPlainFile(folder / VESTIGE_FOLDER_NOTE_NAME));
}

bool isForeign(const fs::path& path)
{
    if (!isTaken(path) || isVestigeFolder(path))
    {
        return false;
    }
    std::error_code ec;
    fs::directory_iterator it(path, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        const fs::path::string_type extension = it->path().extension().native();
        if (extension.size() == 4 && startsWithName(extension, fs::path(".exe").native()))
        {
            return true;
        }
    }
    return ec || !isRealFolder(path);  // a folder that cannot be read may be anyone's
}

bool noteAsVestiges(const fs::path& folder)
{
    const fs::path note = folder / VESTIGE_FOLDER_NOTE_NAME;
    if (!isTaken(note))
    {
        std::ofstream(note) << "Vestige's setup made this folder and may delete it.\n";
    }
    return isPlainFile(note);  // on a full disk the name alone is enough
}

bool isCompleteInstall(const fs::path& folder)
{
    if (!isPlainFile(folder / RELEASE_MANIFEST_NAME))
    {
        return false;
    }
    const ReleaseManifest manifest = parseReleaseManifest(readFile(folder / RELEASE_MANIFEST_NAME));
    // A manifest that was itself cut off lists too few files.
    return manifest.count(PROGRAM_NAME) > 0
           && std::all_of(manifest.begin(), manifest.end(), [&folder](const auto& entry)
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

bool writeSetAsideMark(const fs::path& outer, SetAsideMark mark)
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
        line + "\nVestige's setup is at work, or was cut off. Run it again to finish.\n"));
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
        bool isEmpty = true;
        const fs::path note = path / VESTIGE_FOLDER_NOTE_NAME;
        for (const fs::path& entry : entries)
        {
            if (entry != note)
            {
                deleteTree(entry, stop);
                isEmpty = isEmpty && !isTaken(entry);
            }
        }
        if (!isEmpty)
        {
            return;  // the note goes on saying whose folder it is
        }
        if (isTaken(note))
        {
            deleteTree(note, stop);
        }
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

void deleteDoneFolders(const fs::path& installDir, const StopSignal& stop)
{
    for (const fs::path& folder : numberedFolders(withSuffix(installDir, ".old-done-")))
    {
        deleteTree(folder, stop);
    }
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
