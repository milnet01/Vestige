// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file atomic_write.h
/// @brief Durable, atomic file writes.
///
/// Implements the write-temp-fsync-rename-fsync-dir dance that
/// POSIX requires for crash-safe file replacement. A crash mid-write
/// leaves either the old file intact or the new file fully written —
/// never a truncated hybrid. Matches the algorithm documented by
/// `write-file-atomic` (npm) and `atomic-write-file`, and called out
/// by Calvin Loncaric's "How to Durably Write a File on POSIX"
/// (https://calvin.loncaric.us/articles/CreateFile.html).
///
/// Steps:
///   1. Write payload to `.v<8 hex digits><7 digits or letters>.tmp`, a
///      name no other write has, in the same directory. The hex digits stand
///      for the target's file name. A later write of the same target deletes
///      one that a crash left behind, and nothing else.
///      (Same-directory is required so `rename(2)` stays atomic —
///      cross-filesystem rename falls back to copy+unlink.)
///   2. `fsync(tmp_fd)` — flush file contents to disk.
///   3. `rename(<temp file>, <target>)` — atomic on POSIX for
///      same-filesystem renames.
///   4. `fsync(dir_fd)` — persist the directory entry itself, so the
///      rename survives a power loss after the call returns.
///
/// Step 4 is the subtle one: `rename(2)` alone does not guarantee
/// the directory entry has been flushed, so a crash between
/// `rename` returning and the next checkpoint can leave the old
/// file after reboot.
///
/// Windows path uses `MoveFileExW(MOVEFILE_REPLACE_EXISTING |
/// MOVEFILE_WRITE_THROUGH)` which is documented to be atomic on
/// NTFS and synchronously flushed.
///
/// Slice 13.1 ships this for Settings. Save-games and any future
/// persistence layer should use the same helper — duplicating the
/// dance is the shortest path to a corrupted-file bug report.
#pragma once

#include <filesystem>
#include <string_view>

namespace Vestige
{
namespace AtomicWrite
{

/// @brief Result of an atomic write attempt.
enum class Status
{
    Ok,                 ///< Wrote, fsync'd, renamed, fsync'd directory.
    TempWriteFailed,    ///< Could not open / write the .tmp file.
    FsyncFailed,        ///< fsync on the .tmp file returned an error.
    RenameFailed,       ///< rename(.tmp, target) failed. The .tmp file is deleted.
    DirFsyncFailed,     ///< rename succeeded but directory fsync failed — target exists but durability is not guaranteed.
};

/// @brief Writes @a contents to @a targetPath atomically and durably.
///
/// Creates parent directories if missing. Does *not* throw on I/O
/// failure — returns a Status so callers can decide logging policy
/// (Settings logs a warning and falls back to in-memory state).
/// Overwrites an existing file. If the function returns anything
/// other than `Ok`, the target is either unchanged (old contents
/// still there) or the write was durable but the directory entry
/// may not have been flushed. Writes of one target may overlap, in this
/// process or another: the last rename wins, with its whole contents. On
/// Windows a target that something else holds open refuses the rename; it is
/// tried again for up to 0.2 s, then `RenameFailed` is returned and the old
/// contents stay.
///
/// @param targetPath Absolute or relative path to the final file.
/// @param contents   Bytes to write — may contain NULs.
/// @returns Status code; wasWritten() tells success from failure.
Status writeFile(const std::filesystem::path& targetPath,
                 std::string_view contents);

/// @brief True when the target holds the new contents: `Ok`, and
///        `DirFsyncFailed`, which some drives return for every write and which
///        writeFile() has logged. Anything else left the old contents.
constexpr bool wasWritten(Status s)
{
    return s == Status::Ok || s == Status::DirFsyncFailed;
}

/// @brief Returns once the contents of @a path, a file this program may write, are
///        on the disk and would survive a power cut. False when that failed.
bool flushFile(const std::filesystem::path& path);

/// @brief Human-readable label for a Status, for logging.
const char* describe(Status s);

#ifdef VESTIGE_TEST_HOOKS
/// @brief Test-only hooks. Gated behind `VESTIGE_TEST_HOOKS` so the
///        symbols are unreachable in production builds. Tests use these
///        to pin the rollback contract (Phase 10.9 Slice 12 Ed11
///        scene-envelope atomicity depends on it: a forced write
///        failure must leave the target file unchanged).
namespace TestHooks
{

/// @brief Causes the next call to `writeFile` to return @a status
///        without touching the filesystem, or, for `DirFsyncFailed`, after
///        writing the file as that status says. The flag self-clears after
///        firing once. Subsequent writes behave normally.
/// @param writesBefore How many writes still behave normally before that one.
void forceNextWriteFailure(Status status, int writesBefore = 0);

/// @brief Causes the next call to `flushFile` to return false.
/// @param flushesBefore How many calls still behave normally before that one.
void forceNextFlushFailure(int flushesBefore = 0);

/// @brief Resets any pending forced failure. Call from test TearDown
///        to avoid leaking state between tests.
void clearForcedFailure();

/// @brief The temp file the next write of @a targetPath will use, so a test
///        can put something in its way.
std::filesystem::path nextTempPath(const std::filesystem::path& targetPath);

} // namespace TestHooks
#endif

} // namespace AtomicWrite
} // namespace Vestige
