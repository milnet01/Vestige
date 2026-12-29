// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_string_table.cpp
/// @brief Tests for the localization StringTable (Phase 10 Localization L4).
///        See docs/phases/phase_10_localization_design.md § 5.5
///        and § 8 tests 13-15.
#include <gtest/gtest.h>

#include "localization/string_table.h"
#include "test_helpers.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{
/// Keeps each test's language files in a folder removed when the test ends.
class StringTableTest : public ::testing::Test
{
protected:
    /// Writes `content` to a new .json file and returns its path.
    fs::path writeTempJson(const std::string& name, const std::string& content)
    {
        const fs::path path = m_folder.path() / (name + ".json");
        std::ofstream(path) << content;
        return path;
    }

private:
    Testing::ScopedTempDir m_folder{"string_table"};
};
} // namespace

// Test 13 — after loading a table, a present key resolves to its value.
TEST_F(StringTableTest, LookupHit)
{
    const fs::path p = writeTempJson("hit", R"({
        "ui.menu.start_game": "Start Game",
        "ui.menu.settings": "Settings"
    })");

    StringTable t;
    ASSERT_TRUE(t.loadFromFile(p.string()));
    EXPECT_EQ(t.get("ui.menu.start_game"), "Start Game");
    EXPECT_TRUE(t.contains("ui.menu.start_game"));
    EXPECT_EQ(t.size(), 2u);
}

// Test 14 — a missing key returns the key itself (silent passthrough).
TEST_F(StringTableTest, LookupMissReturnsKey)
{
    const fs::path p = writeTempJson("miss", R"({ "present.key": "value" })");

    StringTable t;
    ASSERT_TRUE(t.loadFromFile(p.string()));
    EXPECT_EQ(t.get("missing.key"), "missing.key");
    EXPECT_FALSE(t.contains("missing.key"));
}

// Test 15 — loading a missing file returns false and leaves a prior load
// intact (pins boot-without-translations behaviour).
TEST_F(StringTableTest, LoadMissingFileReturnsFalse)
{
    const fs::path good = writeTempJson("prior", R"({ "kept.key": "kept" })");

    StringTable t;
    ASSERT_TRUE(t.loadFromFile(good.string()));
    EXPECT_EQ(t.get("kept.key"), "kept");

    EXPECT_FALSE(t.loadFromFile("/does/not/exist/vestige_nope.json"));

    // Prior load survives the failed reload.
    EXPECT_EQ(t.get("kept.key"), "kept");
    EXPECT_EQ(t.size(), 1u);
}

// C-653: find() reports a hit with its value, a value equal to its key
// included, and a miss as null.
TEST_F(StringTableTest, FindTellsHitFromMissInOneLookup)
{
    const fs::path p = writeTempJson("find", R"({ "a.key": "Value", "same": "same" })");
    StringTable t;
    ASSERT_TRUE(t.loadFromFile(p.string()));

    const std::string* hit = t.find("a.key");
    ASSERT_NE(hit, nullptr);
    EXPECT_EQ(*hit, "Value");
    const std::string* same = t.find("same");
    ASSERT_NE(same, nullptr);
    EXPECT_EQ(*same, "same");
    EXPECT_EQ(t.find("missing.key"), nullptr);
}
