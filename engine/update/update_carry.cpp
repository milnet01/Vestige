// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_carry.cpp
/// @brief Finding and copying the user's files after a Windows update.
#include "update/update_carry.h"

#include "core/logger.h"
#include "update/stop_signal.h"
#include "update/update_folders.h"
#include "utils/sha256.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <system_error>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <winioctl.h>
#endif

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

/// The folders the editor itself saves into, under the install folder:
/// prefab_system.cpp, material_library.cpp, and the scenes folder engine.cpp
/// looks in. Scenes, scripts and what is baked beside them go wherever the
/// user chooses.
constexpr const char* EDITOR_SAVE_FOLDERS[] = {"assets/prefabs/", "assets/materials/",
                                               "assets/scenes/"};

/// A relative path as the manifest writes it. Empty when the name is not
/// valid Unicode, which Windows allows; no manifest lists such a file.
std::string manifestKey(const fs::path& relative)
{
    try
    {
        return relative.generic_u8string();
    }
    catch (const std::exception&)
    {
        return {};
    }
}

std::string nameForLog(const fs::path& relative)
{
    const std::string name = manifestKey(relative);
    return name.empty() ? "(a file whose name cannot be shown)" : name;
}

/// Feeds a file to @a use in pieces, so a stop is noticed inside a large file.
/// False when it could not be read to its end, or on a stop.
bool readInPieces(const fs::path& path, const StopSignal& stop,
                  const std::function<void(const char*, std::size_t)>& use)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        return false;
    }
    std::vector<char> piece(std::size_t{1024} * 1024);
    while (in)
    {
        if (stop.requested())
        {
            return false;
        }
        in.read(piece.data(), static_cast<std::streamsize>(piece.size()));
        use(piece.data(), static_cast<std::size_t>(in.gcount()));
    }
    return in.eof() && !in.bad();
}

std::optional<std::string> hashFile(const fs::path& path, const StopSignal& stop)
{
    Sha256 hash;
    if (!readInPieces(path, stop, [&hash](const char* data, std::size_t size)
                      { hash.update(data, size); }))
    {
        return std::nullopt;
    }
    return hash.finishHex();
}

/// Whether two files hold the same bytes; empty when either cannot be read.
std::optional<bool> sameContent(const fs::path& a, const fs::path& b, const StopSignal& stop)
{
    std::error_code ec;
    const std::uintmax_t sizeA = fs::file_size(a, ec);
    if (ec)
    {
        return std::nullopt;
    }
    const std::uintmax_t sizeB = fs::file_size(b, ec);
    if (ec)
    {
        return std::nullopt;
    }
    if (sizeA != sizeB)
    {
        return false;
    }
    const auto hashA = hashFile(a, stop);
    const auto hashB = hashFile(b, stop);
    if (!hashA || !hashB)
    {
        return std::nullopt;
    }
    return *hashA == *hashB;
}

/// What stands at a relative path in the new folder.
enum class Spot
{
    Free,     ///< Nothing; its parent folders are real folders or absent.
    File,     ///< A plain file.
    Blocked,  ///< Something else, or a parent is a file or a link.
};

Spot spotAt(const fs::path& root, const fs::path& relative)
{
    fs::path path = root;
    for (auto part = relative.begin(); part != relative.end(); ++part)
    {
        path /= *part;
        std::error_code ec;
        const fs::file_type type = fs::symlink_status(path, ec).type();
        if (type == fs::file_type::not_found)
        {
            return Spot::Free;
        }
        if (std::next(part) == relative.end())
        {
            return type == fs::file_type::regular ? Spot::File : Spot::Blocked;
        }
        if (type != fs::file_type::directory)
        {
            return Spot::Blocked;
        }
    }
    return Spot::Blocked;
}

/// Every plain file under @a root, relative to it, plus the links found.
/// False when a folder could not be read whole.
bool listFiles(const fs::path& root, const StopSignal& stop, std::vector<fs::path>& files,
               std::vector<fs::path>& links)
{
    std::vector<fs::path> folders{fs::path()};
    while (!folders.empty())
    {
        const fs::path folder = std::move(folders.back());
        folders.pop_back();
        std::error_code ec;
        fs::directory_iterator it(folder.empty() ? root : root / folder, ec);
        for (; !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (stop.requested())
            {
                return false;
            }
            const fs::path relative = folder / it->path().filename();
            // symlink_status, so neither a link nor a Windows junction is
            // taken for the folder it points at.
            std::error_code typeEc;
            const fs::file_type type = it->symlink_status(typeEc).type();
            if (typeEc)
            {
                return false;
            }
            if (type == fs::file_type::regular)
            {
                files.push_back(relative);
            }
            else if (type == fs::file_type::directory)
            {
                folders.push_back(relative);
            }
            else
            {
                links.push_back(relative);
            }
        }
        if (ec)
        {
            return false;
        }
    }
    std::sort(files.begin(), files.end());
    std::sort(links.begin(), links.end());
    return true;
}

/// An .exe or .dll directly in the install folder: a part of the program that
/// a newer release may have dropped.
bool isProgramFile(const std::string& key)
{
    if (key.find('/') != std::string::npos || key.size() < 4)
    {
        return false;
    }
    std::string extension = key.substr(key.size() - 4);
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return extension == ".exe" || extension == ".dll";
}

bool isInEditorSaveFolder(const std::string& key)
{
    return std::any_of(std::begin(EDITOR_SAVE_FOLDERS), std::end(EDITOR_SAVE_FOLDERS),
                       [&key](const char* folder) { return key.rfind(folder, 0) == 0; });
}

/// Whether the old folder's file is the user's; empty when it cannot be told.
std::optional<bool> isUserFile(const fs::path& relative, const fs::path& oldDir,
                               const fs::path& newDir,
                               const std::optional<ReleaseManifest>& manifest,
                               const StopSignal& stop)
{
    const std::string key = manifestKey(relative);
    if (manifest)
    {
        const auto listed = manifest->find(key);
        if (listed == manifest->end())
        {
            return true;
        }
        const auto hash = hashFile(oldDir / relative, stop);
        if (!hash)
        {
            return std::nullopt;
        }
        return *hash != listed->second;
    }
    if (isProgramFile(key))
    {
        return false;
    }
    if (spotAt(newDir, relative) != Spot::File)
    {
        return true;
    }
    if (!isInEditorSaveFolder(key))
    {
        return false;
    }
    const auto same = sameContent(oldDir / relative, newDir / relative, stop);
    if (!same)
    {
        return std::nullopt;
    }
    return !*same;
}

/// Gives @a temp its final name unless something already has that name.
bool moveWithoutReplacing(const fs::path& temp, const fs::path& target)
{
    // fs::rename would replace a file saved there a moment ago; a second name
    // for the same file is refused instead.
    std::error_code ec;
    fs::create_hard_link(temp, target, ec);
    if (!ec)
    {
        fs::remove(temp, ec);
        return true;
    }
    // A disk without hard links (exFAT).
    if (fs::symlink_status(target, ec).type() != fs::file_type::not_found)
    {
        return false;
    }
    fs::rename(temp, target, ec);
    return !ec;
}

/// Copies through a temporary name and reads the copy back before it counts.
bool copyFile(const fs::path& source, const fs::path& temp, const fs::path& target,
              const StopSignal& stop)
{
    std::error_code ec;
    fs::create_directories(temp.parent_path(), ec);
    // A leftover could be a second name for a file already carried, and
    // writing to it would damage that file.
    fs::remove(temp, ec);
    if (ec)
    {
        return false;
    }
    Sha256 written;
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    const bool readAll = readInPieces(source, stop, [&](const char* data, std::size_t size)
    {
        written.update(data, size);
        out.write(data, static_cast<std::streamsize>(size));
    });
    out.close();  // a full disk can show only here
    if (readAll && out)
    {
        const auto readBack = hashFile(temp, stop);
        if (readBack && *readBack == written.finishHex())
        {
            const fs::file_time_type modified = fs::last_write_time(source, ec);
            if (!ec)
            {
                fs::last_write_time(temp, modified, ec);
            }
            fs::create_directories(target.parent_path(), ec);
            if (moveWithoutReplacing(temp, target))
            {
                return true;
            }
        }
    }
    fs::remove(temp, ec);
    return false;
}

/// Puts one file in the new folder: at its own path, or at the same path in
/// the first `your-files-from-<n>` folder where it is free. A place that
/// already holds the same content is the copy an earlier run made.
bool carryFile(const fs::path& relative, const fs::path& oldDir, const fs::path& newDir,
               const fs::path& temp, const StopSignal& stop, CarryResult& result)
{
    constexpr int MAX_FOLDERS = 1000;
    for (int n = 0; n < MAX_FOLDERS; ++n)
    {
        const fs::path place =
            n == 0 ? relative : fs::path("your-files-from-" + std::to_string(n)) / relative;
        const Spot spot = spotAt(newDir, place);
        if (spot == Spot::File)
        {
            const auto same = sameContent(oldDir / relative, newDir / place, stop);
            if (!same)
            {
                return false;
            }
            if (*same)
            {
                return true;
            }
        }
        if (spot != Spot::Free)
        {
            continue;
        }
        if (!copyFile(oldDir / relative, temp, newDir / place, stop))
        {
            return false;
        }
        ++result.copied;
        if (n > 0)
        {
            ++result.keptBeside;
            Logger::warning("Update: the new version has its own " + nameForLog(relative)
                            + "; your file is kept as " + nameForLog(place)
                            + " in the Vestige folder");
        }
        return true;
    }
    return false;
}

/// Whether both are links to one place.
bool isSameLink(const fs::path& a, const fs::path& b)
{
    std::error_code ec;
    const fs::path target = fs::read_symlink(a, ec);
    return !ec && fs::read_symlink(b, ec) == target && !ec;
}

/// Makes a Windows junction again, which any account may do. False for another
/// kind of link, and on other systems.
bool copyJunction(const fs::path& from, const fs::path& to)
{
#ifdef _WIN32
    const auto open = [](const fs::path& path, DWORD access)
    {
        return ::CreateFileW(path.c_str(), access,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    };
    const HANDLE source = open(from, 0);
    if (source == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    std::vector<char> data(MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    DWORD size = 0;
    const BOOL isRead = ::DeviceIoControl(source, FSCTL_GET_REPARSE_POINT, nullptr, 0, data.data(),
                                          static_cast<DWORD>(data.size()), &size, nullptr);
    ::CloseHandle(source);
    DWORD tag = 0;
    if (!isRead || size < sizeof(tag))
    {
        return false;
    }
    std::memcpy(&tag, data.data(), sizeof(tag));  // the data begins with it
    if (tag != IO_REPARSE_TAG_MOUNT_POINT || !::CreateDirectoryW(to.c_str(), nullptr))
    {
        return false;
    }
    const HANDLE target = open(to, GENERIC_WRITE);
    DWORD ignored = 0;
    const bool isSet = target != INVALID_HANDLE_VALUE
                       && ::DeviceIoControl(target, FSCTL_SET_REPARSE_POINT, data.data(), size,
                                            nullptr, 0, &ignored, nullptr);
    if (target != INVALID_HANDLE_VALUE)
    {
        ::CloseHandle(target);
    }
    if (!isSet)
    {
        ::RemoveDirectoryW(to.c_str());
    }
    return isSet;
#else
    static_cast<void>(from);
    static_cast<void>(to);
    return false;
#endif
}

}  // namespace

ReleaseManifest parseReleaseManifest(std::string_view text)
{
    constexpr std::size_t HASH_DIGITS = 64;
    ReleaseManifest manifest;
    while (!text.empty())
    {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        const std::string_view hash = line.substr(0, HASH_DIGITS);
        if (line.size() > HASH_DIGITS + 2 && line.substr(HASH_DIGITS, 2) == "  "
            && hash.find_first_not_of("0123456789abcdef") == std::string_view::npos)
        {
            manifest.emplace(line.substr(HASH_DIGITS + 2), hash);
        }
    }
    return manifest;
}

CarryPlan planCarry(const fs::path& oldDir, const fs::path& newDir, const StopSignal& stop)
{
    CarryPlan plan;
    std::vector<fs::path> files;
    if (!listFiles(oldDir, stop, files, plan.links))
    {
        return plan;
    }

    std::optional<ReleaseManifest> manifest;
    const fs::path manifestName(RELEASE_MANIFEST_NAME);
    if (std::binary_search(files.begin(), files.end(), manifestName))
    {
        std::string text;
        if (!readInPieces(oldDir / manifestName, stop, [&text](const char* data, std::size_t size)
                          { text.append(data, size); }))
        {
            return plan;
        }
        manifest = parseReleaseManifest(text);
    }

    plan.complete = true;
    for (const fs::path& relative : files)
    {
        if (relative == manifestName || relative == VESTIGE_FOLDER_NOTE_NAME)
        {
            continue;
        }
        const auto users = isUserFile(relative, oldDir, newDir, manifest, stop);
        if (stop.requested())
        {
            plan.complete = false;
            return plan;
        }
        if (!users)
        {
            plan.complete = false;
            Logger::warning("Update: could not read " + nameForLog(relative)
                            + " in the previous version's folder");
        }
        else if (*users)
        {
            plan.userFiles.push_back(relative);
        }
    }
    return plan;
}

CarryResult carryUserFiles(const CarryPlan& plan, const fs::path& oldDir, const fs::path& newDir,
                           const fs::path& tempDir, const StopSignal& stop)
{
    CarryResult result;
    result.complete = plan.complete;
    for (const fs::path& relative : plan.userFiles)
    {
        if (stop.requested())
        {
            result.complete = false;
            break;
        }
        if (!carryFile(relative, oldDir, newDir, tempDir / "unfinished", stop, result))
        {
            result.complete = false;
            if (!stop.requested())
            {
                Logger::warning("Update: could not copy " + nameForLog(relative)
                                + " from the previous version's folder");
            }
        }
    }
    return result;
}

bool carryLinks(const CarryPlan& plan, const fs::path& oldDir, const fs::path& newDir)
{
    bool complete = true;
    for (const fs::path& relative : plan.links)
    {
        const fs::path from = oldDir / relative;
        const fs::path to = newDir / relative;
        if (spotAt(newDir, relative) == Spot::Free)
        {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            fs::copy_symlink(from, to, ec);
            if (ec)
            {
                copyJunction(from, to);
            }
        }
        if (!isSameLink(from, to))
        {
            complete = false;
            Logger::warning("Update: " + nameForLog(relative)
                            + " is a link to another place and could not be made again; what it"
                              " points at is untouched");
        }
    }
    return complete;
}

bool moveLinks(const CarryPlan& plan, const fs::path& oldDir, const fs::path& newDir)
{
    bool complete = true;
    for (const fs::path& relative : plan.links)
    {
        const fs::path from = oldDir / relative;
        const fs::path to = newDir / relative;
        if (spotAt(newDir, relative) == Spot::Free)
        {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            fs::rename(from, to, ec);
            complete = complete && !ec;
        }
        else
        {
            complete = isSameLink(from, to) && complete;  // an earlier folder's copy of it
        }
    }
    return complete;
}

}  // namespace Vestige::Update
