// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_setup_folders.cpp
/// @brief What the Windows installers' helper does to the user's files
///        (3D_E-S0803, INV-5, INV-6, INV-14). Plain folders, so it runs on every
///        platform; the outer folder has a Hebrew name with brackets throughout.

#include <gtest/gtest.h>

#include "update/setup_folders.h"
#include "update/update_carry.h"
#include "update/update_folders.h"
#include "utils/asset_locator.h"
#include "utils/sha256.h"

#include "test_helpers.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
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
    SetupHost m_host{[](const fs::path&) { return false; }, 0ms};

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
    EXPECT_FALSE(exists(m_app));
    EXPECT_TRUE(isMarked());
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer), SetupExit::Done);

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
    ASSERT_EQ(carryBack(m_outer), SetupExit::Done);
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
        EXPECT_EQ(carryBack(m_outer), SetupExit::Failed);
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
    write(m_app / "vestige.exe", "program 2, and then the disk was full");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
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
    write(m_outer / SET_ASIDE_MARKER_NAME, "from a power cut");

    m_host.runsFrom = [](const fs::path&) { return true; };
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Running);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

TEST_F(SetupFoldersTest, GoingBackAfterACutOffRunGivesTheOlderVersion_INV6)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    write(m_outer / SET_ASIDE_MARKER_NAME, "from a power cut");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 1");
    EXPECT_EQ(read(m_outer / "app.old-kept-1/vestige.exe"), "program 2");
}

TEST_F(SetupFoldersTest, WithoutTheMarkGoingBackChangesNothing_INV6)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(contentsOf(m_outer), before);
}

// The mark cannot be written: a folder with something in it has its name.
TEST_F(SetupFoldersTest, AFailedSetAsidePutsEverythingBack_INV6)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    write(m_outer / SET_ASIDE_MARKER_NAME / "file", "in the way");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Failed);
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
    EXPECT_FALSE(exists(m_app));
    EXPECT_EQ(read(m_old / "vestige.exe"), "program 1");
    copyVersion(m_app, "2");
    ASSERT_EQ(carryBack(m_outer), SetupExit::Done);
    EXPECT_EQ(read(m_app / "vestige.exe"), "program 2");
    EXPECT_EQ(read(m_app / "assets/prefabs/table.json"), "shipped table");
    EXPECT_EQ(read(m_app / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "assets/prefabs/extra.json"), "copied before the power went");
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
    EXPECT_TRUE(exists(m_app));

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
    while (!anyProcessRunsFrom(m_app) && std::chrono::steady_clock::now() < end)
    {
        std::this_thread::sleep_for(20ms);
    }
    copyVersion(m_outer / "app.old", "0");
    EXPECT_FALSE(anyProcessRunsFrom(m_old));
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(runSetupVerb("set-aside", m_outer), SetupExit::Running);
    EXPECT_EQ(contentsOf(m_outer), before);
    running.join();
    EXPECT_FALSE(anyProcessRunsFrom(m_app));
}

#ifdef _WIN32
TEST_F(SetupFoldersTest, AnOpenFileInAppRefusesAndPutsTheOlderFolderBack)
{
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
    EXPECT_EQ(runSetupVerb("delete", m_outer, m_host), SetupExit::Failed);
    EXPECT_FALSE(exists(m_outer));
}

// ------------------------------------------------------------------ uninstall

TEST_F(SetupFoldersTest, AnUninstallWithoutUserFilesLeavesNothing)
{
    copyVersion(m_app, "1");
    write(m_outer / "app.update-2/half.zip", "a cut-off update");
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
    EXPECT_EQ(removeInstall(m_outer), SetupExit::FilesLeft);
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
    ASSERT_EQ(carryBack(m_outer), SetupExit::Done);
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
        EXPECT_EQ(removeInstall(m_outer), SetupExit::FilesNotCopied);
    }
    EXPECT_EQ(read(m_old / HEBREW_NAME), "my chair");
    EXPECT_EQ(read(m_app / "assets/textures/wood.png"), "my wood");
    EXPECT_TRUE(exists(m_app / RELEASE_MANIFEST_NAME));
    EXPECT_FALSE(isMarked());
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
    EXPECT_EQ(removeInstall(m_outer), SetupExit::Done);
    EXPECT_FALSE(exists(m_outer));
}

TEST_F(SetupFoldersTest, RemovingWithoutSettingAsideChangesNothing)
{
    copyVersion(m_app, "2");
    copyVersion(m_old, "1");
    const auto before = contentsOf(m_outer);
    EXPECT_EQ(removeInstall(m_outer), SetupExit::Failed);
    EXPECT_EQ(contentsOf(m_outer), before);
}

// ------------------------------------------------------------ links

TEST_F(SetupFoldersTest, ALinkInAppIsMovedNeverFollowed)
{
    write(m_root / "library/big.glb", "the user's own library");
    copyVersion(m_app, "1");
    linkFolder(m_app / "assets/linked", m_root / "library");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(removeInstall(m_outer), SetupExit::FilesLeft);
    EXPECT_FALSE(exists(m_old));
    EXPECT_FALSE(isRealFolder(m_app / "assets/linked"));
    EXPECT_EQ(read(m_app / "assets/linked/big.glb"), "the user's own library");

    ASSERT_EQ(setAside(m_outer, m_host), SetupExit::Done);
    linkFolder(m_app / "linked", m_root / "library");
    EXPECT_EQ(goBack(m_outer, m_host), SetupExit::Done);
    EXPECT_EQ(read(m_root / "library/big.glb"), "the user's own library");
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
    EXPECT_EQ(setAside(m_outer, m_host), SetupExit::Done);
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
