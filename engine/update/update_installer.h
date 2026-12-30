// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_installer.h
/// @brief How this copy of Vestige was installed, and so whether and how it
///        can update itself in place (3D_E-0729, spec §4.6).
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Vestige::Update
{

/// @brief The release package this build came from.
enum class InstallKind
{
    None,        ///< Not a release build (a developer build): never installs.
    AppImage,    ///< Linux AppImage: replaced in place.
    WindowsZip,  ///< Windows zip: the install folder is swapped by a helper.
    Tarball,     ///< Linux tarball: notes and a download link only.
    WindowsMsi,  ///< Windows .msi: as Tarball. Windows Installer owns the files, and its
                 ///< repair and uninstall go wrong when another program swaps them.
};

/// @brief Whether vestige.exe lies in a Windows install folder, so that what an update or
///        an installer left beside it is tidied.
constexpr bool isWindowsInstall(InstallKind kind)
{
    return kind == InstallKind::WindowsZip || kind == InstallKind::WindowsMsi;
}

/// @brief Decision behind detectInstall().
/// @param packageStamp The VESTIGE_PACKAGE value compiled in: "linux",
///        "windows-zip", or empty for a build release.yml did not make.
/// @param appimageEnv  $APPIMAGE, or nullptr when unset.
/// @param appdirEnv    $APPDIR, or nullptr when unset.
/// @param selfExePath  Absolute path of the running executable.
///
/// A "linux" build is an AppImage only when the AppImage runtime's variables
/// are set AND this executable lies under $APPDIR: child processes inherit
/// both variables, so a tarball build started from inside another AppImage
/// must not take that app's path for its own.
///
/// A "windows-zip" build is the .msi's when that put its note, INSTALLED_BY_MSI_NAME, in
/// the folder above the executable's.
InstallKind detectInstall(std::string_view packageStamp, const char* appimageEnv,
                          const char* appdirEnv, std::string_view selfExePath);

/// @brief detectInstall() for this process: the compiled-in stamp, the
///        environment and the running executable's path.
InstallKind detectInstall();

/// @brief Where this copy lives and how to start it again.
struct InstallContext
{
    std::filesystem::path appimagePath;     ///< $APPIMAGE (AppImage only).
    std::filesystem::path installDir;       ///< Folder holding vestige.exe (Windows).
    std::vector<std::string> relaunchArgs;  ///< The user's own arguments.
};

/// @brief Puts a verified update in place and starts it.
class IInstaller
{
public:
    virtual ~IInstaller() = default;

    /// @brief AppImage: replaces the file. Windows: stages the new folder
    ///        beside the install. Returns an error, or empty on success; on
    ///        error the installed version is untouched (INV-5).
    virtual std::string apply(std::string_view verified, const std::string& version) = 0;

    /// @brief Starts the new version. AppImage: execv, which does not return
    ///        on success. Windows: starts the swap helper; the caller then
    ///        exits. Returns an error if it could not.
    virtual std::string relaunch() = 0;

    /// @brief Whether apply() has replaced the program, so that the new version
    ///        starts next time even if relaunch() failed. False for an
    ///        installer that only makes the swap once relaunch() has worked.
    virtual bool isInPlace() const { return false; }
};

#ifndef _WIN32
/// @brief The system calls that make replacing the AppImage safe against a
///        power cut. Only their order does, so a test records it.
struct FileReplaceCalls
{
    std::function<int(int fd, unsigned mode)> setMode;
    std::function<int(int fd)> sync;
    std::function<int(const char* from, const char* to)> rename;
};

/// @brief fchmod, fsync and rename.
FileReplaceCalls systemFileReplaceCalls();

/// @brief Replaces @a image with an executable file holding @a contents. The
///        new file is on the disk, run permission included, before it takes the
///        old one's place, and its folder is synced after. Returns an error, or
///        empty on success; on error @a image is untouched.
std::string replaceAppImage(const std::filesystem::path& image, std::string_view contents,
                            const std::string& version,
                            const FileReplaceCalls& calls = systemFileReplaceCalls());
#endif

/// @brief The installer for @a kind; null for None, Tarball and WindowsMsi (INV-7).
std::unique_ptr<IInstaller> installerFor(InstallKind kind, InstallContext context);

/// @brief This process's context: $APPIMAGE, the executable's folder, and the
///        arguments recorded by setLaunchArguments().
InstallContext currentInstallContext();

/// @brief Records main()'s arguments so an update can relaunch with them.
void setLaunchArguments(int argc, char** argv);

/// @brief The user's own arguments: argv without the program name, and
///        without the `--assets <$APPDIR/...>` pair packaging/AppRun puts in
///        front (the new AppRun adds its own; the old path would point the new
///        build at the old build's assets).
std::vector<std::string> userArguments(const std::vector<std::string>& argv,
                                       const char* appdirEnv);

/// @brief Extracts a zip held in memory under @a dest. An entry whose path
///        would land outside @a dest is refused and nothing more is written.
///        Returns an error, or empty on success.
std::string extractZip(std::string_view zip, const std::filesystem::path& dest);

/// @brief @a arguments as the tail of a Windows command line, quoted so that the
///        program it starts reads back exactly these.
std::wstring joinWindowsArguments(const std::vector<std::wstring>& arguments);

/// @brief Opens an https page in the user's browser (xdg-open / the Windows
///        shell). Anything but https:// is refused. Returns false on failure.
bool openInBrowser(const std::string& url);

/// @brief Removes what a failed or interrupted update left behind: the
///        `.vestige-update-*` temp files beside the AppImage and the
///        `<install>.update-*` staging folders beside a Windows install.
///        One less than a day old is left alone: another running copy of
///        Vestige may be updating with it. Either path may be empty.
void sweepStaleUpdateFiles(const std::filesystem::path& appimagePath,
                           const std::filesystem::path& installDir);

}  // namespace Vestige::Update
