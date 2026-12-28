// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_update_installer.cpp
/// @brief 3D_E-0729 installers: which kinds may install (INV-7), a failed
///        install leaves the old version whole (INV-5), the zip is unpacked
///        safely, and a relaunch drops AppRun's --assets pair. Temp dirs only;
///        nothing is executed.

#include <gtest/gtest.h>

#include "update/update_installer.h"

#include "test_helpers.h"

#include <miniz.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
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

// INV-7
TEST_F(UpdateInstallerTest, OnlyAppImageAndWindowsZipCanInstall)
{
    EXPECT_EQ(installerFor(InstallKind::None, {}), nullptr);
    EXPECT_EQ(installerFor(InstallKind::Tarball, {}), nullptr);
    EXPECT_NE(installerFor(InstallKind::AppImage, {}), nullptr);
    EXPECT_NE(installerFor(InstallKind::WindowsZip, {}), nullptr);
}

TEST_F(UpdateInstallerTest, AppImageIsReplacedAndExecutable)
{
    const fs::path image = m_root / "Vestige.AppImage";
    write(image, "old");
    InstallContext ctx;
    ctx.appimagePath = image;
    auto installer = installerFor(InstallKind::AppImage, ctx);
    ASSERT_EQ(installer->apply("new build", "0.1.76"), "");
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
        const ::Vestige::Testing::ScopedFileSizeLimit fullDisk(16);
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

    sweepStaleUpdateFiles(image, install);

    EXPECT_FALSE(fs::exists(m_root / ".vestige-update-0.1.70.part"));
    EXPECT_FALSE(fs::exists(m_root / ".vestige-update-0.1.71-abc123.part"));
    EXPECT_FALSE(fs::exists(install.string() + ".update-0.1.70"));
    EXPECT_TRUE(fs::exists(image));
    EXPECT_TRUE(fs::exists(install));
    EXPECT_TRUE(fs::exists(m_root / "notes.txt"));
    EXPECT_TRUE(fs::exists(m_root / "other.update-1"));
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

}  // namespace
}  // namespace Vestige::Update::Test

TEST(UpdateInstaller, ExePathEqualToAppdirWithTrailingSeparatorIsAppImage)
{
    EXPECT_EQ(Vestige::Update::detectInstall("linux", "/x/app.AppImage", "/tmp/.mount_Vabc/",
                            "/tmp/.mount_Vabc"),
              Vestige::Update::InstallKind::AppImage);
}
