// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_log_hygiene.cpp
/// @brief Log text from files is escaped, log lines carry no absolute paths,
///        and drained GL errors are logged.
#include "core/logger.h"
#include "audio/audio_clip.h"
#include "animation/lip_sync.h"
#include "renderer/gl_error_log.h"
#include "scripting/script_graph.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "test_helpers.h"

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{

class LogHygieneTest : public ::testing::Test
{
protected:
    LogLevel m_savedLevel = LogLevel::Info;
    fs::path m_dir;

    void SetUp() override
    {
        m_savedLevel = Logger::getLevel();
        Logger::setLevel(LogLevel::Trace);
        Logger::clearEntries();
        m_dir = fs::temp_directory_path()
              / ("vestige_log_hygiene_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_dir, ec);
        fs::create_directories(m_dir);
    }

    void TearDown() override
    {
        Logger::closeLogFile();
        Logger::setLevel(m_savedLevel);
        Logger::clearEntries();
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }

    static bool anyEntryContains(const std::string& needle)
    {
        for (const auto& e : Logger::getEntries())
        {
            if (e.message.find(needle) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    static bool hasControlCharacter(const std::string& s)
    {
        for (unsigned char c : s)
        {
            if (c < 0x20 || c == 0x7f)
            {
                return true;
            }
        }
        return false;
    }
};

} // namespace

// C-701 / C-708 / C-710
TEST_F(LogHygieneTest, ControlCharactersAreEscapedInEntries)
{
    Logger::info(std::string("scene 'a\nforged\x1b[31m\r\tb\x7f'"));
    const auto entries = Logger::getEntries();
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_FALSE(hasControlCharacter(entries[0].message));
    EXPECT_NE(entries[0].message.find("forged"), std::string::npos);
}

TEST_F(LogHygieneTest, ControlCharactersCannotForgeALineInTheLogFile)
{
    Logger::openLogFile(m_dir.string());
    Logger::warning("first\n[Vestige][ERROR] forged line");
    Logger::closeLogFile();

    std::string fileText;
    for (const auto& f : fs::directory_iterator(m_dir))
    {
        std::ifstream in(f.path());
        std::stringstream ss;
        ss << in.rdbuf();
        fileText = ss.str();
    }
    ASSERT_FALSE(fileText.empty());
    EXPECT_EQ(fileText.find("\n[Vestige][ERROR] forged"), std::string::npos);
    EXPECT_NE(fileText.find("forged line"), std::string::npos);
}

// C-325
#ifndef _WIN32
TEST_F(LogHygieneTest, LogFileIsPrivateToTheUser)
{
    Logger::openLogFile(m_dir.string());
    Logger::closeLogFile();
    int found = 0;
    for (const auto& f : fs::directory_iterator(m_dir))
    {
        ++found;
        const auto perms = fs::status(f.path()).permissions();
        EXPECT_EQ(perms & (fs::perms::group_all | fs::perms::others_all), fs::perms::none);
    }
    EXPECT_EQ(found, 1);
}
#endif

// C-325
TEST_F(LogHygieneTest, OldLogFilesArePrunedToTheNewest)
{
    const int total = static_cast<int>(Logger::kMaxLogFiles) + 10;
    for (int i = 0; i < total; ++i)
    {
        char name[64];
        std::snprintf(name, sizeof(name), "vestige_20200101_%06d.log", i);
        std::ofstream(m_dir / name) << "old";
    }
    std::ofstream(m_dir / "notes.txt") << "keep";
    Logger::openLogFile(m_dir.string());
    Logger::closeLogFile();

    std::size_t logs = 0;
    for (const auto& f : fs::directory_iterator(m_dir))
    {
        const std::string n = f.path().filename().string();
        if (n.rfind("vestige_", 0) == 0)
        {
            ++logs;
        }
    }
    EXPECT_EQ(logs, Logger::kMaxLogFiles);
    EXPECT_FALSE(fs::exists(m_dir / "vestige_20200101_000000.log"));
    char newest[64];
    std::snprintf(newest, sizeof(newest), "vestige_20200101_%06d.log", total - 1);
    EXPECT_TRUE(fs::exists(m_dir / newest));
    EXPECT_TRUE(fs::exists(m_dir / "notes.txt"));
}

// C-414: a second log opened in the same second (another run, or a reopen)
// gets its own file instead of truncating the first one.
TEST_F(LogHygieneTest, TwoLogsOpenedInOneSecondDoNotShareAFile)
{
    Logger::openLogFile(m_dir.string());
    Logger::warning("from the first run");
    Logger::openLogFile(m_dir.string());
    Logger::warning("from the second run");
    Logger::closeLogFile();

    int files = 0;
    bool firstKept = false;
    for (const auto& f : fs::directory_iterator(m_dir))
    {
        ++files;
        std::ifstream in(f.path());
        std::stringstream ss;
        ss << in.rdbuf();
        firstKept = firstKept || ss.str().find("from the first run") != std::string::npos;
    }
    EXPECT_EQ(files, 2);
    EXPECT_TRUE(firstKept);
}

TEST_F(LogHygieneTest, OrdinaryTextIsUnchanged)
{
    Logger::info("Loaded 3 nodes (ok) \xC3\xA9");
    const auto entries = Logger::getEntries();
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].message, "Loaded 3 nodes (ok) \xC3\xA9");
}

// C-675 (also covers the "Log file opened" line, C-674)
TEST_F(LogHygieneTest, OpeningTheLogFileDoesNotLogItsFolder)
{
    Logger::openLogFile(m_dir.string());
    EXPECT_FALSE(anyEntryContains(m_dir.string()));
    EXPECT_TRUE(anyEntryContains("vestige_"));
}

TEST_F(LogHygieneTest, AudioClipLogsDoNotCarryTheFolder)
{
    const std::string dir = VESTIGE_AUDIO_FIXTURES_DIR;
    ASSERT_TRUE(AudioClip::loadFromFile(dir + "/clip_test.mp3").has_value());
    EXPECT_TRUE(anyEntryContains("clip_test.mp3"));
    AudioClip::loadFromFile((m_dir / "missing.ogg").string());
    EXPECT_FALSE(anyEntryContains(dir));
    EXPECT_FALSE(anyEntryContains(m_dir.string()));
}

// C-682
TEST_F(LogHygieneTest, LipSyncRejectionDoesNotLogTheRejectedFolder)
{
    fs::create_directories(m_dir / "assets");
    fs::create_directories(m_dir / "outside");
    std::ofstream{m_dir / "outside" / "evil.json"} << "{}";
    LipSyncPlayer::setSandboxRoots({m_dir / "assets"});
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrack((m_dir / "outside" / "evil.json").string()));
    LipSyncPlayer::setSandboxRoots({});
    EXPECT_TRUE(anyEntryContains("path rejected"));
    EXPECT_FALSE(anyEntryContains(m_dir.string()));
}

// 3D_E-1489
TEST_F(LogHygieneTest, AMissingLipSyncTrackDoesNotLogItsFolder)
{
    LipSyncPlayer::setSandboxRoots({m_dir});
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrack((m_dir / "missing.json").string()));
    EXPECT_FALSE(player.loadTrack((m_dir / "missing.tsv").string()));
    LipSyncPlayer::setSandboxRoots({});
    EXPECT_TRUE(anyEntryContains("missing.json"));
    EXPECT_TRUE(anyEntryContains("missing.tsv"));
    EXPECT_FALSE(anyEntryContains(m_dir.string()));
}

// C-692
TEST_F(LogHygieneTest, ScriptGraphLogsDoNotCarryTheFolder)
{
    const fs::path good = m_dir / "good.vscript";
    const fs::path bad = m_dir / "bad.vscript";
    ScriptGraph graph;
    ASSERT_TRUE(graph.saveToFile(good.string()));
    EXPECT_TRUE(ScriptGraph::loadFromChosenFile(good.string()).has_value());
    std::ofstream{bad} << "{ not json";
    EXPECT_FALSE(ScriptGraph::loadFromChosenFile(bad.string()).has_value());
    EXPECT_FALSE(ScriptGraph::loadFromChosenFile((m_dir / "none.vscript").string()).has_value());
    EXPECT_TRUE(anyEntryContains("good.vscript"));
    EXPECT_FALSE(anyEntryContains(m_dir.string()));
}

// C-687
TEST_F(LogHygieneTest, DrainedGlErrorsAreLogged)
{
    const std::vector<unsigned> pending = {0x0502u, 0x0500u};
    std::size_t next = 0;
    auto getError = [&pending, &next]() -> unsigned
    {
        return next < pending.size() ? pending[next++] : 0u;
    };
    EXPECT_EQ(logAndDrainGlErrors("IBL generation", getError), 2);
    EXPECT_TRUE(anyEntryContains("0x0502"));
    EXPECT_TRUE(anyEntryContains("0x0500"));
    EXPECT_TRUE(anyEntryContains("IBL generation"));
}

TEST_F(LogHygieneTest, NoPendingGlErrorLogsNothing)
{
    EXPECT_EQ(logAndDrainGlErrors("probe capture", []() -> unsigned { return 0u; }), 0);
    EXPECT_TRUE(Logger::getEntries().empty());
}
