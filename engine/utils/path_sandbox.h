// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file path_sandbox.h
/// @brief Path-traversal guards reusable across the engine.
///
/// Three flavours:
///
///   - `isSafeRelativeAsset(path)` — for a path read from a file, before it is
///     stored. Refuses anything rooted or holding a `..` part, the same on
///     every platform.
///
///   - `resolveUriIntoBase(base, uri)` — for *relative* URIs (e.g. an asset
///     reference inside a glTF / scene-JSON that should resolve under a
///     scene-defined base directory). Returns the canonical path if it
///     stays inside `base` after resolution, empty string otherwise.
///
///   - `validateInsideRoots(abs, roots)` — for *already-absolute* paths
///     coming from trusted callers (editor file pickers, hard-coded
///     install-asset references). Returns the canonical path if it lies
///     inside any of `roots`, empty string otherwise.
///
/// Lifted from `gltf_loader.cpp::resolveUri` (originally Phase 5 / AUDIT
/// M16) to give every asset-loading entry-point a single canonical
/// implementation per Phase 10.9 Slice 5 D1. Adding a new asset loader
/// should never duplicate this dance — call `resolveUriIntoBase` /
/// `validateInsideRoots` directly.
///
/// AUDIT note (M16): the prefix-match step *must* compare against
/// `base + preferred_separator`, otherwise sibling directories that
/// share leading characters with the base (e.g. `/assets/foo` vs
/// `/assets/foo_evil/x.png`) silently slip past the check.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Vestige::PathSandbox
{

/// @brief Returns false if @a path is absolute, rooted, drive-prefixed or holds
///        a `..` part. Backslashes count as separators on every platform.
///        An empty path returns true: it means "no asset".
///        For a path read from a file, which is saved again: a name only
///        Windows refuses passes, so that a scene keeps it.
bool isSafeRelativeAsset(const std::string& path);

/// @brief Whether a part of @a path is a name Windows takes for a device
///        ("NUL", "com1.wav", "aux/a.png"). Opening one there can wait for
///        ever, so on Windows, and only there, the functions below refuse it.
bool namesWindowsDevice(const std::string& path);

/// @brief Why a function below refused @a path, for a log line: that Windows
///        reserves the name, where that is it, or else @a otherwise.
std::string refusalReason(const std::string& path,
                          const std::string& otherwise = "escapes sandbox");

/// @brief Resolves @a uri against @a base and ensures the result stays
///        inside @a base after canonicalisation.
///
/// @param base An existing or weakly-canonicalisable directory.
/// @param uri  Relative or absolute URI as a string. Empty input returns
///             empty output without warning (caller decides whether to
///             default-substitute, per Slice 5 D5).
/// @return     Canonical absolute path on success; empty string on
///             escape / canonicalisation failure / empty input.
std::string resolveUriIntoBase(const std::filesystem::path& base,
                               const std::string& uri);

/// @brief Validates that @a absPath, after canonicalisation, lies inside
///        one of @a roots.
///
/// The "lies inside" test is the same as `resolveUriIntoBase`:
/// equality with a root *or* strict descendancy (`canon` starts with
/// `root + preferred_separator`).
///
/// @param absPath Path to check (absolute or relative — relative inputs
///                are canonicalised against the current working dir).
/// @param roots   Allowed roots. Empty `roots` means "no sandbox active";
///                in that case the function returns the canonical path
///                unchanged. This keeps the helper drop-in for callers
///                during a staged rollout.
/// @return        Canonical absolute path on success; empty string on
///                escape / canonicalisation failure.
std::string validateInsideRoots(const std::filesystem::path& absPath,
                                const std::vector<std::filesystem::path>& roots);

/// @brief Validates that @a file lies directly in @a folder, and that
///        @a folder really is where its path says: neither the folder nor the
///        file may be a link that leads elsewhere.
///
/// For a folder that is trusted for its place, such as the one beside a scene:
/// `validateInsideRoots` would follow a linked root and trust its target. A
/// link further up, in the path to the folder's parent, is allowed.
///
/// @return Canonical path of the file; empty string when it does not.
std::string validateDirectlyInFolder(const std::filesystem::path& file,
                                     const std::filesystem::path& folder);

/// @brief Returns the canonical target of every symlink inside @a root.
///
/// A link placed inside the asset tree is a deliberate choice by whoever can
/// write that tree, so its target counts as part of the tree: pass these as
/// extra roots to `validateInsideRoots`. A target that is a filesystem root,
/// the home folder or a folder above it, or a folder holding @a root is left
/// out, since it would cover far more than assets. Containment is still tested on
/// canonical paths, so `..` cannot climb out of a target. The walk does not
/// follow links, so a link found inside a target is not trusted. Dangling
/// links and unreadable directories are skipped.
std::vector<std::filesystem::path> linkedTargets(const std::filesystem::path& root);

/// @brief The sandbox roots for assets kept in @a assetRoot: the root itself
///        and the targets `linkedTargets` returns for it, each canonical.
///        The working directory is not a root.
std::vector<std::filesystem::path> assetSandboxRoots(const std::filesystem::path& assetRoot);

}  // namespace Vestige::PathSandbox
