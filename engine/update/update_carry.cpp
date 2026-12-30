// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_carry.cpp
/// @brief Finding and copying the user's files after a Windows update.
#include "update/update_carry.h"

#include "core/logger.h"
#include "update/stop_signal.h"
#include "update/update_folders.h"
#include "utils/atomic_write.h"
#include "utils/sha256.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <system_error>

namespace fs = std::filesystem;

namespace Vestige::Update
{

namespace
{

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

/// Whether the old folder's file is the user's: always, unless @a shipped lists it with
/// this content. Empty when it cannot be read.
std::optional<bool> isUserFile(const fs::path& file, const std::string& key,
                               const ReleaseManifest& shipped, const StopSignal& stop)
{
    const auto listed = shipped.find(key);
    if (listed == shipped.end())
    {
        return true;
    }
    const auto hash = hashFile(file, stop);
    if (!hash)
    {
        return std::nullopt;
    }
    return *hash != listed->second;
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

constexpr int MAX_BESIDE_FOLDERS = 1000;

/// Where a file or a link of the user's may go, in order: its own path, then the
/// same path in `your-files-from-1`, `-2` and on.
fs::path placeFor(const fs::path& relative, int n)
{
    return n == 0 ? relative : fs::path("your-files-from-" + std::to_string(n)) / relative;
}

/// Puts one file in the new folder, at the first of its places that is free. A place that
/// already holds the same content is the copy an earlier run made.
bool carryFile(const fs::path& relative, const fs::path& oldDir, const fs::path& newDir,
               const fs::path& temp, const StopSignal& stop, CarryResult& result)
{
    for (int n = 0; n < MAX_BESIDE_FOLDERS; ++n)
    {
        const fs::path place = placeFor(relative, n);
        const Spot spot = spotAt(newDir, place);
        bool isThere = false;
        if (spot == Spot::File)
        {
            const auto same = sameContent(oldDir / relative, newDir / place, stop);
            if (!same)
            {
                return false;
            }
            isThere = *same;
        }
        else if (spot == Spot::Free)
        {
            if (!copyFile(oldDir / relative, temp, newDir / place, stop))
            {
                return false;
            }
            ++result.copied;
            isThere = true;
        }
        if (isThere && n > 0)
        {
            ++result.keptBeside;
            Logger::info("Update: " + nameForLog(relative)
                         + " has another content in the new version; your file is "
                         + nameForLog(place) + " in the Vestige folder");
        }
        if (isThere)
        {
            return true;
        }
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

/// Moves one link to the first of its places that is free. True as well where an
/// earlier folder's copy of the link is there.
bool moveLink(const fs::path& relative, const fs::path& oldDir, const fs::path& newDir)
{
    for (int n = 0; n < MAX_BESIDE_FOLDERS; ++n)
    {
        const fs::path to = newDir / placeFor(relative, n);
        if (spotAt(newDir, placeFor(relative, n)) == Spot::Free)
        {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            fs::rename(oldDir / relative, to, ec);
            return !ec;
        }
        if (isSameLink(oldDir / relative, to))
        {
            return true;
        }
    }
    return false;
}

/// Moves a file of @a dir to the first of its places in `your-files-from-<n>` that is
/// free, and returns that place; empty when it could not be moved.
fs::path moveBeside(const fs::path& relative, const fs::path& dir)
{
    for (int n = 1; n < MAX_BESIDE_FOLDERS; ++n)
    {
        const fs::path place = placeFor(relative, n);
        if (spotAt(dir, place) == Spot::Free)
        {
            std::error_code ec;
            fs::create_directories((dir / place).parent_path(), ec);
            fs::rename(dir / relative, dir / place, ec);
            return ec ? fs::path() : place;
        }
    }
    return {};
}

/// One file of putBackShippedFiles(). True once its place holds it.
bool putBackFile(const fs::path& relative, const fs::path& oldDir, const fs::path& installDir,
                 const fs::path& tempDir, const StopSignal& stop)
{
    const fs::path target = installDir / relative;
    const Spot spot = spotAt(installDir, relative);
    if (spot == Spot::Blocked)
    {
        return false;
    }
    if (spot == Spot::File)
    {
        const auto same = sameContent(oldDir / relative, target, stop);
        if (!same || *same)
        {
            return same.has_value();
        }
    }
    // Copied first, so that the place is empty for no longer than two renames take.
    const fs::path ready = tempDir / "ready";
    if (!copyFile(oldDir / relative, tempDir / "unfinished", ready, stop))
    {
        return false;
    }
    std::error_code ec;
    const fs::path beside = spot == Spot::File ? moveBeside(relative, installDir) : fs::path();
    if (spot == Spot::File && beside.empty())
    {
        fs::remove(ready, ec);
        return false;
    }
    fs::create_directories(target.parent_path(), ec);
    if (!moveWithoutReplacing(ready, target))
    {
        if (!beside.empty())
        {
            fs::rename(installDir / beside, target, ec);
        }
        fs::remove(ready, ec);
        return false;
    }
    Logger::info("Update: " + nameForLog(relative) + " is the installed version's again"
                 + (beside.empty() ? std::string()
                                   : "; what was there is " + nameForLog(beside)
                                         + " in the Vestige folder"));
    return true;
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

bool copyFile(const fs::path& source, const fs::path& temp, const fs::path& target,
              const StopSignal& stop)
{
    std::error_code ec;
    fs::create_directories(temp.parent_path(), ec);
    noteAsVestiges(temp.parent_path());  // so that a later sweep may delete it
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
    if (readAll && out && AtomicWrite::flushFile(temp))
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

CarryPlan planCarry(const fs::path& oldDir, const fs::path& otherDir, const StopSignal& stop)
{
    CarryPlan plan;
    std::vector<fs::path> files;
    if (!listFiles(oldDir, stop, files, plan.links))
    {
        return plan;
    }

    const fs::path manifestName(RELEASE_MANIFEST_NAME);
    const std::optional<ReleaseManifest> own = readManifest(oldDir);
    if (!own && isPlainFile(oldDir / manifestName)
        && !readInPieces(oldDir / manifestName, stop, [](const char*, std::size_t) {}))
    {
        return plan;  // it is there and cannot be read
    }
    const ReleaseManifest shipped =
        own ? *own : readManifest(otherDir).value_or(ReleaseManifest());

    plan.complete = true;
    for (const fs::path& relative : files)
    {
        if ((own && relative == manifestName) || (relative == VESTIGE_FOLDER_NOTE_NAME
                                                  && isVestigesNote(oldDir / relative)))
        {
            continue;
        }
        const auto users = isUserFile(oldDir / relative, manifestKey(relative), shipped, stop);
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

CarryResult carryUserFiles(std::vector<CarrySource>& sources, const fs::path& newDir,
                           const fs::path& tempDir, const StopSignal& stop)
{
    struct Item
    {
        CarrySource* source;
        fs::path relative;
        fs::file_time_type changed;
    };
    std::vector<Item> items;
    for (CarrySource& source : sources)
    {
        source.hasArrived = source.plan.complete;
        for (const fs::path& relative : source.plan.userFiles)
        {
            std::error_code ec;
            const auto changed = fs::last_write_time(source.folder / relative, ec);
            items.push_back({&source, relative, ec ? fs::file_time_type::min() : changed});
        }
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const Item& a, const Item& b) { return a.changed > b.changed; });

    CarryResult result;
    for (const Item& item : items)
    {
        if (!stop.requested()
            && carryFile(item.relative, item.source->folder, newDir, tempDir / "unfinished", stop,
                         result))
        {
            continue;
        }
        item.source->hasArrived = false;
        if (!stop.requested())
        {
            Logger::warning("Update: could not copy " + nameForLog(item.relative)
                            + " from the previous version's folder");
        }
    }
    return result;
}

bool putBackShippedFiles(const fs::path& oldDir, const fs::path& installDir,
                         const fs::path& tempDir, const StopSignal& stop)
{
    if (!isLeftByGoingBack(oldDir))
    {
        return true;
    }
    // The manifest may itself be one of the files that could not go back.
    const std::optional<ReleaseManifest> own = readManifest(oldDir);
    const ReleaseManifest shipped =
        own ? *own : readManifest(installDir).value_or(ReleaseManifest());
    const auto program = shipped.find("vestige.exe");
    if (program == shipped.end())
    {
        return true;
    }
    const auto installed = hashFile(installDir / "vestige.exe", stop);
    if (!installed || *installed != program->second)
    {
        return installed.has_value();  // another version is installed since
    }

    std::vector<fs::path> files;
    std::vector<fs::path> links;
    bool isDone = listFiles(oldDir, stop, files, links);
    for (const fs::path& relative : files)
    {
        const bool isManifest = own && relative == RELEASE_MANIFEST_NAME;
        const auto listed = shipped.find(manifestKey(relative));
        if (!isManifest && listed == shipped.end())
        {
            continue;
        }
        const auto hash = hashFile(oldDir / relative, stop);
        if (hash && !isManifest && *hash != listed->second)
        {
            continue;  // the user changed it: carryUserFiles() copies it
        }
        if (!hash || !putBackFile(relative, oldDir, installDir, tempDir, stop))
        {
            isDone = false;
        }
    }
    return isDone;
}

bool moveLinks(const CarrySource& source, const fs::path& newDir)
{
    bool complete = true;
    for (const fs::path& relative : source.plan.links)
    {
        if (!moveLink(relative, source.folder, newDir))
        {
            complete = false;
            std::error_code ec;
            Logger::warning("Update: " + nameForLog(relative) + ", a link to "
                            + nameForLog(fs::read_symlink(source.folder / relative, ec))
                            + ", could not be moved; it is still in "
                            + nameForLog(source.folder.filename())
                            + ", and what it points at is untouched");
        }
    }
    return complete;
}

}  // namespace Vestige::Update
