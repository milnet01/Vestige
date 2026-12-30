// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_update_installer.cpp
/// @brief 3D_E-0729 installers: which kinds may install (INV-7), a failed
///        install leaves the old version whole (INV-5), the zip is unpacked
///        safely, and a relaunch drops AppRun's --assets pair. Temp dirs only;
///        nothing is executed.

#include <gtest/gtest.h>

#include "editor/panels/update_dialog.h"
#include "update/update_folders.h"
#include "update/update_installer.h"
#include "update/windows_app_list.h"
#include "utils/asset_locator.h"

#include "test_helpers.h"

#include <miniz.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <thread>
#else
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;

namespace Vestige::Update::Test
{
namespace
{

class UpdateInstallerTest : public ::testing::Test
{
protected:
    fs::path m_root;

    void SetUp() override
    {
        m_root = fs::temp_directory_path()
               / ("vestige_update_installer_" + ::Vestige::Testing::vestigeTestStamp());
        fs::remove_all(m_root);
        fs::create_directories(m_root);
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::permissions(m_root, fs::perms::owner_all, fs::perm_options::add, ec);
        fs::remove_all(m_root, ec);
    }

    static std::string read(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    }
    static void write(const fs::path& p, const std::string& text)
    {
        std::ofstream(p, std::ios::binary) << text;
    }
    /// A zip in memory holding @a files (name -> contents).
    static std::string makeZip(const std::vector<std::pair<std::string, std::string>>& files)
    {
        mz_zip_archive zip{};
        EXPECT_TRUE(mz_zip_writer_init_heap(&zip, 0, 0));
        for (const auto& [name, data] : files)
        {
            EXPECT_TRUE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(),
                                              MZ_DEFAULT_COMPRESSION));
        }
        void* buf = nullptr;
        size_t size = 0;
        EXPECT_TRUE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
        const std::string out(static_cast<const char*>(buf), size);
        mz_free(buf);
        mz_zip_writer_end(&zip);
        return out;
    }
};

/// An installer whose restart always fails.
struct CannotRestart final : IInstaller
{
    explicit CannotRestart(bool inPlace) : m_inPlace(inPlace) {}
    std::string apply(std::string_view, const std::string&) override { return {}; }
    std::string relaunch() override { return "it did not start"; }
    bool isInPlace() const override { return m_inPlace; }
    bool m_inPlace;
};

// 3D_E-1549: on Windows a failed restart throws the unpacked version away, and
// the window said it was installed.
TEST(UpdateDialogRestart, AFailedRestartSaysWhetherTheUpdateIsInstalled_1549)
{
    UpdateDialog dialog;
    CannotRestart swapsLater(false);
    dialog.onInstallDone("", &swapsLater);
    EXPECT_NE(std::string(dialog.failedHeadline()).find("was not installed"), std::string::npos)
        << dialog.failedHeadline();
    CannotRestart replaced(true);
    dialog.onInstallDone("", &replaced);
    EXPECT_NE(std::string(dialog.failedHeadline()).find("is installed"), std::string::npos)
        << dialog.failedHeadline();
    // The file stays replaced, whatever a second try does.
    dialog.onInstallDone(CANCELLED_ERROR, nullptr);
    EXPECT_NE(std::string(dialog.failedHeadline()).find("earlier update is installed"),
              std::string::npos) << dialog.failedHeadline();
}

// INV-7
TEST_F(UpdateInstallerTest, OnlyAppImageAndWindowsZipCanInstall)
{
    EXPECT_EQ(installerFor(InstallKind::None, {}), nullptr);
    EXPECT_EQ(installerFor(InstallKind::Tarball, {}), nullptr);
    EXPECT_NE(installerFor(InstallKind::AppImage, {}), nullptr);
    EXPECT_NE(installerFor(InstallKind::WindowsZip, {}), nullptr);
}

// 3D_E-S0803 INV-9
TEST_F(UpdateInstallerTest, ACopyFromTheMsiIsKnownAndNeverSwapped)
{
    const std::string exe = (m_root / "app/vestige.exe").string();
    const auto kind = [&exe] { return detectInstall("windows-zip", nullptr, nullptr, exe); };
    fs::create_directories(m_root / "app");
    EXPECT_EQ(kind(), InstallKind::WindowsZip);
    // In app itself it says nothing: a carry could have brought it there.
    write(m_root / "app" / INSTALLED_BY_MSI_NAME, "");
    EXPECT_EQ(kind(), InstallKind::WindowsZip);
    write(m_root / INSTALLED_BY_MSI_NAME, "");
    EXPECT_EQ(kind(), InstallKind::WindowsMsi);
    EXPECT_EQ(installerFor(kind(), {}), nullptr);
    EXPECT_EQ(detectInstall("", nullptr, nullptr, exe), InstallKind::None);
}

TEST_F(UpdateInstallerTest, AppImageIsReplacedAndExecutable)
{
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    InstallContext ctx;
    ctx.appimagePath = image;
    auto installer = installerFor(InstallKind::AppImage, ctx);
    EXPECT_FALSE(installer->isInPlace());
    ASSERT_EQ(installer->apply("new build", "0.1.76"), "");
    EXPECT_TRUE(installer->isInPlace());
    EXPECT_EQ(read(image), "new build");
    EXPECT_NE(fs::status(image).permissions() & fs::perms::owner_exec, fs::perms::none);
    EXPECT_EQ(std::distance(fs::directory_iterator(m_root), fs::directory_iterator{}), 1)
        << "a temporary file was left behind";
}

#ifndef _WIN32
// A power cut keeps only what was synced: the contents and the run permission
// before the new file takes the old one's place, the new name after.
TEST_F(UpdateInstallerTest, AppImageIsSyncedWithItsModeBeforeTheRenameAndItsFolderAfter)
{
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    std::vector<std::string> order;
    const FileReplaceCalls real = systemFileReplaceCalls();
    FileReplaceCalls recorded;
    recorded.setMode = [&](int fd, unsigned mode)
    {
        order.push_back(mode == 0755 ? "mode 0755" : "another mode");
        return real.setMode(fd, mode);
    };
    recorded.sync = [&](int fd)
    {
        struct stat info{};
        const bool isFolder = ::fstat(fd, &info) == 0 && S_ISDIR(info.st_mode);
        order.push_back(isFolder ? "sync folder" : "sync file");
        return real.sync(fd);
    };
    recorded.rename = [&](const char* from, const char* to)
    {
        order.push_back("rename");
        return real.rename(from, to);
    };
    ASSERT_EQ(replaceAppImage(image, "new build", "0.1.76", recorded), "");
    EXPECT_EQ(order, (std::vector<std::string>{"mode 0755", "sync file", "rename", "sync folder"}));
    EXPECT_EQ(read(image), "new build");

    // Not on the disk: the old file stays.
    recorded.sync = [](int) { return -1; };
    EXPECT_NE(replaceAppImage(image, "newer build", "0.1.77", recorded), "");
    EXPECT_EQ(read(image), "new build");
    EXPECT_EQ(std::distance(fs::directory_iterator(m_root), fs::directory_iterator{}), 1);
}
#endif

// INV-5
TEST_F(UpdateInstallerTest, FailedAppImageInstallLeavesTheOldFileWhole)
{
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    fs::permissions(m_root, fs::perms::owner_write, fs::perm_options::remove);
    if (std::ofstream(m_root / "probe"))
    {
        GTEST_SKIP() << "running with permission to write a read-only folder (root?)";
    }
    InstallContext ctx;
    ctx.appimagePath = image;
    EXPECT_NE(installerFor(InstallKind::AppImage, ctx)->apply("new", "0.1.76"), "");
    fs::permissions(m_root, fs::perms::owner_write, fs::perm_options::add);
    EXPECT_EQ(read(image), "old");
    EXPECT_EQ(std::distance(fs::directory_iterator(m_root), fs::directory_iterator{}), 1);
}

TEST_F(UpdateInstallerTest, WindowsZipIsStagedBesideTheInstall)
{
    const fs::path install = m_root / "vestige-0.1.75-windows-x86_64";
    fs::create_directories(install);
    write(install / "vestige.exe", "old");
    InstallContext ctx;
    ctx.installDir = install;
    auto installer = installerFor(InstallKind::WindowsZip, ctx);
    const auto zip = makeZip({{"vestige-0.1.76-windows-x86_64/vestige.exe", "new"},
                              {"vestige-0.1.76-windows-x86_64/assets/a.txt", "asset"}});
    ASSERT_EQ(installer->apply(zip, "0.1.76"), "");
    EXPECT_FALSE(installer->isInPlace());
    const fs::path staged = m_root / "vestige-0.1.75-windows-x86_64.update-0.1.76"
                          / "vestige-0.1.76-windows-x86_64";
    EXPECT_EQ(read(staged / "vestige.exe"), "new");
    EXPECT_EQ(read(staged / "assets" / "a.txt"), "asset");
    EXPECT_EQ(read(install / "vestige.exe"), "old");  // untouched until the helper runs
}

TEST_F(UpdateInstallerTest, WindowsZipWithoutTheExeIsRejectedAndCleanedUp)
{
    const fs::path install = m_root / "vestige";
    fs::create_directories(install);
    InstallContext ctx;
    ctx.installDir = install;
    auto installer = installerFor(InstallKind::WindowsZip, ctx);
    EXPECT_NE(installer->apply(makeZip({{"vestige.exe", "flat, no folder"}}), "0.1.76"), "");
    EXPECT_FALSE(fs::exists(m_root / "vestige.update-0.1.76"));
}

#ifndef _WIN32
// 3D_E-1550: a small file reaches the disk only as its stream closes, so a full
// disk showed nowhere and the cut-off files were installed.
TEST_F(UpdateInstallerTest, WindowsZipOnAFullDiskIsRejectedAndCleanedUp_1550)
{
    const fs::path install = m_root / "vestige";
    fs::create_directories(install);
    InstallContext ctx;
    ctx.installDir = install;
    auto installer = installerFor(InstallKind::WindowsZip, ctx);
    const auto zip = makeZip({{"vestige-0.1.76/vestige.exe", std::string(100, 'x')}});
    std::string error;
    {
        const ::Vestige::Testing::ScopedFileSizeLimit fullDisk(64);  // the note fits
        error = installer->apply(zip, "0.1.76");
    }
    EXPECT_NE(error, "");
    EXPECT_FALSE(fs::exists(m_root / "vestige.update-0.1.76"));
}
#endif

TEST_F(UpdateInstallerTest, ZipEntriesCannotEscapeTheirFolder)
{
    const fs::path dest = m_root / "dest";
    fs::create_directories(dest);
    const auto evil = makeZip({{"ok.txt", "fine"}, {"../escaped.txt", "evil"}});
    EXPECT_NE(extractZip(evil, dest), "");
    EXPECT_FALSE(fs::exists(m_root / "escaped.txt"));
}

// C-693
#ifndef _WIN32
TEST_F(UpdateInstallerTest, AppImageTempFileIsNotAPlantedLink)
{
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    const fs::path victim = m_root / "victim.txt";
    write(victim, "precious");
    fs::create_symlink(victim, m_root / ".vestige-update-0.1.76.part");
    InstallContext ctx;
    ctx.appimagePath = image;
    ASSERT_EQ(installerFor(InstallKind::AppImage, ctx)->apply("new build", "0.1.76"), "");
    EXPECT_EQ(read(victim), "precious") << "the update wrote through a link at the temp name";
    EXPECT_EQ(read(image), "new build");
}
#endif

/// Makes @a path look last changed @a age ago; a negative age is in the future.
void setAge(const fs::path& path, std::chrono::hours age)
{
    fs::last_write_time(path, fs::file_time_type::clock::now() - age);
}

// C-694
TEST_F(UpdateInstallerTest, SweepRemovesLeftoversFromFailedUpdates)
{
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    write(m_root / ".vestige-update-0.1.70.part", "half");
    write(m_root / ".vestige-update-0.1.71-abc123.part", "half");
    write(m_root / "notes.txt", "mine");
    const fs::path install = m_root / "vestige";
    fs::create_directories(install);
    fs::create_directories(install.string() + ".update-0.1.70" );
    write(install.string() + ".update-0.1.70/vestige.exe", "x");
    fs::create_directories(m_root / "other.update-1");
    fs::create_directories(m_root / "vestige.update-notes");
    fs::create_directories(m_root / "vestige.update-failed");
    fs::create_directories(m_root / "vestige.update-carry-12");
    fs::create_directories(m_root / "vestige.update-0.1.69");
    write(m_root / "vestige.update-0.1.69/photo.jpg", "the user's own folder");
    for (const auto& entry : fs::directory_iterator(m_root))
    {
        setAge(entry.path(), std::chrono::hours(48));
    }
    // Written while the clock was wrong. An hour ahead is no more than a clock
    // set back since.
    write(m_root / ".vestige-update-0.1.72.part", "half");
    setAge(m_root / ".vestige-update-0.1.72.part", std::chrono::hours(-48));
    write(m_root / ".vestige-update-0.1.73.part", "half");
    setAge(m_root / ".vestige-update-0.1.73.part", std::chrono::hours(-1));

    sweepStaleUpdateFiles(image, install);

    EXPECT_FALSE(fs::exists(m_root / ".vestige-update-0.1.70.part"));
    EXPECT_FALSE(fs::exists(m_root / ".vestige-update-0.1.71-abc123.part"));
    EXPECT_FALSE(fs::exists(m_root / ".vestige-update-0.1.72.part"));
    EXPECT_TRUE(fs::exists(m_root / ".vestige-update-0.1.73.part"));
    EXPECT_FALSE(fs::exists(install.string() + ".update-0.1.70"));
    EXPECT_TRUE(fs::exists(image));
    EXPECT_TRUE(fs::exists(install));
    EXPECT_TRUE(fs::exists(m_root / "notes.txt"));
    EXPECT_TRUE(fs::exists(m_root / "other.update-1"));
    EXPECT_FALSE(fs::exists(m_root / "vestige.update-failed"));
    EXPECT_FALSE(fs::exists(m_root / "vestige.update-carry-12"));
    EXPECT_TRUE(fs::exists(m_root / "vestige.update-notes")) << "no name the updater gives";
    EXPECT_TRUE(fs::exists(m_root / "vestige.update-0.1.69/photo.jpg"));
}

TEST_F(UpdateInstallerTest, AnUpdateDoesNotDeleteAFolderThatIsNotVestiges)
{
    const fs::path install = m_root / "vestige";
    fs::create_directories(install);
    fs::create_directories(m_root / "vestige.update-0.1.76");
    write(m_root / "vestige.update-0.1.76/photo.jpg", "the user's own folder");
    InstallContext ctx;
    ctx.installDir = install;
    EXPECT_NE(installerFor(InstallKind::WindowsZip, ctx)
                  ->apply(makeZip({{"vestige-0.1.76/vestige.exe", "new"}}), "0.1.76"), "");
    EXPECT_EQ(read(m_root / "vestige.update-0.1.76/photo.jpg"), "the user's own folder");
}

// The helper would move it aside, as it does with a version left there.
TEST_F(UpdateInstallerTest, AnUpdateStopsAtAnOldFolderThatIsNotVestiges)
{
    const fs::path install = m_root / "vestige";
    fs::create_directories(install);
    write(install / "vestige.exe", "old");
    fs::create_directories(m_root / "vestige.old");
    write(m_root / "vestige.old/photo.jpg", "the user's own folder");
    InstallContext ctx;
    ctx.installDir = install;
    const auto installer = installerFor(InstallKind::WindowsZip, ctx);
    const auto zip = makeZip({{"vestige-0.1.76/vestige.exe", "new"}});
    const std::string error = installer->apply(zip, "0.1.76");
    EXPECT_NE(error.find("vestige.old"), std::string::npos) << error;
    EXPECT_FALSE(fs::exists(m_root / "vestige.update-0.1.76"));

    // One made between the two steps.
    fs::rename(m_root / "vestige.old", m_root / "photos");
    ASSERT_EQ(installer->apply(zip, "0.1.76"), "");
    fs::rename(m_root / "photos", m_root / "vestige.old");
    const std::string later = installer->relaunch();
    EXPECT_NE(later.find("vestige.old"), std::string::npos) << later;
    EXPECT_FALSE(fs::exists(m_root / "vestige.update-0.1.76"));
    EXPECT_EQ(read(m_root / "vestige.old/photo.jpg"), "the user's own folder");
    EXPECT_EQ(read(install / "vestige.exe"), "old");
}

// 3D_E-1552: opening a second Vestige while the first updates deleted the
// folder, or part of it, just before it was swapped in.
TEST_F(UpdateInstallerTest, SweepLeavesAnUpdateInProgressAlone_1552)
{
    const fs::path install = m_root / "vestige";
    fs::create_directories(install);
    InstallContext ctx;
    ctx.installDir = install;
    ASSERT_EQ(installerFor(InstallKind::WindowsZip, ctx)
                  ->apply(makeZip({{"vestige-2/vestige.exe", "new"}}), "2"), "");
    sweepStaleUpdateFiles({}, install);
    EXPECT_EQ(read(m_root / "vestige.update-2" / "vestige-2" / "vestige.exe"), "new");

#ifndef _WIN32
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    const FileReplaceCalls real = systemFileReplaceCalls();
    FileReplaceCalls calls = real;
    calls.rename = [&](const char* from, const char* to)
    {
        sweepStaleUpdateFiles(image, {});  // the second copy starts here
        return real.rename(from, to);
    };
    EXPECT_EQ(replaceAppImage(image, "new", "2", calls), "");
    EXPECT_EQ(read(image), "new");
#endif
}

TEST_F(UpdateInstallerTest, SweepWithNoPathsDoesNothing)
{
    sweepStaleUpdateFiles({}, {});
    SUCCEED();
}

TEST(UpdateRelaunch, DropsAppRunsAssetsPairAndKeepsTheUsersArguments)
{
    const char* appdir = "/tmp/.mount_Vabc";
    EXPECT_EQ(userArguments({"vestige", "--assets", "/tmp/.mount_Vabc/usr/share/vestige/assets",
                             "--scene", "a.scene"},
                            appdir),
              (std::vector<std::string>{"--scene", "a.scene"}));
    // A user's own --assets pointing elsewhere is kept.
    EXPECT_EQ(userArguments({"vestige", "--assets", "/home/u/assets"}, appdir),
              (std::vector<std::string>{"--assets", "/home/u/assets"}));
    EXPECT_EQ(userArguments({"vestige", "--play"}, nullptr),
              (std::vector<std::string>{"--play"}));
}

// 3D_E-1549: the rules CommandLineToArgvW and the C++ runtime read by.
TEST(UpdateRelaunch, WindowsArgumentsAreQuotedToReadBackTheSame_1549)
{
    EXPECT_EQ(joinWindowsArguments({}), L"");
    const std::vector<std::wstring> arguments = {
        L"--assets", L"C:\\my maps\\", L"", L"say \"hi\"", L"a\\\"b", L"C:\\x\\y"};
    const std::wstring line = joinWindowsArguments(arguments);
    // Not inside the macro: Visual Studio 2022 garbles a raw string there that
    // holds both quotes and backslashes.
    const std::wstring expected = LR"("--assets" "C:\my maps\\" "" "say \"hi\"" "a\\\"b" "C:\x\y")";
    EXPECT_EQ(line, expected);
#ifdef _WIN32
    int count = 0;
    wchar_t** read = CommandLineToArgvW((L"vestige.exe " + line).c_str(), &count);
    ASSERT_NE(read, nullptr);
    EXPECT_EQ(std::vector<std::wstring>(read + 1, read + count), arguments);
    LocalFree(read);
#endif
}

// The setup .exe makes the entry under this id; Vestige corrects the version there.
TEST(WindowsAppListTest, TheSetupScriptHasTheSameId)
{
    std::ifstream in(fs::path(VESTIGE_ROOT_CMAKELISTS).parent_path() / "packaging" / "windows"
                     / "vestige.iss");
    std::stringstream script;
    script << in.rdbuf();
    // Inno Setup writes an opening brace twice.
    EXPECT_NE(script.str().find("\nAppId={" + std::string(SETUP_APP_ID) + "\n"), std::string::npos);
}

#ifdef _WIN32
// 3D_E-S0803 INV-8, on a key of its own below HKEY_CURRENT_USER.
class AppListEntryTest : public UpdateInstallerTest
{
protected:
    const std::string m_key = "Software\\VestigeTest_" + ::Vestige::Testing::vestigeTestStamp();

    void TearDown() override
    {
        RegDeleteKeyA(HKEY_CURRENT_USER, m_key.c_str());
        UpdateInstallerTest::TearDown();
    }
    void setText(const wchar_t* name, const std::wstring& text) const
    {
        RegSetKeyValueW(HKEY_CURRENT_USER, std::wstring(m_key.begin(), m_key.end()).c_str(), name,
                        REG_SZ, text.c_str(),
                        static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
    }
    std::string shownVersion() const
    {
        char text[64] = {};
        DWORD size = sizeof(text);
        RegGetValueA(HKEY_CURRENT_USER, m_key.c_str(), "DisplayVersion", RRF_RT_REG_SZ, nullptr, text,
                     &size);
        return text;
    }
};

TEST_F(AppListEntryTest, ShowsTheRunningVersionAfterAnUpdate_INV8)
{
    fs::create_directories(m_root / "Vestige" / "app");
    // Inno Setup writes the folder with a backslash at the end.
    setText(L"InstallLocation", (m_root / "vestige").wstring() + L"\\");
    setText(L"DisplayVersion", L"0.1.79");
    showVersionInAppList(m_root / "Vestige" / "app", "0.1.80", m_key);
    EXPECT_EQ(shownVersion(), "0.1.80");
}

TEST_F(AppListEntryTest, ACopyInAnotherFolderChangesNothing_INV8)
{
    fs::create_directories(m_root / "Vestige" / "app");
    fs::create_directories(m_root / "Vestige" / "vestige-0.1.80-windows-x86_64");
    fs::create_directories(m_root / "elsewhere" / "app");
    setText(L"InstallLocation", (m_root / "Vestige").wstring() + L"\\");
    setText(L"DisplayVersion", L"0.1.79");
    showVersionInAppList(m_root / "elsewhere" / "app", "0.1.80", m_key);
    showVersionInAppList(m_root / "Vestige" / "vestige-0.1.80-windows-x86_64", "0.1.80", m_key);
    EXPECT_EQ(shownVersion(), "0.1.79");
}

TEST_F(AppListEntryTest, WithoutASetupEntryNothingIsWritten)
{
    fs::create_directories(m_root / "app");
    showVersionInAppList(m_root / "app", "0.1.80", m_key);
    HKEY key = nullptr;
    EXPECT_NE(RegOpenKeyExA(HKEY_CURRENT_USER, m_key.c_str(), 0, KEY_READ, &key), ERROR_SUCCESS);
}

// 3D_E-1549: the whole Windows restart, on a fake install whose vestige.exe is
// the stand-in. Only a real Windows has the PowerShell this needs. The install is
// given by its short 8.3 name, as Windows gives it to a program started by one.
TEST_F(UpdateInstallerTest, AWindowsUpdateRestartsWithTheUsersArgumentsAndFolder_1549)
{
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr)
    {
        GTEST_SKIP() << "Wine has no PowerShell";
    }
    const fs::path standIn = executableDir() / "update_swap_stand_in.exe";
    ASSERT_TRUE(fs::exists(standIn)) << "build the target update_swap_stand_in";
    const fs::path install = m_root / "vestige 1";
    fs::create_directories(install);
    fs::copy_file(standIn, install / "vestige.exe");
    const std::string top = "vestige-2-windows-x86_64/";
    std::vector<std::pair<std::string, std::string>> files = {
        {top + "vestige.exe", read(standIn)}, {top + "stand-in.txt", "restarted 0 0"}};
    for (const auto& entry : fs::directory_iterator(executableDir()))
    {
        if (entry.path().extension() == ".dll")  // the C++ runtime, if it is shipped
        {
            files.emplace_back(top + entry.path().filename().string(), read(entry.path()));
        }
    }
    InstallContext ctx;
    wchar_t shortName[MAX_PATH] = L"";  // the long name where the drive has none
    ASSERT_GT(GetShortPathNameW(install.c_str(), shortName, MAX_PATH), 0u);
    ctx.installDir = shortName;
    ctx.relaunchArgs = {"--assets", "C:\\my maps\\", "say \"hi\"", "--play"};
    auto installer = installerFor(InstallKind::WindowsZip, ctx);
    ASSERT_EQ(installer->apply(makeZip(files), "2"), "");
    ASSERT_EQ(installer->relaunch(), "");

    const fs::path record = m_root / "arguments.txt";
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (read(record).find('\n') == std::string::npos
           && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    EXPECT_EQ(read(record), "restarted|" + fs::current_path().string()
                                + "|--assets|C:\\my maps\\|say \"hi\"|--play\r\n");
    EXPECT_TRUE(fs::exists(m_root / "vestige 1.old" / "vestige.exe")) << "the old version is gone";
    EXPECT_TRUE(fs::exists(install / "vestige.exe")) << "the install folder lost its name";
    // The helper works in this folder; it ends with the stand-in.
    std::error_code ec;
    fs::remove_all(m_root, ec);
    while (fs::exists(m_root, ec) && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        fs::remove_all(m_root, ec);
    }
}
#endif

}  // namespace
}  // namespace Vestige::Update::Test

TEST(UpdateInstaller, ExePathEqualToAppdirWithTrailingSeparatorIsAppImage)
{
    EXPECT_EQ(Vestige::Update::detectInstall("linux", "/x/app.AppImage", "/tmp/.mount_Vabc/",
                            "/tmp/.mount_Vabc"),
              Vestige::Update::InstallKind::AppImage);
}
