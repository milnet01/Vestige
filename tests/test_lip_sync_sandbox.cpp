// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_lip_sync_sandbox.cpp
/// @brief Phase 10.9 Slice 5 D11 — pin LipSyncPlayer's path-sandbox
///        for `loadTrack`.
///
/// The sandbox roots are stored in a process-wide static; tests reset
/// to empty in TearDown so they don't leak state between cases.

#include <gtest/gtest.h>
#include "animation/lip_sync.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "test_helpers.h"

namespace fs = std::filesystem;

namespace Vestige::LipSyncSandbox::Test
{

// A Rhubarb track with one cue, valid for loadTrackFromString.
constexpr const char* kValidTrack =
    R"({"mouthCues": [{"start": 0.0, "end": 0.5, "value": "A"}]})";

class LipSyncSandboxTest : public ::testing::Test
{
protected:
    fs::path m_root;
    fs::path m_insidePath;
    fs::path m_outsidePath;

    void SetUp() override
    {
        // Reset process-wide sandbox up-front so a prior test's residual
        // roots can never leak into this fixture (symmetric with TearDown).
        LipSyncPlayer::setSandboxRoots({});
        // Unique per-process + per-test so `ctest -j` doesn't race
        // on a shared temp dir.
        m_root = fs::temp_directory_path()
               / ("vestige_lipsync_sandbox_test_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root / "assets");
        fs::create_directories(m_root / "outside");
        // Both would load, so only the sandbox can turn one away.
        std::ofstream{m_root / "assets" / "ok.json"} << kValidTrack;
        std::ofstream{m_root / "outside" / "evil.json"} << kValidTrack;
        m_insidePath  = m_root / "assets" / "ok.json";
        m_outsidePath = m_root / "outside" / "evil.json";
    }

    void TearDown() override
    {
        // Reset the process-wide sandbox so subsequent tests aren't affected.
        LipSyncPlayer::setSandboxRoots({});
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }
};

TEST_F(LipSyncSandboxTest, SetSandboxRootsRecordsRoots_D11)
{
    LipSyncPlayer::setSandboxRoots({m_root / "assets"});
    ASSERT_EQ(LipSyncPlayer::getSandboxRoots().size(), 1u);
    EXPECT_EQ(LipSyncPlayer::getSandboxRoots()[0], m_root / "assets");
}

TEST_F(LipSyncSandboxTest, LoadTrackOutsideRootReturnsFalse_D11)
{
    LipSyncPlayer::setSandboxRoots({m_root / "assets"});
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrack(m_outsidePath.string()));
}

TEST_F(LipSyncSandboxTest, LoadTrackInsideRootIsAccepted)
{
    LipSyncPlayer::setSandboxRoots({m_root / "assets"});
    LipSyncPlayer player;
    EXPECT_TRUE(player.loadTrack(m_insidePath.string()));
}

// No roots configured means nothing is trusted, not everything (C-341).
TEST_F(LipSyncSandboxTest, LoadTrackWithoutRootsIsRefused)
{
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrack(m_insidePath.string()));
}

// C-461 — a .tsv path is read with the TSV parser, not the JSON one.
TEST_F(LipSyncSandboxTest, LoadTrackReadsTsvByExtension_C461)
{
    const fs::path tsv = m_root / "assets" / "track.tsv";
    std::ofstream{tsv} << "0.00\tA\n0.50\tX\n";
    LipSyncPlayer::setSandboxRoots({m_root / "assets"});
    LipSyncPlayer player;
    ASSERT_TRUE(player.loadTrack(tsv.string()));
    ASSERT_NE(player.getTrack(), nullptr);
    EXPECT_EQ(player.getTrack()->cues.size(), 2u);
}

// Only a Rhubarb .json or .tsv file is opened (C-341, C-461).
TEST_F(LipSyncSandboxTest, LoadTrackRefusesOtherExtensions)
{
    const fs::path other = m_root / "assets" / "track.txt";
    std::ofstream{other} << kValidTrack;
    LipSyncPlayer::setSandboxRoots({m_root / "assets"});
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrack(other.string()));
}

// 3D_E-1489: nested brackets cost memory and time out of all proportion.
TEST_F(LipSyncSandboxTest, ADeeplyNestedTrackIsRefused_1489)
{
    constexpr std::size_t DEPTH = 5000;
    const fs::path deep = m_root / "assets" / "deep.json";
    std::ofstream{deep} << R"({"mouthCues": [{"start": 0.0, "end": 0.5, "value": "A"}], "extra": )"
                        << std::string(DEPTH, '[') << std::string(DEPTH, ']') << "}";
    LipSyncPlayer::setSandboxRoots({m_root / "assets"});
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrack(deep.string()));
    EXPECT_EQ(player.getTrack(), nullptr);
}

}  // namespace Vestige::LipSyncSandbox::Test
