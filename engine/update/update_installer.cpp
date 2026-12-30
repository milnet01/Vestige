// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_installer.cpp
#include "update/update_installer.h"

#include "update/stop_signal.h"
#include "update/update_folders.h"
#include "utils/asset_locator.h"
#include "utils/path_sandbox.h"

#include <miniz.h>

#include <chrono>
#include <cstdlib>
#include <utility>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <cerrno>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#ifndef VESTIGE_PACKAGE
#define VESTIGE_PACKAGE ""
#endif

namespace Vestige::Update
{

namespace
{

/// The running executable's absolute path, or empty if it cannot be read.
std::string selfExecutablePath()
{
#ifdef _WIN32
    wchar_t buffer[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (n == 0 || n >= std::size(buffer))
    {
        return {};
    }
    return std::filesystem::path(std::wstring(buffer, n)).string();
#else
    std::error_code ec;
    const auto p = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string{} : p.string();
#endif
}

/// True when @a path is @a dir or lies beneath it, compared lexically after
/// normalising both.
bool isUnder(std::string_view path, std::string_view dir)
{
    namespace fs = std::filesystem;
    const fs::path p = fs::path(std::string(path)).lexically_normal();
    const fs::path d = fs::path(std::string(dir)).lexically_normal();
    auto pi = p.begin();
    for (auto di = d.begin(); di != d.end(); ++di)
    {
        if (di->empty())
        {
            continue;  // a trailing separator on the directory
        }
        if (pi == p.end() || *pi != *di)
        {
            return false;
        }
        ++pi;  // only after a match, so it never steps past the end
    }
    return true;
}

}  // namespace

InstallKind detectInstall(std::string_view packageStamp, const char* appimageEnv,
                          const char* appdirEnv, std::string_view selfExePath)
{
    if (packageStamp == "windows-zip")
    {
        const std::filesystem::path app =
            std::filesystem::path(std::string(selfExePath)).parent_path();
        std::error_code ec;
        const bool isMsi = app.has_parent_path()
                           && std::filesystem::is_regular_file(
                               app.parent_path() / INSTALLED_BY_MSI_NAME, ec);
        return isMsi ? InstallKind::WindowsMsi : InstallKind::WindowsZip;
    }
    if (packageStamp != "linux")
    {
        return InstallKind::None;
    }
    const bool runtimeSet = appimageEnv && *appimageEnv && appdirEnv && *appdirEnv;
    if (runtimeSet && !selfExePath.empty() && isUnder(selfExePath, appdirEnv))
    {
        return InstallKind::AppImage;
    }
    return InstallKind::Tarball;
}

InstallKind detectInstall()
{
    return detectInstall(VESTIGE_PACKAGE, std::getenv("APPIMAGE"), std::getenv("APPDIR"),
                         selfExecutablePath());
}

// ---------------------------------------------------------------- arguments

namespace
{
std::vector<std::string>& launchArguments()
{
    static std::vector<std::string> args;
    return args;
}
}  // namespace

void setLaunchArguments(int argc, char** argv)
{
    launchArguments().assign(argv, argv + argc);
}

std::vector<std::string> userArguments(const std::vector<std::string>& argv,
                                       const char* appdirEnv)
{
    std::vector<std::string> out;
    size_t i = 1;  // argv[0] is the program
    if (appdirEnv && *appdirEnv && argv.size() >= 3 && argv[1] == "--assets"
        && isUnder(argv[2], appdirEnv))
    {
        i = 3;
    }
    for (; i < argv.size(); ++i)
    {
        out.push_back(argv[i]);
    }
    return out;
}

InstallContext currentInstallContext()
{
    InstallContext ctx;
    if (const char* appimage = std::getenv("APPIMAGE"))
    {
        ctx.appimagePath = appimage;
    }
    ctx.installDir = executableDir();
    ctx.relaunchArgs = userArguments(launchArguments(), std::getenv("APPDIR"));
    return ctx;
}

// ---------------------------------------------------------------- zip

std::string extractZip(std::string_view zip, const std::filesystem::path& dest)
{
    namespace fs = std::filesystem;
    mz_zip_archive archive{};
    if (!mz_zip_reader_init_mem(&archive, zip.data(), zip.size(), 0))
    {
        return "the download is not a readable zip";
    }
    std::string error;
    const mz_uint count = mz_zip_reader_get_num_files(&archive);
    for (mz_uint i = 0; i < count && error.empty(); ++i)
    {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&archive, i, &stat))
        {
            error = "the zip could not be read";
            break;
        }
        // Zip-slip guard: the entry must resolve inside dest.
        const std::string target = PathSandbox::resolveUriIntoBase(dest, stat.m_filename);
        if (target.empty())
        {
            error = std::string("the zip holds an unsafe path: ") + stat.m_filename;
            break;
        }
        std::error_code ec;
        if (mz_zip_reader_is_file_a_directory(&archive, i))
        {
            fs::create_directories(target, ec);
            continue;
        }
        fs::create_directories(fs::path(target).parent_path(), ec);
        size_t size = 0;
        void* data = mz_zip_reader_extract_to_heap(&archive, i, &size, 0);
        if (!data)
        {
            error = std::string("could not extract ") + stat.m_filename;
            break;
        }
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        mz_free(data);
        out.close();  // a full disk can show only here
        if (!out)
        {
            error = "could not write " + target;
        }
    }
    mz_zip_reader_end(&archive);
    return error;
}

// ---------------------------------------------------------------- command line

std::wstring joinWindowsArguments(const std::vector<std::wstring>& arguments)
{
    std::wstring line;
    for (const std::wstring& argument : arguments)
    {
        line += line.empty() ? L"\"" : L" \"";
        // A backslash is ordinary text to Windows unless a quote follows its
        // run; then each one, and the quote itself, needs a backslash more.
        std::size_t backslashes = 0;
        for (const wchar_t c : argument)
        {
            if (c == L'\\')
            {
                ++backslashes;
                line += c;
                continue;
            }
            if (c == L'"')
            {
                line.append(backslashes + 1, L'\\');
            }
            backslashes = 0;
            line += c;
        }
        line.append(backslashes, L'\\');  // the closing quote follows them
        line += L'"';
    }
    return line;
}

// ---------------------------------------------------------------- AppImage

#ifndef _WIN32
FileReplaceCalls systemFileReplaceCalls()
{
    return {[](int fd, unsigned mode) { return ::fchmod(fd, static_cast<mode_t>(mode)); },
            [](int fd) { return ::fsync(fd); },
            [](const char* from, const char* to) { return ::rename(from, to); }};
}

std::string replaceAppImage(const std::filesystem::path& image, std::string_view contents,
                            const std::string& version, const FileReplaceCalls& calls)
{
    namespace fs = std::filesystem;
    // The image's own folder, so the rename stays on one filesystem and is
    // atomic. A random name, created exclusively with mode 0600: nothing
    // planted at a guessable name is ever opened.
    const fs::path folder = image.parent_path();
    std::string temp = (folder / (".vestige-update-" + version + "-XXXXXX.part")).string();
    const int fd = mkstemps(temp.data(), 5);
    if (fd < 0)
    {
        return "the AppImage's folder is not writable";
    }
    const char* data = contents.data();
    std::size_t left = contents.size();
    bool ok = true;
    while (left > 0 && ok)
    {
        const ssize_t n = ::write(fd, data, left);
        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        ok = n > 0;
        if (ok)
        {
            data += n;
            left -= static_cast<std::size_t>(n);
        }
    }
    // The run permission first: the sync then puts it on the disk with the
    // contents. Set later, a power cut could keep the rename and lose it.
    ok = ok && calls.setMode(fd, 0755) == 0;
    ok = ok && calls.sync(fd) == 0;
    ok = (::close(fd) == 0) && ok;
    if (!ok)
    {
        ::unlink(temp.c_str());
        return "could not write the update";
    }
    if (calls.rename(temp.c_str(), image.c_str()) != 0)
    {
        const std::string reason = std::generic_category().message(errno);
        ::unlink(temp.c_str());
        return "could not replace the AppImage: " + reason;
    }
    // The rename reaches the disk with the folder. The new version is in
    // place whatever this returns, so a failure is not a failed update.
    const int folderFd = ::open(folder.empty() ? "." : folder.c_str(), O_RDONLY | O_DIRECTORY);
    if (folderFd >= 0)
    {
        calls.sync(folderFd);
        ::close(folderFd);
    }
    return {};
}
#endif

namespace
{

class AppImageInstaller final : public IInstaller
{
public:
    explicit AppImageInstaller(InstallContext ctx) : m_ctx(std::move(ctx)) {}

    std::string apply(std::string_view verified, const std::string& version) override
    {
        if (m_ctx.appimagePath.empty())
        {
            return "the AppImage's own path is unknown";
        }
#ifndef _WIN32
        const std::string error = replaceAppImage(m_ctx.appimagePath, verified, version);
        m_isInPlace = error.empty();
        return error;
#else
        // An AppImage cannot run on Windows; this keeps the path testable there.
        namespace fs = std::filesystem;
        const fs::path temp = m_ctx.appimagePath.parent_path()
            / (".vestige-update-" + version + ".part");
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                return "the AppImage's folder is not writable";
            }
            out.write(verified.data(), static_cast<std::streamsize>(verified.size()));
            out.flush();
            if (!out)
            {
                out.close();
                std::error_code ignore;
                fs::remove(temp, ignore);
                return "could not write the update";
            }
        }
        std::error_code ec;
        fs::rename(temp, m_ctx.appimagePath, ec);
        if (ec)
        {
            std::error_code ignore;
            fs::remove(temp, ignore);
            return "could not replace the AppImage: " + ec.message();
        }
        m_isInPlace = true;
        return {};
#endif
    }

    bool isInPlace() const override { return m_isInPlace; }

    std::string relaunch() override
    {
#ifdef _WIN32
        return "an AppImage cannot run on Windows";
#else
        // The new AppImage's runtime sets these for itself; the old runtime's
        // values would point it at our mount. Saved first, so a failed execv
        // leaves this running copy as it was.
        const char* const kRuntimeVars[] = {"APPDIR", "APPIMAGE", "ARGV0", "OWD"};
        std::vector<std::pair<const char*, std::string>> saved;
        for (const char* name : kRuntimeVars)
        {
            if (const char* value = std::getenv(name))
            {
                saved.emplace_back(name, value);
            }
            unsetenv(name);
        }
        const std::string path = m_ctx.appimagePath.string();
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(path.c_str()));
        for (auto& a : m_ctx.relaunchArgs)
        {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        execv(path.c_str(), argv.data());
        // execv only returns on failure: put the runtime's variables back.
        for (const auto& [name, value] : saved)
        {
            setenv(name, value.c_str(), 1);
        }
        return "could not start the new version";
#endif
    }

private:
    InstallContext m_ctx;
    bool m_isInPlace = false;
};

// ---------------------------------------------------------------- Windows zip

/// The swap helper. Paths arrive as parameters, never pasted into the text.
constexpr const char* kSwapScript = R"PS(
# $StartIn: the folder the user started Vestige from; empty for the install folder.
# $RunningExe: vestige.exe as Windows names the running one, whose path is short
# (C:\Users\RUNNER~1) where it was started by one; empty for $Install\vestige.exe.
# $MessageSeconds: how long a message stays; 0 is until the user closes it.
param([string]$Install, [string]$Staged, [string]$StagingRoot, [string]$StartIn, [string]$RunningExe, [int]$MessageSeconds = 0)
# Literal paths throughout: an install folder may contain [ or ], which
# -Path would read as a wildcard pattern.
$exe = Join-Path $Install 'vestige.exe'
$old = "$Install.old"
# Proves that .old is Vestige's while it is only partly moved back: without it no
# clean-up and no setup touches the folder (update_folders.h).
$note = Join-Path $old 'vestige-folder.txt'
$noteText = "Vestige's update made this folder and may delete it."
# False where a file of the user's has the note's name: that is never written or deleted.
function Test-NoteFree([string]$file) {
    if (-not (Test-Path -LiteralPath $file)) { return $true }
    try { @($noteText, "Vestige's setup made this folder and may delete it.") -ccontains [IO.File]::ReadAllText($file).TrimEnd("`r`n".ToCharArray()) }
    catch { $false }
}
function Write-Note([string]$folder) {
    $file = Join-Path $folder 'vestige-folder.txt'
    if (Test-NoteFree $file) { try { [IO.File]::WriteAllText($file, $noteText) } catch { } }
}
# What $folder holds besides Vestige's note.
function Get-AllButNote([string]$folder) {
    Get-ChildItem -LiteralPath $folder -Force | Where-Object { $_.FullName -ne $note -or -not (Test-NoteFree $note) }
}
# Not Split-Path: Windows PowerShell refuses -LiteralPath together with -Leaf.
$leaf = [IO.Path]::GetFileName($Install)
function Drop-Staging { Remove-Item -LiteralPath $StagingRoot -Recurse -Force -ErrorAction SilentlyContinue }
# The user's own arguments, as one ready-quoted command line.
$arguments = $env:VESTIGE_RELAUNCH_ARGUMENTS
Remove-Item Env:VESTIGE_RELAUNCH_ARGUMENTS -ErrorAction SilentlyContinue
# Not Start-Process: it reads [ and ] in either path as a wildcard pattern.
function Start-Vestige([string]$from = $Install, [string]$with = $arguments) {
    $how = New-Object Diagnostics.ProcessStartInfo
    $how.FileName = Join-Path $from 'vestige.exe'
    $how.Arguments = $with
    $how.WorkingDirectory = $from
    if ($StartIn -and (Test-Path -LiteralPath $StartIn -PathType Container)) { $how.WorkingDirectory = $StartIn }
    $how.UseShellExecute = $true
    $p = [Diagnostics.Process]::Start($how)
    $null = $p.Handle
    $p
}
# Starts the new build; false if it exits with an error within 20 s. ExitCode is
# only trusted once the handle was read (Start-Vestige does); a null code is not
# a failure.
function Test-NewBuild([string]$with) {
    $p = Start-Vestige $Install $with
    -not ($p.WaitForExit(20000) -and $null -ne $p.ExitCode -and $p.ExitCode -ne 0)
}

# Windows will not rename a folder while any file inside it is open, and a virus
# scanner opens new files. It soon lets go, so keep trying for a while.
function Rename-Patiently([string]$path, [string]$name) {
    $until = (Get-Date).AddSeconds(15)
    while ($true) {
        try { Rename-Item -LiteralPath $path -NewName $name -ErrorAction Stop; return $true }
        catch { if ((Get-Date) -gt $until) { return $false } }
        Start-Sleep -Milliseconds 250
    }
}

# Moves what is in $from into $to. A folder Windows will not move whole is
# gone through, so only a file that is itself held open stays behind. A link
# moves as a link, and Vestige's note stays.
function Move-Contents([string]$from, [string]$to) {
    foreach ($item in @(Get-AllButNote $from)) {
        $target = Join-Path $to $item.Name
        try {
            if ($item.PSIsContainer) { [IO.Directory]::Move($item.FullName, $target) }
            else { [IO.File]::Move($item.FullName, $target) }
        } catch {
            if ($item.PSIsContainer -and -not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                try { $null = [IO.Directory]::CreateDirectory($target); Move-Contents $item.FullName $target } catch { }
            }
        }
    }
    try { [IO.Directory]::Delete($from) } catch { }  # refuses a folder that still holds something
}

# Deletes the new version that failed. A folder of that name without a vestige.exe is
# not one. What cannot be deleted gets the note, so that a later start may.
function Drop-Aside([string]$aside) {
    if (-not (Test-Path -LiteralPath (Join-Path $aside 'vestige.exe') -PathType Leaf)) { return }
    Remove-Item -LiteralPath $aside -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path -LiteralPath $aside) { Write-Note $aside }
}

# Puts the old version back and returns the folder to start it from.
function Restore-Old {
    $aside = "$Install.update-failed"  # a start more than a day later removes a leftover .update-* folder
    Drop-Aside $aside
    $clear = -not (Test-Path -LiteralPath $Install) -or (Rename-Patiently $Install "$leaf.update-failed")
    if ($clear -and (Rename-Patiently $old $leaf)) {
        Drop-Aside $aside
        return $Install
    }
    # A file is still held open: go back file by file. Nothing moves until the
    # old vestige.exe has, because without it the old folder is the one to run.
    Remove-Item -LiteralPath $Install -Recurse -Force -ErrorAction SilentlyContinue
    Write-Note $old
    try {
        $null = [IO.Directory]::CreateDirectory($Install)
        [IO.File]::Move((Join-Path $old 'vestige.exe'), $exe)
    } catch {
        if (Test-NoteFree $note) { try { [IO.File]::Delete($note) } catch { } }
        return $old
    }
    Move-Contents $old $Install
    if (Test-Path -LiteralPath $old) {
        if (Get-AllButNote $old) {
            Write-Note $old  # a file of the user's may have had the name before
            # Where it still has: the list proves whose folder it is as well.
            if (-not (Test-NoteFree $note)) { try { [IO.File]::Copy((Join-Path $Install 'release-manifest.txt'), (Join-Path $old 'release-manifest.txt')) } catch { } }
        } else { try { [IO.File]::Delete($note); [IO.Directory]::Delete($old) } catch { } }
    }
    Drop-Aside $aside
    return $Install
}

function Show-Message([string]$text) {
    [Console]::WriteLine($text)  # for scripts/wintest_update_swap.ps1; the user has no console
    try { $null = (New-Object -ComObject WScript.Shell).Popup($text, $MessageSeconds, 'Vestige', 0x10030) } catch { }  # a warning, in front
}
# The old version runs from .old now, and the shortcuts lead to a folder without it.
function Show-WhereItIs {
    Show-Message "The update did not work. Your version of Vestige is whole, but it could not be put back in its folder, because another program has a file there open. Vestige and all your files are now in:`n`n$old`n`nUntil it is put back, start Vestige from there. To put it back, close Vestige, restart the computer, and move everything from that folder into this one, replacing what is there:`n`n$Install"
}
# Without one of these files the old version may not start.
function Show-WhatIsLeft {
    Show-Message "The update did not work. Your version of Vestige was put back, except for files whose places another program has open. They are still in:`n`n$old`n`nVestige puts them back when it starts and those places are free. If it does not start, or something looks wrong, restart the computer and start Vestige again."
}

$deadline = (Get-Date).AddSeconds(60)
while (Get-Process | Where-Object { $_.Path -and ($_.Path -eq $exe -or $_.Path -eq $RunningExe) }) {
    if ((Get-Date) -gt $deadline) { Drop-Staging; exit 1 }
    Start-Sleep -Milliseconds 250
}

# A leftover .old, which relaunch() found to be Vestige's, may hold files the
# user saved, so it is never deleted here: it moves aside, and the new build
# carries those files across. If it cannot move, stop here with the working
# install untouched.
try {
    if (Test-Path -LiteralPath $old) {
        $n = 1
        while (Test-Path -LiteralPath "$old-kept-$n") { $n++ }
        Rename-Item -LiteralPath $old -NewName "$leaf.old-kept-$n" -ErrorAction Stop
    }
} catch { Drop-Staging; Start-Vestige | Out-Null; exit 1 }

$renamed = $false
try {
    Rename-Item -LiteralPath $Install -NewName "$leaf.old" -ErrorAction Stop
    $renamed = $true
    Move-Item -LiteralPath $Staged -Destination $Install -ErrorAction Stop
    $works = Test-NewBuild $arguments
    # The user's arguments may be what it cannot use: an option it no longer
    # knows, an assets folder of an older version. Going back for that would
    # refuse every update, so it gets one start without them.
    if (-not $works -and $arguments) { $works = Test-NewBuild '' }
    if (-not $works) { throw 'new build exited with an error' }
    # Only now: while this folder is there, Vestige's setup knows an update is at work.
    Drop-Staging
} catch {
    # Touch the install only if this run moved it aside and can put it back.
    $from = $Install
    if ($renamed -and (Test-Path -LiteralPath $old)) { $from = Restore-Old }
    Drop-Staging
    Start-Vestige $from | Out-Null
    if ($from -eq $old) { Show-WhereItIs }
    elseif ((Test-Path -LiteralPath $old) -and (Get-AllButNote $old)) { Show-WhatIsLeft }
}
)PS";

#ifdef _WIN32
/// Carries the user's arguments to kSwapScript. Not a parameter: PowerShell
/// takes a parameter's value that starts with "-" for another parameter.
constexpr const wchar_t* RELAUNCH_ARGUMENTS_VARIABLE = L"VESTIGE_RELAUNCH_ARGUMENTS";

/// @a text, in the program's own 8-bit encoding as main()'s arguments are.
std::wstring widen(const std::string& text)
{
    const int size = static_cast<int>(text.size());
    std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_ACP, 0, text.data(), size,
                                                                   nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
    return wide;
}
#endif

/// @a path with each short 8.3 name (RUNNER~1) written out. Unchanged where it
/// has none, does not exist or this is not Windows.
std::filesystem::path longForm(const std::filesystem::path& path)
{
#ifdef _WIN32
    const DWORD needed = GetLongPathNameW(path.c_str(), nullptr, 0);
    std::wstring name(needed, L'\0');
    const DWORD length = GetLongPathNameW(path.c_str(), name.data(), needed);
    if (length > 0 && length < needed)
    {
        name.resize(length);
        return name;
    }
#endif
    return path;
}

class WindowsZipInstaller final : public IInstaller
{
public:
    explicit WindowsZipInstaller(InstallContext ctx)
        : m_ctx(std::move(ctx)), m_runningExe(m_ctx.installDir / "vestige.exe")
    {
        // The swap names folders after this one: by a short name it would leave
        // the user's "vestige 1" called "VESTIG~1".
        m_ctx.installDir = longForm(m_ctx.installDir);
    }

    std::string apply(std::string_view verified, const std::string& version) override
    {
        namespace fs = std::filesystem;
        const fs::path install = m_ctx.installDir;
        if (install.empty() || !install.has_parent_path())
        {
            return "the install folder is unknown";
        }
        if (const std::string inTheWay = whyNoRoomForOld(); !inTheWay.empty())
        {
            return inTheWay;
        }
        m_stagingRoot = install.parent_path() / (install.filename().string() + ".update-" + version);
        if (isTaken(m_stagingRoot) && !isVestigeFolder(m_stagingRoot))
        {
            return "something else has the name of the folder the update needs: "
                   + nameForLog(m_stagingRoot);
        }
        std::error_code ec;
        deleteTree(m_stagingRoot, StopSignal());
        fs::create_directories(m_stagingRoot, ec);
        if (ec || !noteAsVestiges(m_stagingRoot))
        {
            fs::remove(m_stagingRoot, ec);
            return "the folder holding Vestige is not writable, so it cannot update in place";
        }
        std::string error = extractZip(verified, m_stagingRoot);
        if (error.empty())
        {
            // The zip holds one top-level folder, vestige-<ver>-windows-x86_64/.
            int folders = 0;
            for (const auto& entry : fs::directory_iterator(m_stagingRoot, ec))
            {
                // The error_code overload: a stat failure must not throw out
                // of a function that reports errors as strings.
                std::error_code entryEc;
                if (entry.is_directory(entryEc))
                {
                    ++folders;
                    m_staged = entry.path();
                }
            }
            if (folders != 1 || !fs::is_regular_file(m_staged / "vestige.exe", ec))
            {
                error = "the download does not hold vestige.exe where expected";
            }
        }
        if (!error.empty())
        {
            std::error_code ignore;
            fs::remove_all(m_stagingRoot, ignore);
            m_staged.clear();
        }
        return error;
    }

    std::string relaunch() override
    {
        // A failed relaunch leaves the extracted copy unused: remove it.
        auto fail = [this](const std::string& message) {
            std::error_code ignore;
            std::filesystem::remove_all(m_stagingRoot, ignore);
            return message;
        };
        // Again: the user may have made it since apply().
        if (const std::string inTheWay = whyNoRoomForOld(); !inTheWay.empty())
        {
            return fail(inTheWay);
        }
#ifdef _WIN32
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path temp = fs::temp_directory_path(ec);
        if (ec)
        {
            return fail("could not find the temporary folder");
        }
        const fs::path script = temp / "vestige-update-swap.ps1";
        {
            std::ofstream out(script, std::ios::trunc);
            out << kSwapScript;
            out.close();  // a full disk can show only here
            if (!out)
            {
                return fail("could not write the update helper");
            }
        }
        wchar_t systemDir[MAX_PATH];
        const UINT n = GetSystemDirectoryW(systemDir, MAX_PATH);
        if (n == 0 || n >= MAX_PATH)
        {
            return fail("could not find Windows PowerShell");
        }
        const std::wstring powershell =
            std::wstring(systemDir, n) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
        auto quote = [](const std::wstring& s) { return joinWindowsArguments({s}); };
        std::wstring cmd = quote(powershell)
            + L" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + quote(script.wstring())
            + L" -Install " + quote(m_ctx.installDir.wstring())
            + L" -Staged " + quote(m_staged.wstring())
            + L" -StagingRoot " + quote(m_stagingRoot.wstring())
            + L" -RunningExe " + quote(m_runningExe.wstring());
        // A relative path among the user's arguments counts from their folder.
        const fs::path startIn = fs::current_path(ec);
        if (!ec && !fs::equivalent(startIn, m_ctx.installDir, ec))
        {
            cmd += L" -StartIn " + quote(startIn.wstring());
        }
        std::vector<std::wstring> wideArgs;
        for (const std::string& argument : m_ctx.relaunchArgs)
        {
            wideArgs.push_back(widen(argument));
        }
        const std::wstring arguments = joinWindowsArguments(wideArgs);
        if (!arguments.empty()
            && !SetEnvironmentVariableW(RELAUNCH_ARGUMENTS_VARIABLE, arguments.c_str()))
        {
            return fail("could not pass your start options to the update helper");
        }
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        // Start the helper outside the install folder: Windows will not rename
        // a folder that is a running process's working directory.
        const std::wstring workDir = m_ctx.installDir.parent_path().wstring();
        // Not DETACHED_PROCESS: without a console, Windows PowerShell ends at
        // once with exit code 0 and runs nothing. This gives it a hidden one.
        const BOOL started = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                                            CREATE_NO_WINDOW, nullptr, workDir.c_str(), &si, &pi);
        SetEnvironmentVariableW(RELAUNCH_ARGUMENTS_VARIABLE, nullptr);  // only for the helper
        if (!started)
        {
            return fail("could not start the update helper");
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return {};
#else
        (void)kSwapScript;
        return "the Windows update helper only runs on Windows";
#endif
    }

private:
    /// The helper names the old version `<install>.old`, and moves aside what has that
    /// name. Returns an error when that is not proven to be Vestige's, else empty.
    std::string whyNoRoomForOld() const
    {
        const std::filesystem::path old = withSuffix(m_ctx.installDir, ".old");
        if (!isTaken(old) || isVestigeFolder(old))
        {
            return {};
        }
        return "the update needs this name, but what has it is not known to be Vestige's: "
               + nameForLog(old) + ". It was left as it is. Move or rename it, and try again";
    }

    InstallContext m_ctx;
    std::filesystem::path m_runningExe;  ///< Named as this program was started.
    std::filesystem::path m_stagingRoot;
    std::filesystem::path m_staged;
};

}  // namespace

std::unique_ptr<IInstaller> installerFor(InstallKind kind, InstallContext context)
{
    switch (kind)
    {
        case InstallKind::AppImage:
            return std::make_unique<AppImageInstaller>(std::move(context));
        case InstallKind::WindowsZip:
            return std::make_unique<WindowsZipInstaller>(std::move(context));
        case InstallKind::None:
        case InstallKind::Tarball:
        case InstallKind::WindowsMsi:
            break;
    }
    return nullptr;
}

bool openInBrowser(const std::string& url)
{
    if (url.rfind("https://", 0) != 0)
    {
        return false;
    }
#ifdef _WIN32
    const std::wstring wide(url.begin(), url.end());  // the URLs opened here are ASCII
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return result > 32;
#else
    // Spawned with an argument vector, never through a shell. Double fork: the
    // intermediate child exits at once and is reaped here, so the browser
    // launcher is re-parented to init and never left as a zombie.
    const pid_t pid = fork();
    if (pid == 0)
    {
        const pid_t launcher = fork();
        if (launcher == 0)
        {
            execlp("xdg-open", "xdg-open", url.c_str(), static_cast<char*>(nullptr));
            _exit(127);
        }
        _exit(launcher < 0 ? 1 : 0);  // 1: nothing was started
    }
    if (pid < 0)
    {
        return false;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno != EINTR)
        {
            return false;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

namespace
{

/// Far longer than an update takes from its first file to the swap, a slow disk
/// and the helper's wait for Vestige to close included.
constexpr std::chrono::hours LEFTOVER_AGE{24};

/// True when @a path last changed over LEFTOVER_AGE ago. A time that far ahead
/// counts too: the clock was wrong then. One that cannot be read does not.
bool isLeftover(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto changed = std::filesystem::last_write_time(path, ec);
    const auto now = std::filesystem::file_time_type::clock::now();
    return !ec && (now - changed > LEFTOVER_AGE || changed - now > LEFTOVER_AGE);
}

}  // namespace

void sweepStaleUpdateFiles(const std::filesystem::path& appimagePath,
                           const std::filesystem::path& installDir)
{
    namespace fs = std::filesystem;
    // Names are compared as the system stores them: turning a name in another
    // language into a narrow string can throw on Windows.
    auto sweepBeside = [](const fs::path& folder, const fs::path::string_type& prefix,
                          const fs::path::string_type& suffix) {
        std::error_code ec;
        std::vector<fs::path> doomed;
        for (const auto& entry : fs::directory_iterator(folder, ec))
        {
            const fs::path::string_type name = entry.path().filename().native();
            std::error_code typeEc;
            const bool isDir = entry.is_directory(typeEc) && !entry.is_symlink(typeEc);
            if (!isDir && name.size() >= prefix.size() + suffix.size()
                && name.compare(0, prefix.size(), prefix) == 0
                && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0
                && isLeftover(entry.path()))
            {
                doomed.push_back(entry.path());
            }
        }
        for (const auto& path : doomed)
        {
            fs::remove_all(path, ec);
        }
    };
    if (!appimagePath.empty() && appimagePath.has_parent_path())
    {
        sweepBeside(appimagePath.parent_path(), fs::path(".vestige-update-").native(),
                    fs::path(".part").native());
    }
    if (!installDir.empty() && installDir.has_parent_path() && installDir.has_filename())
    {
        for (const fs::path& folder : updaterFolders(installDir))
        {
            if (isLeftover(folder) && isVestigeFolder(folder))
            {
                deleteTree(folder, StopSignal());
            }
        }
    }
}

}  // namespace Vestige::Update
