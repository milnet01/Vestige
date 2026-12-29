// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_folders.cpp
/// @brief Naming, finding and deleting the folders beside a Windows install.
#include "update/update_folders.h"

#include "update/stop_signal.h"

#include <algorithm>
#include <random>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace Vestige::Update
{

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
    std::error_code ec;
    while (fs::exists(fs::symlink_status(path, ec)))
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

fs::path unfinishedCopiesDir(const fs::path& installDir)
{
    std::random_device random;
    return withSuffix(installDir, ".update-carry-" + std::to_string(random()));
}

}  // namespace Vestige::Update
