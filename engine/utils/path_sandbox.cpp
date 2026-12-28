// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file path_sandbox.cpp
#include "utils/path_sandbox.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#ifdef _WIN32
#include <cwctype>
#endif

namespace fs = std::filesystem;

namespace Vestige::PathSandbox
{

namespace
{

/// @brief Cross-platform "this URI is (or tries to be) absolute / rooted".
///
/// `fs::path::is_absolute()` is platform-specific: a leading "/" is absolute on
/// POSIX but NOT on Windows (which wants a drive, e.g. "C:\"). Without this,
/// `base / "/etc/passwd"` *replaces* base on POSIX (→ rejected by the containment
/// check) but *appends* on Windows (→ resolves inside base → sandbox escape).
/// Reject any URI that is native-absolute, POSIX-rooted ("/"), UNC ("\\"), or
/// Windows drive-prefixed ("C:...") so the sandbox behaves identically everywhere.
bool isAbsoluteOrRooted(const std::string& uri)
{
    if (uri.empty())
        return false;
    if (uri.front() == '/' || uri.front() == '\\')
        return true;  // POSIX root or UNC / leading-separator escape
    if (fs::path(uri).is_absolute())
        return true;  // native-absolute (e.g. "C:\foo" on Windows)
    // Windows drive prefix ("C:foo" / "C:\foo") — not is_absolute() off Windows.
    if (uri.size() >= 2
        && std::isalpha(static_cast<unsigned char>(uri[0]))
        && uri[1] == ':')
        return true;
    return false;
}

/// @brief Returns `true` iff @a canon equals @a base or is a strict
///        descendant of @a base. AUDIT M16 separator-suffix rule.
bool insideOrEqual(const std::string& canon, const std::string& base)
{
    if (canon == base)
        return true;
    std::string baseWithSep = base;
    if (!baseWithSep.empty()
        && baseWithSep.back() != static_cast<char>(fs::path::preferred_separator))
    {
        baseWithSep.push_back(static_cast<char>(fs::path::preferred_separator));
    }
    return canon.compare(0, baseWithSep.size(), baseWithSep) == 0;
}

/// @brief Whether two file names name the same file in one folder. Windows
///        ignores case, and a canonical path there has the case on disk.
bool isSameFileName(const fs::path& a, const fs::path& b)
{
#ifdef _WIN32
    const std::wstring& left = a.native();
    const std::wstring& right = b.native();
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
#else
    return a == b;
#endif
}

/// @brief True when trusting @a target would cover far more than an asset
///        folder: a filesystem root, the user's home folder or a folder above
///        it, or a folder that holds the asset root @a canonRoot.
bool isTooBroadLinkTarget(const fs::path& target, const fs::path& canonRoot)
{
    const std::string targetStr = target.string();
    if (target == target.root_path())
        return true;
    if (insideOrEqual(canonRoot.string(), targetStr))
        return true;
    for (const char* var : {"HOME", "USERPROFILE"})
    {
        const char* home = std::getenv(var);
        if (home == nullptr || *home == '\0')
            continue;
        std::error_code ec;
        const auto canonHome = fs::weakly_canonical(fs::path(home), ec);
        if (!ec && insideOrEqual(canonHome.string(), targetStr))
            return true;
    }
    return false;
}

/// @brief Whether Windows takes the path part @a part for a device. It does so
///        in any folder, in any case, and whatever follows a dot or a colon.
bool isDevicePart(const std::string& part)
{
    std::string stem = part.substr(0, part.find_first_of(".:"));
    while (!stem.empty() && stem.back() == ' ')
        stem.pop_back();
    std::transform(stem.begin(), stem.end(), stem.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    for (const char* device : {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"})
    {
        if (stem == device)
            return true;
    }
    if (stem.compare(0, 3, "COM") != 0 && stem.compare(0, 3, "LPT") != 0)
        return false;
    const std::string port = stem.substr(3);
    // The superscript digits one to three, in UTF-8, count as well.
    return (port.size() == 1 && port[0] >= '1' && port[0] <= '9')
        || port == "\xC2\xB9" || port == "\xC2\xB2" || port == "\xC2\xB3";
}

/// @brief Whether opening @a path on this system would open a device.
bool opensDeviceHere([[maybe_unused]] const std::string& path)
{
#ifdef _WIN32
    return namesWindowsDevice(path);
#else
    return false;
#endif
}

}  // namespace

bool isSafeRelativeAsset(const std::string& path)
{
    if (isAbsoluteOrRooted(path))
        return false;

    std::string normalised = path;
    std::replace(normalised.begin(), normalised.end(), '\\', '/');
    for (const auto& part : fs::path(normalised))
    {
        if (part == "..")
            return false;
    }
    return true;
}

bool namesWindowsDevice(const std::string& path)
{
    std::string normalised = path;
    std::replace(normalised.begin(), normalised.end(), '\\', '/');
    for (const auto& part : fs::path(normalised))
    {
        if (isDevicePart(part.string()))
            return true;
    }
    return false;
}

std::string refusalReason(const std::string& path, const std::string& otherwise)
{
    return opensDeviceHere(path)
        ? "Windows reserves the name for a device; rename the file or folder"
        : otherwise;
}

std::string resolveUriIntoBase(const fs::path& base, const std::string& uri)
{
    if (uri.empty())
        return {};

    // Reject absolute / rooted URIs cross-platform before joining (see
    // isAbsoluteOrRooted) — otherwise "/etc/passwd" escapes the sandbox on
    // Windows, where it is treated as a relative sub-path rather than absolute.
    if (isAbsoluteOrRooted(uri) || opensDeviceHere(uri))
        return {};

    fs::path resolved = base / uri;
    std::error_code ec;
    auto canonical = fs::weakly_canonical(resolved, ec);
    if (ec)
        return {};

    auto canonicalBase = fs::weakly_canonical(base, ec);
    if (ec)
        return {};

    std::string canonStr = canonical.string();
    std::string baseStr = canonicalBase.string();
    return insideOrEqual(canonStr, baseStr) ? canonStr : std::string{};
}

std::string validateInsideRoots(const fs::path& absPath,
                                const std::vector<fs::path>& roots)
{
    if (opensDeviceHere(absPath.string()))
        return {};
    std::error_code ec;
    auto canon = fs::weakly_canonical(absPath, ec);
    if (ec)
        return {};

    std::string canonStr = canon.string();

    if (roots.empty())
        return canonStr;

    for (const auto& root : roots)
    {
        auto canonRoot = fs::weakly_canonical(root, ec);
        if (ec)
            continue;
        if (insideOrEqual(canonStr, canonRoot.string()))
            return canonStr;
    }
    return {};
}

std::string validateDirectlyInFolder(const fs::path& file, const fs::path& folder)
{
    if (folder.empty() || opensDeviceHere(file.string()))
        return {};
    std::error_code ec;
    const fs::path named = fs::absolute(folder, ec);
    if (ec)
        return {};
    const fs::path canonFolder = fs::weakly_canonical(named, ec);
    if (ec)
        return {};
    const fs::path canonParent = fs::weakly_canonical(named.parent_path(), ec);
    if (ec || canonFolder.parent_path() != canonParent
        || !isSameFileName(canonFolder.filename(), named.filename()))
        return {};  // the folder is a link

    const fs::path canonFile = fs::weakly_canonical(file, ec);
    if (ec || canonFile.parent_path() != canonFolder)
        return {};
    return canonFile.string();
}

std::vector<fs::path> linkedTargets(const fs::path& root)
{
    std::vector<fs::path> targets;
    std::error_code ec;
    const auto canonRoot = fs::weakly_canonical(root, ec);
    if (ec)
        return targets;
    fs::recursive_directory_iterator it(
        root, fs::directory_options::skip_permission_denied, ec);
    for (const fs::recursive_directory_iterator end; !ec && it != end; it.increment(ec))
    {
        std::error_code linkEc;
        if (!it->is_symlink(linkEc) || linkEc)
            continue;
        auto target = fs::canonical(it->path(), linkEc);  // fails on a dangling link
        if (!linkEc && !isTooBroadLinkTarget(target, canonRoot))
            targets.push_back(target);
    }
    return targets;
}

std::vector<fs::path> assetSandboxRoots(const fs::path& assetRoot)
{
    std::vector<fs::path> roots;
    auto addRoot = [&roots](const fs::path& p)
    {
        if (p.empty())
            return;
        std::error_code ec;
        auto canon = fs::weakly_canonical(p, ec);
        if (!ec && !canon.empty())
            roots.push_back(canon);
    };
    addRoot(assetRoot);
    for (const auto& target : linkedTargets(assetRoot))
    {
        addRoot(target);
    }
    return roots;
}

}  // namespace Vestige::PathSandbox
