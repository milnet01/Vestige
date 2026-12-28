// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file atomic_write.cpp
/// @brief Durable, atomic file writes.
#include "utils/atomic_write.h"

#include "core/logger.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <system_error>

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

/// The temp file of write @a number: "<target>.<process id>-<number>.tmp".
/// Two running copies, or two threads, that save one target at once each have
/// their own, so the rename can only publish a whole file.
fs::path tempPathFor(const fs::path& targetPath, unsigned number)
{
    fs::path tmpPath = targetPath;
    tmpPath += "." + std::to_string(processId()) + "-" + std::to_string(number) + ".tmp";
    return tmpPath;
}

/// Whether @a name is one tempPathFor() makes for a target called @a targetName.
bool isTempNameOf(const std::string& name, const std::string& targetName)
{
    const std::string prefix = targetName + ".";
    const std::string suffix = ".tmp";
    return name.size() > prefix.size() + suffix.size()
        && name.compare(0, prefix.size(), prefix) == 0
        && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0
        && name.find_first_not_of("0123456789-", prefix.size()) == name.size() - suffix.size();
}

/// Deletes the temp files that a crash part way through a write of
/// @a targetPath left behind: "<target>.tmp", the one name earlier versions
/// used, and numbered ones too old to belong to a write still running.
void removeLeftoverTempFiles(const fs::path& targetPath)
{
    constexpr auto LEFTOVER_AGE = std::chrono::hours(1);

    std::error_code ec;
    fs::path oldStyle = targetPath;
    oldStyle += ".tmp";
    if (!fs::is_directory(fs::symlink_status(oldStyle, ec)))
    {
        fs::remove(oldStyle, ec);
    }

    const fs::path folder = targetPath.has_parent_path() ? targetPath.parent_path() : fs::path(".");
    const std::string targetName = targetPath.filename().u8string();
    const fs::directory_iterator end;
    ec.clear();
    for (fs::directory_iterator it(folder, ec); !ec && it != end; it.increment(ec))
    {
        if (!isTempNameOf(it->path().filename().u8string(), targetName))
        {
            continue;
        }
        std::error_code entryError;
        const auto written = fs::last_write_time(it->path(), entryError);
        if (!entryError && fs::file_time_type::clock::now() - written > LEFTOVER_AGE)
        {
            fs::remove(it->path(), entryError);
        }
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
    BOOL ok = ::MoveFileExW(
        tmpPath.wstring().c_str(),
        targetPath.wstring().c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    return ok ? Status::Ok : Status::RenameFailed;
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
#endif

} // namespace

#ifdef VESTIGE_TEST_HOOKS
namespace TestHooks
{

void forceNextWriteFailure(Status status)
{
    g_forceFailureArmed  = true;
    g_forceFailureStatus = status;
}

void clearForcedFailure()
{
    g_forceFailureArmed  = false;
}

std::filesystem::path nextTempPath(const std::filesystem::path& targetPath)
{
    return tempPathFor(targetPath, g_writeCount.load());
}

} // namespace TestHooks
#endif

Status writeFile(const fs::path& targetPath, std::string_view contents)
{
#ifdef VESTIGE_TEST_HOOKS
    if (g_forceFailureArmed)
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
    const fs::path tmpPath = tempPathFor(targetPath, g_writeCount.fetch_add(1));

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
    removeLeftoverTempFiles(targetPath);
    // On Windows, MOVEFILE_WRITE_THROUGH covers the dir-fsync step.
    return Status::Ok;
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
    removeLeftoverTempFiles(targetPath);

    // fsync the directory entry — without this, a crash can lose
    // the rename even though rename(2) returned success.
    if (!fsyncDirOf(targetPath))
    {
        return Status::DirFsyncFailed;
    }

    return Status::Ok;
#endif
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
