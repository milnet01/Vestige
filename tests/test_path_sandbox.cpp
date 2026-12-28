// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_path_sandbox.cpp
/// @brief Phase 10.9 Slice 5 D1 — pin path-traversal guards.

#include <gtest/gtest.h>
#include "utils/path_sandbox.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "test_helpers.h"

namespace fs = std::filesystem;

namespace Vestige::PathSandbox::Test
{

class PathSandboxTest : public ::testing::Test
{
protected:
    fs::path m_root;

    void SetUp() override
    {
        // Unique per-process + per-test so `ctest -j` doesn't race on
        // a shared temp dir.
        m_root = fs::temp_directory_path()
               / ("vestige_path_sandbox_test_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root / "assets" / "ok");
        fs::create_directories(m_root / "sibling");
        std::ofstream{m_root / "assets" / "ok" / "in.png"} << "ok";
        std::ofstream{m_root / "sibling" / "out.png"} << "out";
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }
};

TEST(PathSandboxAsset, RefusesRootedAndTraversingPathsOnEveryPlatform)
{
    for (const char* path : {"/etc/passwd", "\\\\server\\share\\a.png", "\\rooted.png",
                             "C:foo.png", "C:\\foo.png", "../a.png", "a/../../b.png",
                             "..\\a.png", "a\\..\\..\\b.png"})
    {
        EXPECT_FALSE(isSafeRelativeAsset(path)) << path;
    }
}

TEST(PathSandboxAsset, NamesWindowsTakesForDevicesAreKnownAndKept)
{
    for (const char* path : {"NUL", "con", "COM1.wav", "lpt9.tar.gz", "textures/Aux.png",
                             "prn/a.png", "a\\nul .txt", "conin$", "nul:x"})
    {
        EXPECT_TRUE(namesWindowsDevice(path)) << path;
        EXPECT_TRUE(isSafeRelativeAsset(path)) << path << " would be lost from a scene";
    }
}

TEST(PathSandboxAsset, AcceptsPlainAssetPaths)
{
    for (const char* path : {"", "a.png", "textures/a.png", "textures\\a.png", "a..b/c.png",
                             "console.png", "common/a.png", "com10.wav", "com0.wav", "a.con",
                             "auxiliary/nulls.wav", "lpt.png"})
    {
        EXPECT_TRUE(isSafeRelativeAsset(path)) << path;
        EXPECT_FALSE(namesWindowsDevice(path)) << path;
    }
}

// Windows alone would open a device; elsewhere it is a file like any other.
TEST_F(PathSandboxTest, ADeviceNameIsRefusedOnlyWhereItOpensADevice)
{
    const fs::path folder = m_root / "assets";
    const std::string file = (folder / "aux.wav").string();
#ifdef _WIN32
    EXPECT_EQ(validateInsideRoots(file, {folder}), "");
    EXPECT_EQ(resolveUriIntoBase(folder, "aux.wav"), "");
    EXPECT_EQ(validateDirectlyInFolder(file, folder), "");
    EXPECT_NE(refusalReason(file).find("Windows reserves the name"), std::string::npos);
#else
    EXPECT_NE(validateInsideRoots(file, {folder}), "");
    EXPECT_NE(resolveUriIntoBase(folder, "aux.wav"), "");
    EXPECT_NE(validateDirectlyInFolder(file, folder), "");
    EXPECT_EQ(refusalReason(file), "escapes sandbox");
#endif
}

TEST_F(PathSandboxTest, ResolveUriIntoBaseAcceptsFileInsideBase_D1)
{
    auto out = resolveUriIntoBase(m_root / "assets", "ok/in.png");
    EXPECT_NE(out, "");
    EXPECT_NE(out.find("ok"), std::string::npos);
}

TEST_F(PathSandboxTest, ResolveUriIntoBaseRejectsParentTraversal_D1)
{
    auto out = resolveUriIntoBase(m_root / "assets", "../sibling/out.png");
    EXPECT_EQ(out, "");
}

// Slice 18 Ts4: dropped `ResolveUriIntoBaseRejectsSiblingPrefixCollision_D1`
// — `ValidateInsideRootsRejectsSiblingPrefixCollision_D1` below is the
// canonical pin for the M16 sibling-prefix rule. Both call sites
// route through the same underlying canonical-path comparison; if
// one regresses, both do.

TEST_F(PathSandboxTest, ResolveUriIntoBaseEmptyUriReturnsEmpty_D1)
{
    auto out = resolveUriIntoBase(m_root / "assets", "");
    EXPECT_EQ(out, "");
}

TEST_F(PathSandboxTest, ResolveUriIntoBaseEqualsBaseAcceptsBaseItself_D1)
{
    auto out = resolveUriIntoBase(m_root / "assets", ".");
    EXPECT_NE(out, "");
}

TEST_F(PathSandboxTest, ValidateInsideRootsAcceptsAbsolutePathInsideRoot_D1)
{
    auto abs = m_root / "assets" / "ok" / "in.png";
    auto out = validateInsideRoots(abs, {m_root / "assets"});
    EXPECT_NE(out, "");
}

TEST_F(PathSandboxTest, ValidateInsideRootsRejectsAbsolutePathOutsideRoot_D1)
{
    auto abs = m_root / "sibling" / "out.png";
    auto out = validateInsideRoots(abs, {m_root / "assets"});
    EXPECT_EQ(out, "");
}

TEST_F(PathSandboxTest, ValidateInsideRootsAcceptsAnyOfMultipleRoots_D1)
{
    auto abs = m_root / "sibling" / "out.png";
    auto out = validateInsideRoots(abs, {m_root / "assets", m_root / "sibling"});
    EXPECT_NE(out, "");
}

TEST_F(PathSandboxTest, ValidateInsideRootsEmptyRootsReturnsCanonUnchanged_D1)
{
    // Backwards-compat: no roots configured → no sandbox active.
    auto abs = m_root / "sibling" / "out.png";
    auto out = validateInsideRoots(abs, {});
    EXPECT_NE(out, "");
}

TEST_F(PathSandboxTest, ValidateInsideRootsRejectsSiblingPrefixCollision_D1)
{
    fs::create_directories(m_root / "assets_evil");
    std::ofstream{m_root / "assets_evil" / "x.png"} << "x";

    auto abs = m_root / "assets_evil" / "x.png";
    auto out = validateInsideRoots(abs, {m_root / "assets"});
    EXPECT_EQ(out, "");
}

// A folder the user links into the asset tree (assets/models/nature_local/*
// -> "/mnt/Games/3D Engine Assets/...") must load. The engine installs
// linkedTargets(assetRoot) as extra roots; before that, every tree and prop
// in the meadow was refused as "escapes sandbox".
class PathSandboxLinkTest : public PathSandboxTest
{
protected:
    void SetUp() override
    {
        PathSandboxTest::SetUp();
        fs::create_directories(m_root / "library" / "trees");
        std::ofstream{m_root / "library" / "trees" / "tree.gltf"} << "t";
        std::error_code ec;
        fs::create_directory_symlink(m_root / "library" / "trees",
                                     m_root / "assets" / "ok" / "linked", ec);
        if (ec)
            GTEST_SKIP() << "cannot create a symlink here: " << ec.message();
    }

    std::vector<fs::path> rootsWithLinks() const
    {
        std::vector<fs::path> roots{m_root / "assets"};
        for (const auto& t : linkedTargets(m_root / "assets"))
            roots.push_back(t);
        return roots;
    }
};

TEST_F(PathSandboxLinkTest, FileThroughLinkInsideRootIsAccepted)
{
    auto p = m_root / "assets" / "ok" / "linked" / "tree.gltf";
    EXPECT_EQ(validateInsideRoots(p, {m_root / "assets"}), "");  // the old refusal
    EXPECT_NE(validateInsideRoots(p, rootsWithLinks()), "");
}

TEST_F(PathSandboxLinkTest, ParentTraversalOutOfLinkTargetIsStillRejected)
{
    auto p = m_root / "assets" / "ok" / "linked" / ".." / ".." / "sibling" / "out.png";
    auto out = validateInsideRoots(p, rootsWithLinks());
#ifdef _WIN32
    // Win32 resolves ".." as text before following links, so this names
    // assets/sibling/out.png, still inside the root. Whatever is accepted
    // must be that, never somewhere outside.
    if (!out.empty())
        EXPECT_EQ(out.rfind(fs::weakly_canonical(m_root / "assets").string(), 0), 0u) << out;
#else
    // POSIX follows the link first: library/trees/.. is library/, and
    // ../../sibling leaves the target entirely.
    EXPECT_EQ(out, "");
#endif
}

TEST_F(PathSandboxLinkTest, LinksOutsideTheRootAreNotTrusted)
{
    std::error_code ec;
    fs::create_directory_symlink(m_root / "library", m_root / "sibling" / "lib", ec);
    ASSERT_FALSE(ec) << ec.message();
    auto targets = linkedTargets(m_root / "assets");
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0], fs::weakly_canonical(m_root / "library" / "trees"));
}

namespace
{
/// Makes @a link lead to the folder @a target: a symlink, or on Windows, where
/// that needs a privilege, a junction. False when neither can be made.
bool linkFolder(const fs::path& target, const fs::path& link)
{
    std::error_code ec;
    fs::create_directory_symlink(target, link, ec);
#ifdef _WIN32
    if (ec)
    {
        const std::string command = "cmd /c mklink /J \"" + link.string() + "\" \""
                                  + target.string() + "\" >NUL 2>&1";
        return std::system(command.c_str()) == 0;
    }
#endif
    return !ec;
}
}  // namespace

TEST_F(PathSandboxTest, OnlyAFileDirectlyInTheFolderIsAccepted)
{
    EXPECT_NE(validateDirectlyInFolder(m_root / "sibling" / "out.png", m_root / "sibling"), "");
    EXPECT_NE(validateDirectlyInFolder(m_root / "assets" / ".." / "sibling" / "out.png",
                                       m_root / "sibling"), "");
    EXPECT_EQ(validateDirectlyInFolder(m_root / "assets" / "ok" / "in.png", m_root / "assets"), "")
        << "a file further down was accepted";
    EXPECT_EQ(validateDirectlyInFolder(m_root / "assets" / "ok" / "in.png", m_root / "sibling"), "");
    EXPECT_EQ(validateDirectlyInFolder(m_root / "sibling" / "out.png", {}), "");
}

TEST_F(PathSandboxTest, AFolderThatIsALinkIsNotTrusted)
{
    if (!linkFolder(m_root / "sibling", m_root / "assets" / "linked"))
    {
        GTEST_SKIP() << "cannot link a folder here";
    }
    const fs::path linked = m_root / "assets" / "linked";
    EXPECT_EQ(validateDirectlyInFolder(linked / "out.png", linked), "");
    EXPECT_EQ(validateDirectlyInFolder(m_root / "sibling" / "out.png", linked), "");

    // A link higher up is how the user reached the place, not a way out of it.
    ASSERT_TRUE(linkFolder(m_root / "assets", m_root / "shortcut"));
    EXPECT_NE(validateDirectlyInFolder(m_root / "shortcut" / "ok" / "in.png",
                                       m_root / "shortcut" / "ok"), "");
}

// Only the asset root and the targets of links inside it are roots: a path
// under the folder the program was started from is not an asset (C-340).
TEST_F(PathSandboxTest, AssetSandboxRootsLeaveOutTheWorkingDirectory)
{
    struct CwdGuard
    {
        fs::path previous = fs::current_path();
        ~CwdGuard()
        {
            std::error_code ec;
            fs::current_path(previous, ec);
        }
    } guard;
    fs::current_path(m_root / "sibling");

    const auto roots = assetSandboxRoots(m_root / "assets");
    EXPECT_NE(validateInsideRoots(m_root / "assets" / "ok" / "in.png", roots), "");
    EXPECT_EQ(validateInsideRoots(m_root / "sibling" / "out.png", roots), "");
}

#ifndef _WIN32
// A link whose target is a filesystem root, a home folder or a folder holding
// the asset root would make the sandbox cover far more than assets (C-352).
TEST_F(PathSandboxLinkTest, BroadLinkTargetsAreNotTrusted)
{
    fs::create_directories(m_root / "users" / "me");
    const char* oldHome = std::getenv("HOME");
    const std::string savedHome = oldHome ? oldHome : "";
    setenv("HOME", (m_root / "users" / "me").c_str(), 1);

    std::error_code ec;
    fs::create_directory_symlink("/", m_root / "assets" / "ok" / "top", ec);
    ASSERT_FALSE(ec) << ec.message();
    fs::create_directory_symlink(m_root, m_root / "assets" / "ok" / "up", ec);
    ASSERT_FALSE(ec) << ec.message();
    fs::create_directory_symlink(m_root / "users" / "me", m_root / "assets" / "ok" / "home", ec);
    ASSERT_FALSE(ec) << ec.message();
    fs::create_directory_symlink(m_root / "users", m_root / "assets" / "ok" / "users", ec);
    ASSERT_FALSE(ec) << ec.message();

    const auto targets = linkedTargets(m_root / "assets");

    if (oldHome)
        setenv("HOME", savedHome.c_str(), 1);
    else
        unsetenv("HOME");

    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0], fs::weakly_canonical(m_root / "library" / "trees"));
}
#endif

}  // namespace Vestige::PathSandbox::Test
