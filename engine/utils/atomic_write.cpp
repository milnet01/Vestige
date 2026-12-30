// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file atomic_write.cpp
/// @brief Durable, atomic file writes.
#include "utils/atomic_write.h"

#include "core/logger.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <iterator>
#include <random>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace Vestige
{
namespace AtomicWrite
{

namespace
{

/// Numbers this process's writes, so that no two share a temp file.
std::atomic<unsigned> g_writeCount{0};

unsigned long processId()
{
#ifdef _WIN32
    return ::GetCurrentProcessId();
#else
    return static_cast<unsigned long>(::getpid());
#endif
}

/// Where this process starts counting its temp names. Random, because two
/// machines that save into one shared folder can have the same process id.
std::uint64_t firstNumber()
{
    static const std::uint64_t first = []
    {
        std::uint64_t mixed = processId() * 0x9E3779B97F4A7C15ull;
        try
        {
            std::random_device device;
            mixed ^= (static_cast<std::uint64_t>(device()) << 32) | device();
        }
        catch (const std::exception&)
        {
            mixed ^= static_cast<std::uint64_t>(
                std::chrono::system_clock::now().time_since_epoch().count());
        }
        return mixed;
    }();
    return first;
}

/// How the temp files of @a targetPath begin: ".v" and 8 hex digits, which stand
/// for the target's file name. The name itself could push the temp name past
/// what a folder can hold.
std::string tempNameStart(const fs::path& targetPath)
{
    const fs::path name = targetPath.filename();
    std::uint32_t hash = 2166136261u;  // FNV-1a: the same in every run
    for (const fs::path::value_type unit : name.native())
    {
        hash = (hash ^ static_cast<std::uint32_t>(unit)) * 16777619u;
    }
    char text[16];
    std::snprintf(text, sizeof(text), ".v%08x", static_cast<unsigned>(hash));
    return text;
}

constexpr char MARK_DIGITS[] = "0123456789abcdefghijklmnopqrstuvwxyz";
constexpr std::size_t MARK_LENGTH = 7;

/// The temp file of write @a number: tempNameStart, MARK_LENGTH of MARK_DIGITS
/// that no other write has, and ".tmp". Two running copies, or two threads, that
/// save one target at once each have their own, so the rename can only publish a
/// whole file.
fs::path tempPathFor(const fs::path& targetPath, unsigned number)
{
    std::string mark(MARK_LENGTH, '0');
    std::uint64_t rest = firstNumber() + number;
    for (char& digit : mark)
    {
        digit = MARK_DIGITS[rest % 36u];
        rest /= 36u;
    }
    fs::path tmpPath = targetPath;
    tmpPath.replace_filename(tempNameStart(targetPath) + mark + ".tmp");
    return tmpPath;
}

/// Whether @a name is exactly what tempPathFor() makes after @a start. Native
/// strings, because a name in the folder need not convert to any other.
bool isTempName(const fs::path::string_type& name, const fs::path::string_type& start)
{
    using Char = fs::path::value_type;
    const fs::path::string_type end = fs::path(".tmp").native();
    const std::size_t markEnd = start.size() + MARK_LENGTH;
    return name.size() == markEnd + end.size() && name.compare(0, start.size(), start) == 0
        && name.compare(markEnd, end.size(), end) == 0
        && std::all_of(name.begin() + static_cast<std::ptrdiff_t>(start.size()),
                       name.begin() + static_cast<std::ptrdiff_t>(markEnd), [](Char c)
                       { return (c >= Char('0') && c <= Char('9'))
                             || (c >= Char('a') && c <= Char('z')); });
}

/// @a path in a form the system opens however long it is. Windows refuses one
/// of MAX_PATH characters or more, unless it is absolute and has a prefix that
/// turns the limit off. The temp name can be longer than the target's, so the
/// target can fit where its temp file does not.
fs::path openable(const fs::path& path)
{
#ifdef _WIN32
    std::error_code ec;
    const fs::path whole = fs::absolute(path, ec);
    std::wstring text = whole.lexically_normal().make_preferred().wstring();
    if (ec || text.size() < MAX_PATH || text.compare(0, 4, L"\\\\?\\") == 0)
    {
        return path;
    }
    const bool onServer = text.compare(0, 2, L"\\\\") == 0;  // \\server\share\...
    return onServer ? L"\\\\?\\UNC\\" + text.substr(2) : L"\\\\?\\" + text;
#else
    return path;
#endif
}

/// Deletes the temp files that a crash part way through a write of
/// @a targetPath left behind, once an hour older than @a targetPath, which has
/// just been written: both times come from the disk's own clock, which on a
/// shared folder is not this machine's. The write itself is done by then, so
/// nothing here may fail it.
void removeLeftoverTempFiles(const fs::path& targetPath) noexcept
{
    constexpr auto LEFTOVER_AGE = std::chrono::hours(1);
    try
    {
        // Of the temp file, so that Windows can open what is found there.
        const fs::path beside = openable(tempPathFor(targetPath, 0)).parent_path();
        const fs::path folder = beside.empty() ? fs::path(".") : beside;
        const fs::path::string_type start = fs::path(tempNameStart(targetPath)).native();
        const std::string targetName = targetPath.filename().u8string();
        std::error_code ec;
        const fs::file_time_type now = fs::last_write_time(targetPath, ec);
        const fs::directory_iterator end;
        for (fs::directory_iterator it = ec ? end : fs::directory_iterator(folder, ec);
             !ec && it != end; it.increment(ec))
        {
            const fs::path name = it->path().filename();
            std::error_code entryError;
            if (!isTempName(name.native(), start) || !it->is_regular_file(entryError))
            {
                continue;
            }
            const auto written = fs::last_write_time(it->path(), entryError);
            if (!entryError && now - written > LEFTOVER_AGE
                && fs::remove(it->path(), entryError))
            {
                Logger::info("Removed " + name.string() + ", left by an interrupted save of "
                             + targetName);
            }
        }
    }
    catch (...)
    {
        // A leftover that stays costs only its space.
    }
}

#ifdef _WIN32

// Writes @a contents to @a tmpPath. Returns true on success.
// @a outDurable is set to true if the contents reached disk (best-effort);
// on Windows we rely on MoveFileExW(MOVEFILE_WRITE_THROUGH) for the
// final rename step to flush, so this path uses FlushFileBuffers on
// the temp file directly.
bool writeTempFileAndFlush(const fs::path& tmpPath,
                           std::string_view contents)
{
    HANDLE h = ::CreateFileW(
        tmpPath.wstring().c_str(),
        GENERIC_WRITE,
        0,  // no sharing — we own the temp file exclusively
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    DWORD bytesWritten = 0;
    BOOL ok = ::WriteFile(
        h,
        contents.data(),
        static_cast<DWORD>(contents.size()),
        &bytesWritten,
        nullptr);
    if (!ok || bytesWritten != contents.size())
    {
        ::CloseHandle(h);
        ::DeleteFileW(tmpPath.wstring().c_str());
        return false;
    }

    // Flush file buffers to disk — Windows analogue of fsync(fd).
    if (!::FlushFileBuffers(h))
    {
        ::CloseHandle(h);
        ::DeleteFileW(tmpPath.wstring().c_str());
        return false;
    }
    ::CloseHandle(h);
    return true;
}

Status renameAtomic(const fs::path& tmpPath, const fs::path& targetPath)
{
    // MOVEFILE_REPLACE_EXISTING — overwrite the target.
    // MOVEFILE_WRITE_THROUGH    — return only after the new name is on disk.
    // Windows refuses the move while another replace, or a virus scanner, has
    // the target open. That lasts milliseconds, so wait for it a few times.
    constexpr int WAITS_MS[] = {5, 10, 20, 50, 100};
    for (std::size_t attempt = 0;; ++attempt)
    {
        if (::MoveFileExW(tmpPath.wstring().c_str(), targetPath.wstring().c_str(),
                          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            return Status::Ok;
        }
        const DWORD error = ::GetLastError();
        if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION)
            || attempt == std::size(WAITS_MS))
        {
            return Status::RenameFailed;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(WAITS_MS[attempt]));
    }
}

#else

// Writes @a contents to @a tmpPath and fsyncs it.
// Returns true on success. On failure, unlinks the temp file and sets
// @a outFailure to FsyncFailed or TempWriteFailed (open/write/close).
bool writeTempFileAndFlush(const fs::path& tmpPath,
                           std::string_view contents,
                           Status& outFailure)
{
    outFailure = Status::TempWriteFailed;
    // Whatever has that name already (a link, say) is unlinked first; unlink
    // never follows a link. The open is then exclusive and refuses a link, so the
    // write can only land in a file created right here.
    // 0644 — user-readable/writable, group/other read-only.
    ::unlink(tmpPath.c_str());
    int fd = ::open(
        tmpPath.c_str(),
        O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,
        S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (fd < 0)
    {
        return false;
    }

    // Write the full payload. A short write here is vanishingly
    // unlikely for regular files but possible — loop to be safe.
    const char* data = contents.data();
    size_t remaining = contents.size();
    while (remaining > 0)
    {
        ssize_t w = ::write(fd, data, remaining);
        if (w < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ::close(fd);
            ::unlink(tmpPath.c_str());
            return false;
        }
        data += w;
        remaining -= static_cast<size_t>(w);
    }

    // fsync: persist the file's data blocks.
    if (::fsync(fd) != 0)
    {
        // Data not durable; close, unlink, report.
        ::close(fd);
        outFailure = Status::FsyncFailed;
        ::unlink(tmpPath.c_str());
        return false;
    }

    if (::close(fd) != 0)
    {
        // close() can return EIO on NFS etc — treat as write failure.
        ::unlink(tmpPath.c_str());
        return false;
    }
    return true;
}

// Fsyncs the directory containing @a anyFile so the rename is durable.
// Returns true on success.
bool fsyncDirOf(const fs::path& anyFile)
{
    fs::path dirPath = anyFile.parent_path();
    if (dirPath.empty())
    {
        dirPath = ".";
    }
    int dirFd = ::open(dirPath.c_str(), O_RDONLY);
    if (dirFd < 0)
    {
        return false;
    }
    int rc = ::fsync(dirFd);
    ::close(dirFd);
    return rc == 0;
}

#endif

#ifdef VESTIGE_TEST_HOOKS
// Single-shot forced-failure flag. The hook is process-wide because the
// AtomicWrite helper is stateless; tests guard against cross-test
// leakage via `clearForcedFailure()` in TearDown. Not thread-safe — the
// test suite runs sequentially per ctest_discover_tests' default mode.
static bool g_forceFailureArmed = false;
static Status g_forceFailureStatus = Status::TempWriteFailed;
static int g_writesBeforeForcedFailure = 0;
static int g_flushesUntilFailure = -1;  // -1: none is forced
#endif

} // namespace

#ifdef VESTIGE_TEST_HOOKS
namespace TestHooks
{

void forceNextWriteFailure(Status status, int writesBefore)
{
    g_forceFailureArmed  = true;
    g_forceFailureStatus = status;
    g_writesBeforeForcedFailure = writesBefore;
}

void forceNextFlushFailure(int flushesBefore)
{
    g_flushesUntilFailure = flushesBefore;
}

void clearForcedFailure()
{
    g_forceFailureArmed  = false;
    g_flushesUntilFailure = -1;
}

std::filesystem::path nextTempPath(const std::filesystem::path& targetPath)
{
    return tempPathFor(targetPath, g_writeCount.load());
}

} // namespace TestHooks
#endif

bool flushFile(const fs::path& path)
{
#ifdef VESTIGE_TEST_HOOKS
    if (g_flushesUntilFailure >= 0 && g_flushesUntilFailure-- == 0)
    {
        return false;
    }
#endif
#ifdef _WIN32
    const HANDLE file = ::CreateFileW(openable(path).c_str(), GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    const bool isFlushed = ::FlushFileBuffers(file) != 0;
    ::CloseHandle(file);
#else
    const int file = ::open(path.c_str(), O_WRONLY | O_NOFOLLOW);
    if (file < 0)
    {
        return false;
    }
    const bool isFlushed = ::fsync(file) == 0;
    ::close(file);
#endif
    return isFlushed;
}

Status writeFile(const fs::path& givenPath, std::string_view contents)
{
    const fs::path targetPath = openable(givenPath);
    bool folderSynced = true;
#ifdef VESTIGE_TEST_HOOKS
    if (g_forceFailureArmed && g_writesBeforeForcedFailure > 0)
    {
        --g_writesBeforeForcedFailure;
    }
    else if (g_forceFailureArmed && g_forceFailureStatus == Status::DirFsyncFailed)
    {
        g_forceFailureArmed = false;
        folderSynced = false;
    }
    else if (g_forceFailureArmed)
    {
        g_forceFailureArmed = false;
        Logger::warning("AtomicWrite: forced failure hook returning "
                        + std::string(describe(g_forceFailureStatus))
                        + " for " + targetPath.string());
        return g_forceFailureStatus;
    }
#endif

    // Ensure parent dir exists — callers are allowed to pass a path
    // whose directory has never been created.
    std::error_code ec;
    if (!targetPath.parent_path().empty())
    {
        fs::create_directories(targetPath.parent_path(), ec);
        if (ec)
        {
            Logger::warning("AtomicWrite: could not create parent directory "
                            + targetPath.parent_path().string()
                            + ": " + ec.message());
            return Status::TempWriteFailed;
        }
    }

    // Tmp file sits in the same directory as the target so the
    // rename stays within one filesystem (required for atomicity).
    const fs::path tmpPath = openable(tempPathFor(targetPath, g_writeCount.fetch_add(1)));

#ifdef _WIN32
    if (!writeTempFileAndFlush(tmpPath, contents))
    {
        return Status::TempWriteFailed;
    }
    Status renameStatus = renameAtomic(tmpPath, targetPath);
    if (renameStatus != Status::Ok)
    {
        ::DeleteFileW(tmpPath.wstring().c_str());
        return renameStatus;
    }
    // MOVEFILE_WRITE_THROUGH covers the dir-fsync step.
#else
    Status writeFailure = Status::TempWriteFailed;
    if (!writeTempFileAndFlush(tmpPath, contents, writeFailure))
    {
        return writeFailure;
    }

    // rename(2): atomic on same-filesystem POSIX targets.
    if (::rename(tmpPath.c_str(), targetPath.c_str()) != 0)
    {
        ::unlink(tmpPath.c_str());
        return Status::RenameFailed;
    }

    // fsync the directory entry — without this, a crash can lose
    // the rename even though rename(2) returned success.
    folderSynced = fsyncDirOf(targetPath) && folderSynced;
#endif
    removeLeftoverTempFiles(targetPath);
    if (!folderSynced)
    {
        Logger::warning("AtomicWrite: " + targetPath.string() + " is written, but its folder "
                        "could not be flushed to the drive; a power cut in the next moments "
                        "could bring the old file back");
        return Status::DirFsyncFailed;
    }
    return Status::Ok;
}

const char* describe(Status s)
{
    switch (s)
    {
        case Status::Ok:              return "ok";
        case Status::TempWriteFailed: return "temp-write-failed";
        case Status::FsyncFailed:     return "fsync-failed";
        case Status::RenameFailed:    return "rename-failed";
        case Status::DirFsyncFailed:  return "dir-fsync-failed";
    }
    return "unknown";
}

} // namespace AtomicWrite
} // namespace Vestige
