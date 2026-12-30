// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_setup_folders.cpp
/// @brief What the Windows installers' helper does to the user's files
///        (3D_E-S0803, INV-5, INV-6, INV-14). Plain folders, so it runs on every
///        platform; the outer folder has a Hebrew name with brackets throughout.

#include <gtest/gtest.h>

#include "update/setup_folders.h"
#include "update/setup_messages.h"
#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "update/update_cleanup.h"
#include "update/update_folders.h"
#include "utils/asset_locator.h"
#include "utils/atomic_write.h"
#include "utils/sha256.h"

#include "test_helpers.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace fs = std::filesystem;

namespace Vestige::Update::Test
{
namespace
{

using namespace std::chrono_literals;

const fs::path HEBREW_NAME = fs::u8path(u8"assets/prefabs/כיסא [2].json");

#ifdef _WIN32
/// Wine renames a folder while a file in it is open, and takes a path of any
/// length; Windows refuses both.
bool runsOnWine()
{
    return ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
}
#endif

/// Holds a file so that nobody else can read it.
class UnreadableFile
{
public:
    explicit UnreadableFile(fs::path path) : m_path(std::move(path))
    {
#ifdef _WIN32
        m_handle = ::CreateFileW(m_path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
#else
        fs::permissions(m_path, fs::perms::none);
#endif
    }
    ~UnreadableFile()
    {
#ifdef _WIN32
        ::CloseHandle(m_handle);
#else
        std::error_code ec;
        fs::permissions(m_path, fs::perms::owner_all, ec);
#endif
    }
    UnreadableFile(const UnreadableFile&) = delete;
    UnreadableFile& operator=(const UnreadableFile&) = delete;

    /// False where the account reads everything, as root does.
    bool works() const { return !std::ifstream(m_path).is_open(); }

private:
    fs::path m_path;
#ifdef _WIN32
    HANDLE m_handle = INVALID_HANDLE_VALUE;
#endif
};

class SetupFoldersTest : public ::testing::Test
{
protected:
    fs::path m_root;
    fs::path m_outer;
    fs::path m_app;
    fs::path m_old;
    SetupHost m_host{[](const fs::path&) { return false; }, 0ms, [] {},
                     [] { return std::string("1 setup"); }, [](const std::string&) { return false; }};

    void SetUp() override
    {
        m_root = fs::temp_directory_path()
               / ("vestige_setup_folders_" + ::Vestige::Testing::vestigeTestStamp());
        fs::remove_all(m_root);
        m_outer = m_root / fs::u8path(u8"תוכנות [1]") / "Vestige";
        m_app = m_outer / "app";
        m_old = m_outer / "app.old";
        fs::create_directories(m_outer.parent_path());
    }
    void TearDown() override
    {
        std::error_code ec;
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
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    /// What an installer copies: a program, two assets and the manifest.
    static void copyVersion(const fs::path& folder, const std::string& version)
    {
        const std::map<std::string, std::string> shipped = {
            {"vestige.exe", "program " + version},
            {"assets/prefabs/table.json", "shipped table"},
            {"assets/textures/wood.png", "shipped wood"}};
        std::string manifest;
        for (const auto& [path, content] : shipped)
        {
            write(folder / path, content);
            manifest += sha256Hex(content.data(), content.size()) + "  " + path + "\n";
        }
        write(folder / RELEASE_MANIFEST_NAME, manifest);
    }
    static void addUserFiles(const fs::path& folder)
    {
        write(folder / HEBREW_NAME, "my chair");
        write(folder / "assets/textures/wood.png", "my wood");
    }
    static void expectUserFiles(const fs::path& folder)
    {
        EXPECT_EQ(read(folder / HEBREW_NAME), "my chair");
        EXPECT_EQ(read(folder / "assets/textures/wood.png"), "my wood");
    }
    static bool exists(const fs::path& path)
    {
        std::error_code ec;
        return fs::exists(fs::symlink_status(path, ec));
    }
    /// `app` as setAside() leaves it for an installer to fill.
    bool isAppReady() const
    {
        return isVestigesNote(m_app / VESTIGE_FOLDER_NOTE_NAME) && isFreeFolder(m_app);
    }
    bool isMarked() const { return exists(m_outer / SET_ASIDE_MARKER_NAME); }
    static std::map<fs::path, std::string> contentsOf(const fs::path& folder)
    {
        std::map<fs::path, std::string> contents;
        for (const auto& entry : fs::recursive_directory_iterator(folder))
        {
            contents[entry.path().lexically_relative(folder)] =
                entry.is_regular_file() ? read(entry.path()) : "(folder)";
        }
        return contents;
    }
    /// A link on Linux, a junction on Windows, which any account may make.
    static void linkFolder(const fs::path& link, const fs::path& target)
    {
        fs::create_directories(link.parent_path());
#ifdef _WIN32
        const std::wstring command = L"mklink /J \"" + link.wstring() + L"\" \"" + target.wstring()
                                   + L"\" >nul";
        ::_wsystem(command.c_str());
#else
        fs::create_directory_symlink(target, link);
#endif
        ASSERT_TRUE(exists(link));
    }
};

// ------------------------------------------------------------ install, upgrade

TEST_F(SetupFoldersTest, AnUpgradeKeepsTheUsersFiles)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_TRUE(isAppReady());
    EXPECT_TRUE(isMarked());
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_app / VESTIGE_FOLDER_NOTE_NAME));

    EXPECT_EQ(read(m_app / "vestige.exe"), "program 2");
    EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "your-files-from-1/assets/textures/wood.png"), "my wood");
    EXPECT_FALSE(isMarked());
    EXPECT_TRUE(exists(m_old)) << "UpdateCleanup deletes it after the next start";
    EXPECT_EQ(contentsOf(m_outer).count("app.old/vestige.exe"), 1u);
}

TEST_F(SetupFoldersTest, AVersionSetAsideEarlierIsKeptAndCarriedToo)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    write(m_old / "assets/prefabs/old lamp.json", "my lamp");
    write(m_outer / "app.old-kept-2/vestige.exe", "program 0");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 2");
    EXPECT_EQ(read(m_outer / "app.old-kept-3/vestige.exe"), "program 1")
        << "a higher number is a newer folder";
    copyVersion(m_app, "3");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "assets/prefabs/old lamp.json"), "my lamp");
}

// An upgrade by .msi: the old package's uninstall sets aside, then the new one.
TEST_F(SetupFoldersTest, SettingAsideTwiceKeepsTheMark)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_TRUE(isMarked());
    copyVersion(m_app, "2");
    ASSERT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    expectUserFiles(m_app);
}

TEST_F(SetupFoldersTest, AFileThatCannotBeCopiedStaysInTheOldFolder)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    {
        const UnreadableFile chair(m_old / HEBREW_NAME);
        if (!chair.works())
        {
            GTEST_SKIP() << "this account reads every file";
        }
        EXPECT_EQ(carryBack(m_outer, m_host), SetupExit::FilesNotCopied);
    }
    EXPECT_FALSE(isMarked());
    EXPECT_EQ(read(m_old / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "your-files-from-1/assets/textures/wood.png"), "my wood");
}

// ------------------------------------------------------------ going back (INV-5)

TEST_F(SetupFoldersTest, AFailedUpgradeGoesBack_INV5)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    const auto before = contentsOf(m_outer);

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    fs::remove(m_app / "assets/textures/wood.png");  // and then the disk was full
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

// Nothing tells then which files the installer copied.
TEST_F(SetupFoldersTest, GoingBackKeepsACopyWithoutAManifest)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    write(m_app / "vestige.exe", "program 2");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    EXPECT_EQ(read(m_outer / "app.old-kept-1/vestige.exe"), "program 2");
}

TEST_F(SetupFoldersTest, AFailedFirstInstallLeavesNothing_INV5)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_TRUE(isMarked());
    copyVersion(m_app, "1");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
}

TEST_F(SetupFoldersTest, GoingBackKeepsOtherFilesInTheOuterFolder)
{
    write(m_outer / "unins000.exe", "the uninstaller");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer),
              (std::map<fs::path, std::string>{{"unins000.exe", "the uninstaller"}}));
}

// ------------------------------------------------------------------- INV-6

TEST_F(SetupFoldersTest, GoingBackAfterARefusalChangesNothing_INV6)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));

    m_host.runsFrom = [](const fs::path&) { return true; };
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, GoingBackAfterACutOffRunGivesTheOlderVersion_INV6)
{
    copyVersion(m_app, "2");
    fs::remove(m_app / "assets/textures/wood.png");  // not copied yet
    copyVersion(m_old, "1");
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    EXPECT_EQ(read(m_outer / "app.old-kept-1/vestige.exe"), "program 2");
}

// Cut off before carry, then the user started the new version and worked on.
TEST_F(SetupFoldersTest, AWholeAppIsTheNewestVersionWhateverTheMarkSays)
{
    copyVersion(m_old, "1");
    write(m_old / HEBREW_NAME, "my older chair");
    copyVersion(m_app, "2");
    write(m_app / HEBREW_NAME, "my chair");
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 2");
    copyVersion(m_app, "3");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "your-files-from-1" / HEBREW_NAME), "my older chair");
}

TEST_F(SetupFoldersTest, GoingBackTwiceKeepsTheEarlierVersion)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    const auto before = contentsOf(m_outer);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");

    // The first run brings app.old back and is cut off before the mark goes.
    m_host.beforeChange = [this]
    {
        if (exists(m_app / HEBREW_NAME))
        {
            throw std::runtime_error("cut off");
        }
    };
    EXPECT_THROW(goBack(m_outer, m_host), std::runtime_error);
    m_host.beforeChange = [] {};
    EXPECT_TRUE(isMarked());
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(isMarked());
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    expectUserFiles(m_app);
    EXPECT_FALSE(exists(m_old));
}

TEST_F(SetupFoldersTest, GoingBackKeepsAnAppThatHoldsTheUsersFiles)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    addUserFiles(m_app);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    expectUserFiles(m_outer / "app.old-kept-1");
}

TEST_F(SetupFoldersTest, GoingBackDoesNotTouchAnAppInUse)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    m_host.runsFrom = [this](const fs::path& folder) { return folder == m_app; };
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 2");
    EXPECT_TRUE(isMarked());
}

TEST_F(SetupFoldersTest, AProgramStartedDuringTheRenameStopsGoingBack)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    const auto before = contentsOf(m_outer);
    m_host.runsFrom = [this](const fs::path& folder) { return folder == m_app && !exists(m_app); };
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, WithoutTheMarkGoingBackChangesNothing_INV6)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, AFailedSetAsidePutsEverythingBack_INV6)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::TempWriteFailed);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Failed);
    AtomicWrite::TestHooks::clearForcedFailure();
    EXPECT_EQ(contentsOf(m_outer), before);
}

// ------------------------------------------------------------ cut-off runs

TEST_F(SetupFoldersTest, ACutOffRunIsTakenUpAgain)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    // Cut off here: no program and no manifest yet.
    write(m_app / "assets/prefabs/table.json", "shipped ta");
    write(m_app / "assets/prefabs/extra.json", "copied before the power went");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_TRUE(isAppReady());
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 1");
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 2");
    EXPECT_EQ(read(m_app / "assets/prefabs/table.json"), "shipped table");
    EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "assets/prefabs/extra.json"), "copied before the power went");
}

// Cut off, refused, run again: the refusal deletes the mark, and the half-made
// copy holds nothing that names Vestige. Only `app.old` beside it does.
class RefusedAfterACutOffRunTest : public SetupFoldersTest
{
protected:
    void SetUp() override
    {
        SetupFoldersTest::SetUp();
        copyVersion(m_app, "1");
        addUserFiles(m_app);
        ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
        write(m_app / "assets/textures/wood.png", "shipped wood");  // cut off here

        SetupHost inUse = m_host;
        inUse.runsFrom = [](const fs::path&) { return true; };
        ASSERT_EQ(setAside(m_outer, inUse), SetupExit::Running);
        ASSERT_FALSE(isMarked());
    }
};

TEST_F(RefusedAfterACutOffRunTest, GoingBackChangesNothing_INV6)
{
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(RefusedAfterACutOffRunTest, TheNextRunInstalls)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_TRUE(isMarked());
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 1");
    EXPECT_EQ(read(m_outer / "app.old-kept-1/assets/textures/wood.png"), "shipped wood");
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 2");
    EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair");
}

TEST_F(RefusedAfterACutOffRunTest, TheNextRunCanGoBackToTheWholeVersion)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    ASSERT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    expectUserFiles(m_app);
}

TEST_F(RefusedAfterACutOffRunTest, AnUninstallLeavesOnlyTheUsersFiles)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesLeft);
    expectUserFiles(m_app);
    EXPECT_FALSE(exists(m_app / "vestige.exe"));
    EXPECT_FALSE(exists(m_app / "your-files-from-1"));
    EXPECT_FALSE(exists(m_old));
    EXPECT_FALSE(exists(m_outer / "app.old-kept-1"));
}

// Cut off before the first file, so `app` is empty.
TEST_F(RefusedAfterACutOffRunTest, AnEmptyAppIsHalfMadeToo)
{
    fs::remove_all(m_app);
    fs::create_directories(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    ASSERT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
}

// A first install has no app.old beside the half-made copy to tell whose it is.
TEST_F(SetupFoldersTest, ACutOffFirstInstallCanBeRunAgainAfterARefusal)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    write(m_app / "assets/textures/wood.png", "shipped wood");  // cut off here
    SetupHost inUse = m_host;
    inUse.runsFrom = [](const fs::path&) { return true; };
    ASSERT_EQ(setAside(m_outer, inUse), SetupExit::Running);
    EXPECT_FALSE(isMarked());

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_app)) << "a cut-off copy is no version to go back to";

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
}

// ------------------------------------------------------------ a power cut anywhere

/// Stops a job before its nth change to the disk, runs another job, and checks
/// that no file of the user's is gone.
class PowerCutTest : public SetupFoldersTest
{
protected:
    struct PowerCut {};
    using Job = std::function<void()>;

    /// Version 1 in `app` and an older one in `app.old`, each with own files.
    void startOver(bool isFirstInstall)
    {
        fs::remove_all(m_outer);
        m_mine.clear();
        if (isFirstInstall)
        {
            return;
        }
        copyVersion(m_old, "0");
        write(m_old / "assets/prefabs/lamp.json", "my lamp");
        copyVersion(m_app, "1");
        addUserFiles(m_app);
        m_mine = {"my lamp", "my chair", "my wood"};
    }
    /// What an installer copies, one file at a time.
    void copyFiles()
    {
        const fs::path source = m_root / "version 2";
        copyVersion(source, "2");
        for (const auto& [relative, content] : contentsOf(source))
        {
            if (content != "(folder)")
            {
                m_host.beforeChange();
                write(m_app / relative, content);
            }
        }
    }
    void expectNothingLost(const std::string& what)
    {
        std::set<std::string> found;
        if (exists(m_outer))
        {
            for (const auto& [path, content] : contentsOf(m_outer))
            {
                found.insert(content);
            }
        }
        for (const std::string& content : m_mine)
        {
            EXPECT_EQ(found.count(content), 1u) << content << " is gone after " << what;
        }
    }
    void install()
    {
        ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
        copyFiles();
        ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    }
    void failToInstall()
    {
        ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
        copyFiles();
        ASSERT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    }
    void uninstall()
    {
        ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
        const SetupExit result = removeInstall(m_outer, m_host);
        ASSERT_TRUE(result == SetupExit::Done || result == SetupExit::FilesLeft)
            << static_cast<int>(result);
        EXPECT_FALSE(exists(m_app / "vestige.exe"));
        EXPECT_FALSE(exists(m_old));
    }

    std::set<std::string> m_mine;  ///< The content of each file of the user's.
};

TEST_F(PowerCutTest, NoFileOfTheUsersIsLostWhereverItHappens)
{
    const std::map<std::string, Job> cutJobs = {
        {"install", [this] { install(); }},
        {"failed install", [this] { failToInstall(); }},
        {"uninstall", [this] { uninstall(); }}};
    const auto refuse = [this]
    {
        SetupHost inUse = m_host;
        inUse.runsFrom = [](const fs::path&) { return true; };
        EXPECT_EQ(setAside(m_outer, inUse), SetupExit::Running);
    };
    const std::map<std::string, Job> nextJobs = {
        {"install", [this] { install(); }},
        {"uninstall", [this] { uninstall(); }},
        {"failed install", [this] { failToInstall(); }},
        {"go-back twice",
         [this]
         {
             goBack(m_outer, m_host);
             goBack(m_outer, m_host);
         }},
        {"carry", [this] { carryBack(m_outer, m_host); }},
        {"remove", [this] { removeInstall(m_outer, m_host); }},
        {"a refusal, go-back, install",
         [this, refuse]
         {
             refuse();
             goBack(m_outer, m_host);
             install();
         }},
        {"starting Vestige, go-back",
         [this]
         {
             StopSignal stop;
             cleanupAfterUpdate(InstallKind::WindowsZip, m_app, stop, 0ms);
             expectNothingLost("starting Vestige");
             goBack(m_outer, m_host);
         }}};

#ifdef _WIN32
    constexpr int STRIDE = 3;  // a minute otherwise; the jobs between them stop at every step
#else
    constexpr int STRIDE = 1;
#endif
    int firstStep = 0;
    for (const bool isFirstInstall : {false, true})
    {
        for (const auto& [cutName, cutJob] : cutJobs)
        {
            for (const auto& [nextName, nextJob] : nextJobs)
            {
                bool wasCut = true;
                for (int step = firstStep++ % STRIDE; wasCut; step += STRIDE)
                {
                    startOver(isFirstInstall);
                    const std::string what = cutName + " cut before change " + std::to_string(step)
                                           + ", then " + nextName;
                    int left = step;
                    m_host.beforeChange = [&left]
                    {
                        if (left-- == 0)
                        {
                            throw PowerCut();
                        }
                    };
                    try
                    {
                        cutJob();
                        wasCut = false;
                    }
                    catch (const PowerCut&)
                    {
                    }
                    m_host.beforeChange = [] {};
                    expectNothingLost(what);
                    if (isCompleteInstall(m_app))
                    {
                        // The user starts what is there and works on.
                        write(m_app / "assets/prefabs/new.json", "my newest file");
                        m_mine.insert("my newest file");
                    }
                    nextJob();
                    expectNothingLost(what);
                    // Whatever happened, the next install works.
                    install();
                    expectNothingLost(what + ", then install");
                    EXPECT_EQ(read(m_app / "vestige.exe"), "program 2") << what;
                    if (!isFirstInstall)
                    {
                        EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair") << what;
                        EXPECT_EQ(read(m_app / "assets/prefabs/lamp.json"), "my lamp") << what;
                    }
                    if (HasFailure())
                    {
                        FAIL() << what;
                    }
                }
            }
        }
    }
}

// ------------------------------------------------------------ refusals

TEST_F(SetupFoldersTest, AnotherProgramsAppIsLeftAlone_INV14)
{
    write(m_app / "other.exe", "another program");
    write(m_app / "data/settings.txt", "its settings");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::NotVestige);
    EXPECT_EQ(contentsOf(m_outer), before);
}

// Setup was cut off before its first file and given up; the folder is another's now.
TEST_F(SetupFoldersTest, AMarkLeftBehindDoesNotMakeAnAppVestiges_INV14)
{
    for (const char* name : {"other.exe", "data/letters.txt"})
    {
        ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
        fs::remove_all(m_app);
        write(m_app / name, "not Vestige's");
        write(m_app / RELEASE_MANIFEST_NAME, "another program's list");
        const auto before = contentsOf(m_app);
        for (const char* verb : {"go-back", "carry", "remove", "set-aside"})
        {
            EXPECT_NE(runSetupVerb(verb, m_outer, m_host), SetupExit::Done) << verb << ' ' << name;
            EXPECT_EQ(contentsOf(m_app), before) << verb << ' ' << name;
        }
        fs::remove_all(m_outer);
    }
}

TEST_F(SetupFoldersTest, AnAppThatIsNotAFolderIsLeftAlone_INV14)
{
    copyVersion(m_root / "elsewhere", "1");
    linkFolder(m_app, m_root / "elsewhere");
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::NotVestige);
    EXPECT_TRUE(exists(m_app));
    EXPECT_EQ(read(m_root / "elsewhere/vestige.exe"), "program 1");

    std::error_code ec;
    fs::remove(m_app, ec);
    write(m_app, "a file");
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::NotVestige);
    EXPECT_EQ(read(m_app), "a file");
}

TEST_F(SetupFoldersTest, AnEmptyAppOrOneWithoutAManifestIsVestiges_INV14)
{
    fs::create_directories(m_app);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_app)) << "an empty folder is no version";

    write(m_app / "vestige.exe", "an old version");
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Done);
}

TEST_F(SetupFoldersTest, ARunningProgramInAppIsFound)
{
#ifdef _WIN32
    copyVersion(m_app, "1");
    const fs::path program = m_app / "vestige.exe";
    const fs::path bin = Vestige::executableDir();
    fs::copy_file(bin / "update_swap_stand_in.exe", program, fs::copy_options::overwrite_existing);
    for (const auto& entry : fs::directory_iterator(bin))  // the C++ runtime, where it is staged
    {
        if (entry.path().extension() == ".dll")
        {
            fs::copy_file(entry.path(), m_app / entry.path().filename());
        }
    }
    const std::wstring command = L"\"\"" + program.wstring() + L"\" --stay 5000\"";
    std::thread running([&command]() { EXPECT_EQ(::_wsystem(command.c_str()), 0); });
#else
    copyVersion(m_app, "1");
    const fs::path program = m_app / "sleep";
    fs::copy_file(fs::canonical("/bin/sleep"), program);
    const std::string command = "'" + program.string() + "' 5";
    std::thread running([&command]() { EXPECT_EQ(std::system(command.c_str()), 0); });
#endif
    const auto end = std::chrono::steady_clock::now() + 4s;
    while (anyProcessRunsFrom(m_app) != true && std::chrono::steady_clock::now() < end)
    {
        std::this_thread::sleep_for(20ms);
    }
    copyVersion(m_outer / "app.old", "0");
    EXPECT_EQ(anyProcessRunsFrom(m_old), false);
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(runSetupVerb("set-aside", m_outer), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
    // Renamed under it, a program is still found, by its old name on Windows.
    fs::rename(m_app, m_outer / "moved");
    EXPECT_TRUE(anyProcessRunsFrom(m_app) == true
                || anyProcessRunsFrom(m_outer / "moved") == true);
    running.join();
    EXPECT_EQ(anyProcessRunsFrom(m_app), false);
    EXPECT_EQ(anyProcessRunsFrom(m_outer / "moved"), false);
}

TEST_F(SetupFoldersTest, WhatRunsUnknownIsAFailureNotAPermission)
{
    copyVersion(m_app, "1");
    const auto before = contentsOf(m_outer);
    m_host.runsFrom = [](const fs::path&) { return std::nullopt; };
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Failed);
    EXPECT_EQ(contentsOf(m_outer), before);

    copyVersion(m_old, "0");
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));
    const auto marked = contentsOf(m_outer);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Failed);
    EXPECT_EQ(contentsOf(m_outer), marked);
}

TEST_F(SetupFoldersTest, AMarkThatCannotBeReadIsAFailureNotANo)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));
    const auto before = contentsOf(m_outer);
    {
        const UnreadableFile mark(m_outer / SET_ASIDE_MARKER_NAME);
        if (!mark.works())
        {
            GTEST_SKIP() << "this account reads every file";
        }
        EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Failed);
        EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Failed);
        EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Failed);
    }
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, ThePreviousVersionRunningRefusesToo)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    m_host.runsFrom = [this](const fs::path& folder) { return folder == m_old; };
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, AProgramStartedDuringTheRenameUndoesIt)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    m_host.runsFrom = [this](const fs::path& folder) { return folder == m_app && !exists(m_app); };
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, AnUpdateInProgressRefuses)
{
    copyVersion(m_app, "1");
    write(m_outer / "app.update-0.2.0/vestige/vestige.exe", "program 2");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
    fs::last_write_time(m_outer / "app.update-0.2.0", fs::file_time_type::clock::now() - 1h);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Done);
}

TEST_F(SetupFoldersTest, AnotherProgramsOldFolderIsLeftAlone_INV14)
{
    for (const char* name : {"app.old/other.exe", "app.old/plugin.dll", "app.old/letters.txt",
                             "app.old-kept-1/plugin.dll"})
    {
        copyVersion(m_app, "1");
        write(m_outer / name, "not Vestige's");
        const auto before = contentsOf(m_outer);
        EXPECT_EQ(setAside(m_outer, m_host), SetupExit::NotVestige) << name;
        EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done) << name;
        EXPECT_EQ(contentsOf(m_outer), before) << name;
        fs::remove_all(m_outer);
    }
}

// The update helper went back file by file; one file was held open.
TEST_F(SetupFoldersTest, AnOldFolderWithOnlyALeftoverIsCarried)
{
    copyVersion(m_app, "1");
    write(m_old / "assets/prefabs/lamp.json", "my lamp");
    write(m_old / "assets/textures/wood.png", "my wood");  // a shipped one, changed
    write(m_old / "my plugin.dll", "my plugin");
    write(m_old / VESTIGE_FOLDER_NOTE_NAME, "Vestige's update made this folder and may delete it.");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "assets/prefabs/lamp.json"), "my lamp");
    EXPECT_EQ(read(m_app / "your-files-from-1/assets/textures/wood.png"), "my wood");
    EXPECT_EQ(read(m_app / "my plugin.dll"), "my plugin");
}

TEST_F(SetupFoldersTest, AFileOfTheUsersWithTheNotesNameIsKept)
{
    copyVersion(m_app, "1");
    write(m_app / VESTIGE_FOLDER_NOTE_NAME, "my notes");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesLeft);
    EXPECT_FALSE(exists(m_old));
    EXPECT_EQ(read(m_app / "your-files-from-1" / VESTIGE_FOLDER_NOTE_NAME), "my notes");
    EXPECT_FALSE(exists(m_app / VESTIGE_FOLDER_NOTE_NAME)) << "the manifest is there";
}

// ------------------------------------------------------------ two setups at once

TEST_F(SetupFoldersTest, ASecondSetupChangesNothingWhileTheFirstIsAtWork)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    const auto before = contentsOf(m_outer);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);

    SetupHost second = m_host;
    second.installer = [] { return std::string("2 setup"); };
    second.isRunning = [](const std::string& program) { return program == "1 setup"; };
    // Before the first one copies anything, and after.
    for (const bool isCopied : {false, true})
    {
        if (isCopied)
        {
            copyVersion(m_app, "2");
        }
        const auto during = contentsOf(m_outer);
        EXPECT_EQ(setAside(m_outer, second), SetupExit::Running);
        EXPECT_EQ(contentsOf(m_outer), during);
        // An installer may roll back when set-aside has failed.
        EXPECT_EQ(goBack(m_outer, second), SetupExit::Running);
        EXPECT_EQ(contentsOf(m_outer), during);
        EXPECT_EQ(carryBack(m_outer, second), SetupExit::Failed);
        EXPECT_EQ(contentsOf(m_outer), during);
        EXPECT_EQ(removeInstall(m_outer, second), SetupExit::Failed);
        EXPECT_EQ(contentsOf(m_outer), during);
    }

    ASSERT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before) << "the first one can still go back";
    // Once it is gone, what it left is taken up.
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    second.isRunning = [](const std::string&) { return false; };
    EXPECT_EQ(setAside(m_outer, second), SetupExit::Done);
}

// The uninstaller's script stops at exit 1 alone: with another it would take Vestige off
// Windows' list of apps.
TEST_F(SetupFoldersTest, AnUninstallThatGetsNoTurnIsNotFinished)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    const auto before = contentsOf(m_outer);
    m_host.hasTurn = [] { return false; };
    EXPECT_EQ(runSetupVerb("remove", m_outer, m_host), SetupExit::Failed);
    EXPECT_EQ(runSetupVerb("carry", m_outer, m_host), SetupExit::Failed);
    EXPECT_EQ(runSetupVerb("set-aside", m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(runSetupVerb("go-back", m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
}

// Windows Installer asks before it changes anything.
TEST_F(SetupFoldersTest, ARehearsalLeavesEverythingAsItWas)
{
    EXPECT_EQ(runSetupVerb("rehearse", m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(runSetupVerb("rehearse", m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
    // One that is there already can always be repaired and removed.
    m_host.systemFolders = [this] { return std::vector<fs::path>{m_root}; };
    EXPECT_EQ(runSetupVerb("rehearse", m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, ARehearsalThatCannotUndoItselfSaysSo)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    // Vestige is started once app is out of the way.
    m_host.runsFrom = [this](const fs::path& folder)
    { return folder == m_old && exists(m_old) && read(m_app / VESTIGE_FOLDER_NOTE_NAME) != ""; };
    EXPECT_EQ(runSetupVerb("rehearse", m_outer, m_host), SetupExit::NotPutBack);
    const std::string text = setupMessage(SetupExit::NotPutBack, "rehearse", m_outer, m_host);
    EXPECT_EQ(text.find("Nothing was changed"), std::string::npos) << text;
    expectUserFiles(m_old);
    m_host.runsFrom = [](const fs::path&) { return false; };
    EXPECT_EQ(runSetupVerb("rehearse", m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    expectUserFiles(m_app);
}

// After a failed update that could not put the version back: the new program was open.
TEST_F(SetupFoldersTest, ACancelledSetupGoesBackToTheVersionAnUpdateLeftInOld)
{
    copyVersion(m_old, "1");
    addUserFiles(m_old);
    write(m_app / "vestige.exe", "program 2");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "3");
    ASSERT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    expectUserFiles(m_app);
}

// ------------------------------------------------------------ messages

/// A message says nothing that did not happen, and names what is in the way.
class SetupMessageTest : public SetupFoldersTest
{
protected:
    std::string messageOf(const char* verb, SetupExit expected)
    {
        const SetupExit result = runSetupVerb(verb, m_outer, m_host);
        EXPECT_EQ(result, expected) << verb;
        std::string text = setupMessage(result, verb, m_outer, m_host);
        std::replace(text.begin(), text.end(), '\\', '/');
        return text;
    }
    static bool has(const std::string& text, const std::string& part)
    {
        return text.find(part) != std::string::npos;
    }
};

TEST_F(SetupMessageTest, ARefusalNamesWhatIsNotVestiges)
{
    copyVersion(m_app, "1");
    write(m_outer / "app.old-kept-1/plugin.dll", "not Vestige's");
    EXPECT_TRUE(has(messageOf("set-aside", SetupExit::NotVestige), "/Vestige/app.old-kept-1\n"));
    write(m_old / "tool.exe", "not Vestige's");
    EXPECT_TRUE(has(messageOf("set-aside", SetupExit::NotVestige), "/Vestige/app.old\n"));
    write(m_outer / SET_ASIDE_MARKER_NAME, "my notes");
    EXPECT_TRUE(has(messageOf("set-aside", SetupExit::NotVestige), "/Vestige/vestige-setup.txt\n"));
}

TEST_F(SetupMessageTest, AnUninstallThatDidNothingDoesNotSayItDid)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    AtomicWrite::TestHooks::forceNextFlushFailure(2);  // the manifest, after two files
    const std::string noManifest = messageOf("remove", SetupExit::Failed);
    AtomicWrite::TestHooks::clearForcedFailure();
    EXPECT_FALSE(has(noManifest, "Vestige was removed")) << noManifest;
    EXPECT_TRUE(has(noManifest, "Uninstall Vestige again")) << noManifest;
    EXPECT_TRUE(isMarked());

    const UnreadableFile mark(m_outer / SET_ASIDE_MARKER_NAME);
    if (!mark.works())
    {
        GTEST_SKIP() << "this account reads every file";
    }
    const std::string noMark = messageOf("remove", SetupExit::Failed);
    EXPECT_FALSE(has(noMark, "Vestige was removed")) << noMark;
    EXPECT_TRUE(has(noMark, "Do not delete those folders by hand")) << noMark;
    expectUserFiles(m_old);
}

TEST_F(SetupMessageTest, AnUninstallThatCouldNotCopyEverythingSaysWhereItIs)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    // Without its content the program may be one the user changed.
    const UnreadableFile open(m_old / "vestige.exe");
    if (!open.works())
    {
        GTEST_SKIP() << "this account reads every file";
    }
    const std::string text = messageOf("remove", SetupExit::FilesNotCopied);
    EXPECT_TRUE(has(text, "not removed completely")) << text;
    EXPECT_TRUE(has(text + '\n', "names begin with app, in:\n\n")) << text;
    EXPECT_TRUE(has(text + '\n', "/Vestige\n")) << text;
}

TEST_F(SetupMessageTest, AnUninstallThatLeavesAFolderNamesIt)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
#ifdef _WIN32
    if (runsOnWine())
    {
        GTEST_SKIP() << "Wine renames a folder that is in use";
    }
    // Others may read the file, but its folder cannot be renamed.
    const HANDLE open = ::CreateFileW((m_old / "vestige.exe").c_str(), GENERIC_READ,
                                      FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(open, INVALID_HANDLE_VALUE);
    const std::string left = "/app.old\n";
    const SetupExit result = removeInstall(m_outer, m_host);
    std::string text = setupMessage(result, "remove", m_outer);
    ::CloseHandle(open);
    std::replace(text.begin(), text.end(), '\\', '/');
#else
    const std::string left = "/app.old-done-1\n";
    m_host.beforeChange = [this]
    {
        if (exists(m_outer / "app.old-done-1"))
        {
            fs::permissions(m_outer, fs::perms::owner_read | fs::perms::owner_exec);
        }
    };
    const SetupExit result = removeInstall(m_outer, m_host);
    const std::string text = setupMessage(result, "remove", m_outer);
    fs::permissions(m_outer, fs::perms::owner_all);
    if (result == SetupExit::FilesLeft)
    {
        GTEST_SKIP() << "this account deletes everything";
    }
#endif
    EXPECT_EQ(result, SetupExit::FolderLeft);
    EXPECT_TRUE(has(text, "Vestige was removed, but this could not be deleted")) << text;
    EXPECT_TRUE(has(text, left)) << text;
    EXPECT_TRUE(has(text, "Your own files are in:")) << text;
    expectUserFiles(m_app);
}

TEST_F(SetupMessageTest, GoingBackThatWasRefusedSaysWhy)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    m_host.installer = [] { return std::string("2 setup"); };
    m_host.isRunning = [](const std::string&) { return true; };
    EXPECT_TRUE(has(messageOf("go-back", SetupExit::Running), "another setup of it is at work"));
}

TEST_F(SetupMessageTest, AnInstallThatIsNotWholeIsNotCalledInstalled)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    fs::remove(m_app / "assets/textures/wood.png");
    EXPECT_FALSE(has(messageOf("carry", SetupExit::Failed), "was installed"));
}

TEST_F(SetupMessageTest, OnlyAVestigeThatRunsIsCalledRunning)
{
    copyVersion(m_app, "1");
    const auto before = contentsOf(m_outer);
    m_host.runsFrom = [this](const fs::path& folder) { return folder == m_app; };
    EXPECT_TRUE(has(messageOf("rehearse", SetupExit::Running), "Vestige is running."));
    m_host.runsFrom = [](const fs::path&) { return false; };
    write(m_outer / "app.update-0.2.0/vestige/vestige.exe", "program 2");  // an update at work
    const std::string busy = messageOf("rehearse", SetupExit::Running);
    EXPECT_FALSE(has(busy, "is running")) << busy;
    EXPECT_FALSE(has(busy, "Close ")) << busy;
    EXPECT_TRUE(has(busy, "/Vestige/app\n")) << busy;
    fs::remove_all(m_outer / "app.update-0.2.0");
    EXPECT_EQ(contentsOf(m_outer), before);

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    m_host.installer = [] { return std::string("2 setup"); };
    m_host.isRunning = [](const std::string&) { return true; };
    EXPECT_TRUE(has(messageOf("rehearse", SetupExit::Running), "Another setup of Vestige is at work"));
}

TEST_F(SetupMessageTest, AFolderThatIsNoUseIsNamedAndNothingIsSaidToRun)
{
    write(m_app / "tool.exe", "not Vestige's");
    const std::string foreign = messageOf("rehearse", SetupExit::NotVestige);
    EXPECT_TRUE(has(foreign, "/Vestige/app\n")) << foreign;
    EXPECT_FALSE(has(foreign, "running")) << foreign;
    fs::remove_all(m_app);

    m_host.systemFolders = [this] { return std::vector<fs::path>{m_outer.parent_path()}; };
    const std::string system = messageOf("rehearse", SetupExit::SystemFolder);
    EXPECT_TRUE(has(system, "folder of the system")) << system;
    EXPECT_FALSE(exists(m_outer / "app"));
    m_host.systemFolders = [] { return std::vector<fs::path>{}; };

    fs::remove_all(m_outer);
    write(m_outer, "a file where the folder should be");
    const std::string noFolder = messageOf("rehearse", SetupExit::Failed);
    EXPECT_TRUE(has(noFolder, "could not make or change files in this folder")) << noFolder;
    EXPECT_FALSE(has(noFolder, "running")) << noFolder;
}

TEST_F(SetupMessageTest, EachHasRoomInTheWizard)
{
    copyVersion(m_app, "1");
    for (const char* verb : {"rehearse", "set-aside", "go-back", "carry", "remove"})
    {
        for (const SetupExit result :
             {SetupExit::Failed, SetupExit::Running, SetupExit::NotVestige, SetupExit::SystemFolder,
              SetupExit::FilesLeft, SetupExit::FilesNotCopied, SetupExit::FolderLeft,
              SetupExit::NotPutBack})
        {
            const std::string text = setupMessage(result, verb, "/v", m_host);
            EXPECT_LE(text.size(), LONGEST_SETUP_MESSAGE) << text;
        }
    }
}

// It had its turn for as long as the helper waits.
TEST_F(SetupMessageTest, ASetupWithoutATurnNamesTheOtherSetup)
{
    copyVersion(m_app, "1");
    m_host.hasTurn = [] { return false; };
    const SetupExit result = runSetupVerb("rehearse", m_outer, m_host);
    const std::string text = setupMessage(result, "rehearse", m_outer, m_host);
    EXPECT_TRUE(has(text, "Another setup of Vestige is at work")) << text;
}

// "Nothing was changed" would be false.
TEST_F(SetupMessageTest, ARenameThatCannotBeUndoneIsNotARefusal)
{
    copyVersion(m_app, "1");
    m_host.runsFrom = [this](const fs::path& folder)
    {
        if (folder != m_app || exists(m_app))
        {
            return false;
        }
        write(m_app / "in the way.txt", "made by another program");
        return true;
    };
    EXPECT_FALSE(has(messageOf("set-aside", SetupExit::Failed), "Nothing was changed"));
    EXPECT_TRUE(isMarked()) << "so that going back can finish it";
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 1");
}

TEST_F(SetupFoldersTest, ALeftoverIsNoVersionToGoBackTo)
{
    write(m_old / "assets/prefabs/lamp.json", "my lamp");
    ASSERT_TRUE(noteAsVestiges(m_old));
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_app));
    EXPECT_EQ(read(m_old / "assets/prefabs/lamp.json"), "my lamp");
}

TEST_F(SetupFoldersTest, AFileOfTheUsersWithTheMarksNameRefuses)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    write(m_outer / SET_ASIDE_MARKER_NAME, "my notes");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::NotVestige);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Failed);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, NoVerbTouchesAnotherProgramsFolders_INV14)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    write(m_outer / "app.old-kept-1/other.exe", "not Vestige's");
    write(m_outer / "app.old-done-1/letters.txt", "not Vestige's");
    write(m_outer / "app.update-notes.txt", "a file, not a folder");
    write(m_outer / "app.update-0.1.2/letters.txt", "not Vestige's");
    EXPECT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_app / "other.exe"));
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));
    fs::rename(m_app, m_old);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Done);
    EXPECT_TRUE(exists(m_outer / "app.old-kept-1/other.exe"));
    EXPECT_TRUE(exists(m_outer / "app.old-done-1/letters.txt"));
    EXPECT_TRUE(exists(m_outer / "app.update-notes.txt"));
    EXPECT_TRUE(exists(m_outer / "app.update-0.1.2/letters.txt"));
    EXPECT_FALSE(exists(m_old));
}

#ifdef _WIN32
// Windows opens no path of 260 characters or more here, and "app.old" is longer
// than "app". The file cannot be copied then, but it must not be lost.
TEST_F(SetupFoldersTest, AFileWhosePathGrowsTooLongIsNotLost)
{
    if (runsOnWine())
    {
        GTEST_SKIP() << "Wine takes a path of any length";
    }
    copyVersion(m_app, "1");
    const std::size_t room = 258 - (m_app / "assets/prefabs/").native().size();
    const fs::path relative = fs::path("assets/prefabs") / std::wstring(room, L'x');
    write(m_app / relative, "my long name");
    ASSERT_EQ(read(m_app / relative), "my long name");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    const fs::path inOld = L"\\\\?\\" + (m_old / relative).make_preferred().native();
    const SetupExit carried = carryBack(m_outer, m_host);
    EXPECT_TRUE(read(m_app / relative) == "my long name" || carried == SetupExit::FilesNotCopied);
    EXPECT_EQ(read(inOld), "my long name");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesNotCopied);
    std::error_code ec;
    fs::remove(L"\\\\?\\" + (m_outer / "app.old-kept-1" / relative).make_preferred().native(), ec);
    EXPECT_FALSE(ec);
}

// A virus scanner reads the new file for a moment.
TEST_F(SetupFoldersTest, AMarkHeldOpenForAMomentIsStillDeleted)
{
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "1");
    m_host.patience = 5s;
    const HANDLE mark = ::CreateFileW((m_outer / SET_ASIDE_MARKER_NAME).c_str(), GENERIC_READ,
                                      FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(mark, INVALID_HANDLE_VALUE);
    std::thread closing([mark] { std::this_thread::sleep_for(300ms); ::CloseHandle(mark); });
    EXPECT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(isMarked());
    closing.join();
}

TEST_F(SetupFoldersTest, ACopyThatCannotBeDeletedIsAFailureUntilItIsGone)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    const fs::path left = m_outer / "app.old-done-1";
    write(left / "assets/open.png", "a delete cut short");
    ASSERT_TRUE(noteAsVestiges(left));
    {
        const UnreadableFile open(left / "assets/open.png");
        EXPECT_EQ(goBack(m_outer, m_host), SetupExit::FolderLeft);
        EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
        ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
        EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FolderLeft)
            << "it was no longer known as Vestige's";
    }
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
}

// Readable by others, but the folder cannot be renamed while it is open.
TEST_F(SetupFoldersTest, AVersionThatCannotBeDeletedIsAFailure)
{
    if (runsOnWine())
    {
        GTEST_SKIP() << "Wine renames a folder that is in use";
    }
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    const HANDLE open = ::CreateFileW((m_old / "vestige.exe").c_str(), GENERIC_READ,
                                      FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(open, INVALID_HANDLE_VALUE);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FolderLeft);
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 1");
    expectUserFiles(m_app);

    // Setup again: a file that is held for a moment only does not stop it.
    ASSERT_TRUE(writeSetAsideMark(m_outer, SetAsideMark::EarlierVersion));
    m_host.patience = 5s;
    std::thread closing([open] { std::this_thread::sleep_for(300ms); ::CloseHandle(open); });
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesLeft);
    EXPECT_FALSE(exists(m_old));
    closing.join();
}

TEST_F(SetupFoldersTest, AnOpenFileInAppRefusesAndPutsTheOlderFolderBack)
{
    if (runsOnWine())
    {
        GTEST_SKIP() << "Wine renames a folder that is in use";
    }
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    {
        const UnreadableFile open(m_app / "assets/textures/wood.png");
        EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Running);
    }
    EXPECT_EQ(contentsOf(m_outer), before);
}
#endif

TEST_F(SetupFoldersTest, ARelativePathOrAnUnknownVerbTouchesNothing)
{
    const fs::path relative = "vestige_setup_relative_" + ::Vestige::Testing::vestigeTestStamp();
    for (const char* verb : {"set-aside", "go-back", "carry", "remove"})
    {
        EXPECT_EQ(runSetupVerb(verb, relative, m_host), SetupExit::Failed) << verb;
        EXPECT_EQ(runSetupVerb(verb, fs::path(), m_host), SetupExit::Failed) << verb;
    }
    EXPECT_FALSE(exists(relative));
    // What a caller's "X\" --quiet turns into.
    EXPECT_EQ(runSetupVerb("set-aside", m_outer.native() + fs::path("\" --quiet").native(), m_host),
              SetupExit::Failed);
    EXPECT_EQ(runSetupVerb("delete", m_outer, m_host), SetupExit::Failed);
    EXPECT_FALSE(exists(m_outer));
}

// ------------------------------------------------------------------ uninstall

TEST_F(SetupFoldersTest, AnUninstallWithoutUserFilesLeavesNothing)
{
    copyVersion(m_app, "1");
    write(m_outer / "app.update-0.1.2/half.zip", "a cut-off update");
    ASSERT_TRUE(noteAsVestiges(m_outer / "app.update-0.1.2"));
    fs::last_write_time(m_outer / "app.update-0.1.2", fs::file_time_type::clock::now() - 1h);
    write(m_outer / "app.old-done-4/vestige.exe", "a delete cut short");

    ASSERT_EQ(runSetupVerb("set-aside", m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(runSetupVerb("remove", m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
}

TEST_F(SetupFoldersTest, AnUninstallLeavesTheUsersFilesForTheNextInstall)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    const std::string manifest = read(m_app / RELEASE_MANIFEST_NAME);

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesLeft);
    EXPECT_EQ(contentsOf(m_outer),
              (std::map<fs::path, std::string>{
                  {"app", "(folder)"},
                  {"app/assets", "(folder)"},
                  {"app/assets/prefabs", "(folder)"},
                  {"app" / HEBREW_NAME, "my chair"},
                  {"app/assets/textures", "(folder)"},
                  {"app/assets/textures/wood.png", "my wood"},
                  {fs::path("app") / RELEASE_MANIFEST_NAME, manifest}}));

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "your-files-from-1/assets/textures/wood.png"), "my wood");
}

TEST_F(SetupFoldersTest, AnUninstallKeepsAFolderItCouldNotCopyFrom)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    {
        const UnreadableFile chair(m_old / HEBREW_NAME);
        if (!chair.works())
        {
            GTEST_SKIP() << "this account reads every file";
        }
        EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesNotCopied);
    }
    EXPECT_EQ(read(m_old / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "assets/textures/wood.png"), "my wood");
    EXPECT_TRUE(exists(m_app / RELEASE_MANIFEST_NAME));
    EXPECT_FALSE(isMarked());
}

// Without the manifest the next install could not tell what was left here.
TEST_F(SetupFoldersTest, AnUninstallDeletesNothingWhenTheManifestCannotBeKept)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    AtomicWrite::TestHooks::forceNextFlushFailure(2);  // after the two files of the user's
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Failed);
    AtomicWrite::TestHooks::clearForcedFailure();
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 1");
    expectUserFiles(m_old);

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesLeft);
    expectUserFiles(m_app);
    EXPECT_TRUE(exists(m_app / RELEASE_MANIFEST_NAME));
    EXPECT_FALSE(exists(m_old));
}

TEST_F(SetupFoldersTest, AnUninstallDeletesNothingWhenAppCannotBeMarkedAsVestiges)
{
    copyVersion(m_app, "1");
    addUserFiles(m_app);
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    fs::remove_all(m_app);
    m_host.beforeChange = [this] { fs::create_directories(m_app / VESTIGE_FOLDER_NOTE_NAME); };
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Failed);
    EXPECT_TRUE(exists(m_old / "vestige.exe"));
    EXPECT_TRUE(isMarked());
}

// A half-made copy has no manifest. Taken by itself, all it holds would look
// like the user's.
TEST_F(SetupFoldersTest, AnUninstallComparesAHalfMadeCopyWithAWholeOne)
{
    copyVersion(m_app, "1");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    write(m_app / "assets/textures/wood.png", "shipped wood");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    ASSERT_TRUE(exists(m_outer / "app.old-kept-1"));
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
}

TEST_F(SetupFoldersTest, RemovingWithoutSettingAsideChangesNothing)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::Failed);
    EXPECT_EQ(contentsOf(m_outer), before);
}

// ------------------------------------------------------------ links

TEST_F(SetupFoldersTest, ALinkInAppIsMovedNeverFollowed)
{
    write(m_root / "library/big.glb", "the user's own library");
    copyVersion(m_app, "1");
    linkFolder(m_app / "assets/linked", m_root / "library");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer, m_host), SetupExit::FilesLeft);
    EXPECT_FALSE(exists(m_old));
    EXPECT_FALSE(isRealFolder(m_app / "assets/linked"));
    EXPECT_EQ(read(m_app / "assets/linked/big.glb"), "the user's own library");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    linkFolder(m_app / "linked", m_root / "library");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_root / "library/big.glb"), "the user's own library");
}

TEST_F(SetupFoldersTest, ALinkWhosePlaceIsTakenIsKeptBeside)
{
    write(m_root / "library/big.glb", "the user's own library");
    copyVersion(m_app, "1");
    linkFolder(m_app / "linked", m_root / "library");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    write(m_app / "linked", "a file of the new version");
    EXPECT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(isRealFolder(m_app / "your-files-from-1/linked"));
    EXPECT_EQ(read(m_app / "your-files-from-1/linked/big.glb"), "the user's own library");
}

TEST_F(SetupFoldersTest, ALinkIsMovedToTheNewVersion)
{
    write(m_root / "library/big.glb", "the user's own library");
    copyVersion(m_app, "1");
    linkFolder(m_app / "linked", m_root / "library");
    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    copyVersion(m_app, "2");
    EXPECT_EQ(carryBack(m_outer, m_host), SetupExit::Done);
    EXPECT_FALSE(isRealFolder(m_app / "linked"));
    EXPECT_EQ(read(m_app / "linked/big.glb"), "the user's own library");
}

TEST_F(SetupFoldersTest, AMarkThatIsALinkIsNotWrittenThrough)
{
    write(m_root / "mine.txt", "my notes");
    fs::create_directories(m_outer);
    std::error_code ec;
    fs::create_symlink(m_root / "mine.txt", m_outer / SET_ASIDE_MARKER_NAME, ec);
    if (ec)
    {
        GTEST_SKIP() << "this account may not make links: " << ec.message();
    }
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::NotVestige);
    EXPECT_EQ(read(m_root / "mine.txt"), "my notes");
}

// ------------------------------------------------------------ paths

// An .msi's folders end in a backslash, which its script passes as "X\.".
TEST_F(SetupFoldersTest, AnOuterFolderMayEndInASeparatorOrADot)
{
    for (const fs::path& outer : {m_outer / "", m_outer / "."})
    {
        ASSERT_EQ(runSetupVerb("set-aside", outer, m_host), SetupExit::Done) << outer;
        EXPECT_TRUE(isMarked());
        copyVersion(m_app, "1");
        ASSERT_EQ(runSetupVerb("go-back", outer, m_host), SetupExit::Done) << outer;
        EXPECT_FALSE(exists(m_outer));
    }
}

}  // namespace
}  // namespace Vestige::Update::Test
