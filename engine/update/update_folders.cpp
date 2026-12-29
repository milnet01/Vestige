// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_folders.cpp
/// @brief Naming, finding and deleting the folders beside a Windows install.
#include "update/update_folders.h"

#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "utils/atomic_write.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <random>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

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

}  // namespace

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

bool isVestigeFolder(const fs::path& folder)
{
    return isRealFolder(folder)
           && (isPlainFile(folder / RELEASE_MANIFEST_NAME) || isPlainFile(folder / PROGRAM_NAME)
               || isPlainFile(folder / VESTIGE_FOLDER_NOTE_NAME));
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

SetAsideMark readSetAsideMark(const fs::path& outer)
{
    const fs::path file = outer / SET_ASIDE_MARKER_NAME;
    if (!isPlainFile(file))
    {
        return SetAsideMark::None;
    }
    const std::string text = readFile(file);
    const std::string_view firstLine = std::string_view(text).substr(0, text.find_first_of("\r\n"));
    if (firstLine == FIRST_INSTALL_LINE)
    {
        return SetAsideMark::FirstInstall;
    }
    return firstLine == EARLIER_VERSION_LINE ? SetAsideMark::EarlierVersion
                                             : SetAsideMark::Unreadable;
}

bool writeSetAsideMark(const fs::path& outer, SetAsideMark mark)
{
    const std::string line =
        mark == SetAsideMark::EarlierVersion ? EARLIER_VERSION_LINE : FIRST_INSTALL_LINE;
    // It replaces a link of this name; it does not write through one.
    return AtomicWrite::wasWritten(AtomicWrite::writeFile(
        outer / SET_ASIDE_MARKER_NAME,
        line + "\nVestige's setup is at work, or was cut off. Run it again to finish.\n"));
}

bool clearSetAsideMark(const fs::path& outer, std::chrono::milliseconds patience)
{
    constexpr std::chrono::milliseconds PAUSE{100};
    const auto end = std::chrono::steady_clock::now() + patience;
    while (true)
    {
        std::error_code ec;
        fs::remove(outer / SET_ASIDE_MARKER_NAME, ec);
        if (!ec || std::chrono::steady_clock::now() >= end)
        {
            return !ec;
        }
        std::this_thread::sleep_for(PAUSE);
    }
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
    folders.insert(folders.begin(), latest);
    folders.erase(std::remove_if(folders.begin(), folders.end(),
                                 [](const fs::path& folder) { return !isVestigeFolder(folder); }),
                  folders.end());
    return folders;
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
        std::partition(entries.begin(), entries.end(), [](const fs::path& entry)
                       { return entry.filename() != VESTIGE_FOLDER_NOTE_NAME; });
        for (const fs::path& entry : entries)
        {
            deleteTree(entry, stop);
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

bool renameToDone(const fs::path& folder, const fs::path& installDir)
{
    noteAsVestiges(folder);
    std::error_code ec;
    fs::rename(folder, nextNumberedPath(withSuffix(installDir, ".old-done-")), ec);
    return !ec;
}

fs::path unfinishedCopiesDir(const fs::path& installDir)
{
    std::random_device random;
    return withSuffix(installDir, ".update-carry-" + std::to_string(random()));
}

}  // namespace Vestige::Update
