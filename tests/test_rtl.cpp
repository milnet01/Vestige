// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_rtl.cpp
/// @brief Tests for the one-line Unicode Bidirectional Algorithm (UAX #9).
///        See docs/phases/phase_10_localization_design.md § 5.4 (RTL-INV-1..4)
///        and § 8 tests 10-12.
#include <gtest/gtest.h>

#include "ui/text_wrap.h"
#include "utils/rtl.h"
#include "utils/utf8.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

const std::string kLrm = "\xE2\x80\x8E";  // U+200E
const std::string kRlm = "\xE2\x80\x8F";  // U+200F

std::string encoded(const std::vector<uint32_t>& cps)
{
    std::string text;
    for (const uint32_t cp : cps)
    {
        utf8::encode(cp, text);
    }
    return text;
}

/// What a line drawn left to right shows, as UTF-8.
std::string drawn(const std::string& logical)
{
    return encoded(rtl::toVisualOrder(utf8::decode(logical)));
}

/// The pieces of a line in the order they stand on screen, from the left. A
/// Hebrew piece is given as typed, and is turned round here; any other piece,
/// brackets included, is given as it looks.
std::string onScreen(const std::vector<std::string>& pieces)
{
    std::string line;
    for (const std::string& piece : pieces)
    {
        std::vector<uint32_t> cps = utf8::decode(piece);
        if (utf8::isHebrew(cps.front()))
        {
            std::reverse(cps.begin(), cps.end());
        }
        line += encoded(cps);
    }
    return line;
}

} // namespace

// Codepoints used below (decimal):
//   72 'H', 105 'i', 32 ' '
//   שלום = 1513 ש, 1500 ל, 1493 ו, 1501 ם
//   עולם = 1506 ע, 1493 ו, 1500 ל, 1501 ם

// Test 11 / RTL-INV-1 — pure-Latin passes through unchanged.
TEST(Rtl, LatinPassthrough)
{
    const std::vector<uint32_t> in = {72, 105};
    EXPECT_EQ(rtl::toVisualOrder(in), in);
}

// Test 10 / RTL-INV-2 — pure-Hebrew "שלום" is reversed.
TEST(Rtl, HebrewReverse)
{
    const std::vector<uint32_t> in = {1513, 1500, 1493, 1501};
    const std::vector<uint32_t> expected = {1501, 1493, 1500, 1513};
    EXPECT_EQ(rtl::toVisualOrder(in), expected);
}

// Test 12 / RTL-INV-3 — mixed "Hi שלום": "Hi " stays LTR, Hebrew run reverses.
TEST(Rtl, MixedScriptRunReversal)
{
    const std::vector<uint32_t> in       = {72, 105, 32, 1513, 1500, 1493, 1501};
    const std::vector<uint32_t> expected = {72, 105, 32, 1501, 1493, 1500, 1513};
    EXPECT_EQ(rtl::toVisualOrder(in), expected);
}

// RTL-INV-4 — empty input → empty output, no crash.
TEST(Rtl, EmptyInput)
{
    const std::vector<uint32_t> in;
    EXPECT_TRUE(rtl::toVisualOrder(in).empty());
}

// Multi-word Hebrew "שלום עולם" reverses as ONE unit (interior space joins the
// run) so word order is correct — not just letters reversed within each word.
// Goes beyond the literal design test; essential for real Hebrew plaque text.
TEST(Rtl, MultiWordHebrewReversesAsUnit)
{
    const std::vector<uint32_t> in =
        {1513, 1500, 1493, 1501, 32, 1506, 1493, 1500, 1501};
    const std::vector<uint32_t> expected =
        {1501, 1500, 1493, 1506, 32, 1501, 1493, 1500, 1513};
    EXPECT_EQ(rtl::toVisualOrder(in), expected);
}

// The first letter sets the direction: after a Hebrew one, Latin is on its left.
TEST(Rtl, HebrewFirstLineStartsOnTheRight)
{
    const std::vector<uint32_t> in       = {1513, 32, 97};  // shin, space, 'a'
    const std::vector<uint32_t> expected = {97, 32, 1513};
    EXPECT_EQ(rtl::toVisualOrder(in), expected);
}

// Interface texts of the kinds that ship, with the order UAX #9 gives them.
TEST(Rtl, PunctuationEndsAHebrewLineOnTheLeft)
{
    EXPECT_EQ(drawn("הסיור מושהה."), onScreen({".", "מושהה", " ", "הסיור"}));
    EXPECT_EQ(drawn("שמירה בשם..."), onScreen({"...", "בשם", " ", "שמירה"}));
    EXPECT_EQ(drawn("הקש על מקש..."), onScreen({"...", "מקש", " ", "על", " ", "הקש"}));
}

// The brackets hold Latin text in a Hebrew line, so they go with the line (N0)
// and are mirrored; the key's name keeps its own direction.
TEST(Rtl, KeyNameInBracketsKeepsItsBrackets)
{
    EXPECT_EQ(drawn("הקש [E] כדי לפתוח"),
              onScreen({"לפתוח", " ", "כדי", " ", "[E]", " ", "הקש"}));
    EXPECT_EQ(drawn("לחצו על [F10] כדי להעביר את השמע"),
              onScreen({"השמע", " ", "את", " ", "להעביר", " ", "כדי", " ", "[F10]", " ",
                        "על", " ", "לחצו"}));
}

TEST(Rtl, HyphenAndBracketsInsideHebrewStayInPlace)
{
    EXPECT_EQ(drawn("צליל תלת-ממדי באוזניות"),
              onScreen({"באוזניות", " ", "ממדי", "-", "תלת", " ", "צליל"}));
    EXPECT_EQ(drawn("תאורה דינמית (תאורה גלובלית)"),
              onScreen({"(", "גלובלית", " ", "תאורה", ")", " ", "דינמית", " ", "תאורה"}));
    EXPECT_EQ(drawn("הקפאת עדכוני תאורה (תנועה מופחתת)"),
              onScreen({"(", "מופחתת", " ", "תנועה", ")", " ", "תאורה", " ", "עדכוני", " ",
                        "הקפאת"}));
}

TEST(Rtl, NumbersReadLeftToRight)
{
    EXPECT_EQ(drawn("עמוד 12 מתוך 30"), onScreen({"30", " ", "מתוך", " ", "12", " ", "עמוד"}));
    // Separators inside a number, and the signs touching it, belong to it
    // (W4, W5). A sign with no digit after it does not.
    EXPECT_EQ(drawn("מחיר 1,250.75$ בלבד"),
              onScreen({"בלבד", " ", "1,250.75$", " ", "מחיר"}));
    EXPECT_EQ(drawn("עמוד 12, שורה"), onScreen({"שורה", " ,", "12", " ", "עמוד"}));
    // A number after a Latin word stays on its right (W7).
    EXPECT_EQ(drawn("מסך MSAA 4 פעיל"), onScreen({"פעיל", " ", "MSAA 4", " ", "מסך"}));
}

TEST(Rtl, HebrewInsideALatinLine)
{
    EXPECT_EQ(drawn("VESTIGE  הגדרות"), onScreen({"VESTIGE  ", "הגדרות"}));
    // A number counts as right to left beside a Hebrew word (N1).
    EXPECT_EQ(drawn("He read שלום 7 times."),
              onScreen({"He read ", "7", " ", "שלום", " times."}));
    // Hebrew brackets after Hebrew text, and Latin ones after Latin (N0).
    EXPECT_EQ(drawn("Say שלום (עולם) now"),
              onScreen({"Say ", "(", "עולם", ")", " ", "שלום", " now"}));
    EXPECT_EQ(drawn("Say (עולם) now"), onScreen({"Say (", "עולם", ") now"}));
}

// A bracket pair in a Latin line, where the text beside a bracket alone would
// give another order (N0).
TEST(Rtl, BracketPairsGetOneDirection)
{
    // Holding a Latin letter, the pair is Latin, also after Hebrew text (N0 b).
    EXPECT_EQ(drawn("Say שלום (x עולם) now"),
              onScreen({"Say ", "שלום", " (x ", "עולם", ") now"}));
    // The closing bracket stands between two Hebrew words and stays Latin.
    EXPECT_EQ(drawn("Say שלום (x עולם) הסיור now"),
              onScreen({"Say ", "שלום", " (x ", "עולם", ") ", "הסיור", " now"}));
    // Holding Hebrew only, it goes with the Latin text before it (N0 c).
    EXPECT_EQ(drawn("Say (עולם) שלום"), onScreen({"Say (", "עולם", ") ", "שלום"}));
}

// Nested and unmatched brackets, and a bracket pair with only spaces inside.
TEST(Rtl, OddBrackets)
{
    EXPECT_EQ(drawn("אב (גד [a] הו) זח"),
              onScreen({"זח", " (", "הו", " [a] ", "גד", ") ", "אב"}));
    EXPECT_EQ(drawn("אב (a"), onScreen({"a", ") ", "אב"}));
    EXPECT_EQ(drawn("אב a) גד"), onScreen({"גד", " (", "a", " ", "אב"}));
    EXPECT_EQ(drawn("אב ( ) גד"), onScreen({"גד", " ( ) ", "אב"}));

}

// UAX #9 keeps track of 63 open brackets and pairs none once there are more
// (BD16). A paired closing bracket is Hebrew like the text inside and before
// it; an unpaired one, between Hebrew and Latin, goes with the Latin line.
TEST(Rtl, BracketsPairUpTo63Deep)
{
    const auto nested = [](std::size_t depth)
    {
        return "Say שלום " + std::string(depth, '(') + "עולם" + std::string(depth, ')') + " now";
    };
    EXPECT_EQ(drawn(nested(63)),
              onScreen({"Say ", std::string(63, '('), "עולם", std::string(63, ')'), " ", "שלום",
                        " now"}));
    EXPECT_EQ(drawn(nested(64)),
              onScreen({"Say ", "עולם", std::string(64, ')'), " ", "שלום", std::string(64, ')'),
                        " now"}));
}

// The Hebrew face draws a point from the left edge of its letter, so each
// point stands directly before the letter it was typed after.
TEST(Rtl, VowelPointsStayOnTheirLetters)
{
    const uint32_t shin = 0x05E9, lamed = 0x05DC, qamats = 0x05B8, shinDot = 0x05C1;
    const std::vector<uint32_t> in = {shin, shinDot, qamats, lamed, qamats, '.'};
    const std::vector<uint32_t> expected = {'.', qamats, lamed, qamats, shinDot, shin};
    EXPECT_EQ(rtl::toVisualOrder(in), expected);

    // A Latin letter's accent stays after it, also inside a Hebrew line.
    const std::vector<uint32_t> mixed = {shin, ' ', 'e', 0x0301, 'a'};
    const std::vector<uint32_t> mixedExpected = {'e', 0x0301, 'a', ' ', shin};
    EXPECT_EQ(rtl::toVisualOrder(mixed), mixedExpected);
}

TEST(Rtl, SpacesAtTheEndGoToTheEndingSide)
{
    EXPECT_EQ(drawn("שלום  "), onScreen({"  ", "שלום"}));
    EXPECT_EQ(drawn("Hi שלום  "), onScreen({"Hi ", "שלום", "  "}));
}

// A tab, and the spaces before it, keep the line's direction even between two
// Hebrew words, so the words do not change places across it (L1).
TEST(Rtl, TabKeepsTheColumnsInOrder)
{
    EXPECT_EQ(drawn("Hi שלום\tעולם"), onScreen({"Hi ", "שלום", "\t", "עולם"}));
    EXPECT_EQ(drawn("Hi שלום  \tעולם"), onScreen({"Hi ", "שלום", "  \t", "עולם"}));
}

TEST(Rtl, DirectionMarksSetTheLinesDirection)
{
    EXPECT_EQ(drawn(kRlm + "FXAA."), ".FXAA" + kRlm);
    EXPECT_EQ(drawn(kLrm + "שלום."), kLrm + onScreen({"שלום", "."}));
}

// RTL-INV-1 for everything that is not a letter.
TEST(Rtl, TextWithoutHebrewIsUntouched)
{
    for (const std::string text : {"(a) [b] {c} <d>  1-2, 3.5% \"e\"... ", ")(", "...", "12:30",
                                   "Πατήστε [E] για «άνοιγμα».", "MSAA 4×"})
    {
        EXPECT_EQ(drawn(text), text);
        EXPECT_FALSE(rtl::textContainsRTL(text));
        EXPECT_FALSE(rtl::isRightToLeft(text));
    }
}

TEST(Rtl, FirstLetterSetsTheDirection)
{
    EXPECT_TRUE(rtl::isRightToLeft("[12] שלום Hi"));
    EXPECT_FALSE(rtl::isRightToLeft("[12] Hi שלום"));
    EXPECT_FALSE(rtl::isRightToLeft("12"));
    EXPECT_TRUE(rtl::isRightToLeft(kRlm + "Hi"));
}

// Whatever the shipped Hebrew table says: every Hebrew word is on screen
// turned round, every Latin word and number as typed, and nothing is lost.
TEST(Rtl, EveryShippedHebrewTextKeepsItsWords)
{
    std::ifstream in(std::filesystem::path(VESTIGE_LOCALIZATION_DIR) / "he.json");
    ASSERT_TRUE(in.good());
    const nlohmann::json table = nlohmann::json::parse(in);
    const auto isLatinOrDigit = [](uint32_t cp)
    {
        return (cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
    };

    std::size_t checked = 0;
    for (const auto& [key, value] : table.items())
    {
        if (!value.is_string() || !rtl::textContainsRTL(value.get<std::string>()))
        {
            continue;
        }
        ++checked;
        SCOPED_TRACE(key);
        const std::vector<uint32_t> logical = utf8::decode(value.get<std::string>());
        const std::vector<uint32_t> visual = rtl::toVisualOrder(logical);
        EXPECT_EQ(visual.size(), logical.size());
        for (std::size_t i = 0; i < logical.size();)
        {
            const bool hebrew = utf8::isHebrew(logical[i]);
            if (!hebrew && !isLatinOrDigit(logical[i]))
            {
                ++i;
                continue;
            }
            std::vector<uint32_t> word;
            while (i < logical.size()
                   && (hebrew ? utf8::isHebrew(logical[i]) : isLatinOrDigit(logical[i])))
            {
                word.push_back(logical[i++]);
            }
            if (hebrew)
            {
                std::reverse(word.begin(), word.end());
            }
            EXPECT_NE(std::search(visual.begin(), visual.end(), word.begin(), word.end()),
                      visual.end())
                << encoded(word);
        }
        if (utf8::isHebrew(logical.front()))
        {
            EXPECT_EQ(visual.back(), logical.front()) << "the first letter is not at the right";
        }
    }
    EXPECT_GT(checked, 0u);
}

// A shipped text with Hebrew in it is a Hebrew line. One that starts with a
// Latin word, such as a key's name, needs U+200F in front.
TEST(Rtl, EveryShippedHebrewTextReadsRightToLeft)
{
    std::ifstream in(std::filesystem::path(VESTIGE_LOCALIZATION_DIR) / "he.json");
    ASSERT_TRUE(in.good());
    const nlohmann::json table = nlohmann::json::parse(in);
    std::size_t checked = 0;
    for (const auto& [key, value] : table.items())
    {
        if (value.is_string() && rtl::textContainsRTL(value.get<std::string>()))
        {
            ++checked;
            EXPECT_TRUE(rtl::isRightToLeft(value.get<std::string>())) << key;
        }
    }
    EXPECT_GT(checked, 0u);
}

// A line of a wrapped paragraph reads the paragraph's way, not its own first
// letter's.
TEST(Rtl, WrappedLinesKeepTheParagraphsDirection)
{
    std::vector<std::string> hebrew = {"שלום עולם", "FXAA שלום", "12."};
    keepParagraphDirection(hebrew, "שלום עולם FXAA שלום 12.");
    EXPECT_EQ(hebrew, (std::vector<std::string>{"שלום עולם", kRlm + "FXAA שלום", kRlm + "12."}));
    EXPECT_EQ(drawn(hebrew[1]), onScreen({"שלום", " ", "FXAA"}) + kRlm);

    std::vector<std::string> latin = {"Moses said", "שלום to them", "12."};
    keepParagraphDirection(latin, "Moses said שלום to them 12.");
    EXPECT_EQ(latin, (std::vector<std::string>{"Moses said", kLrm + "שלום to them", "12."}));

    std::vector<std::string> plain = {"Moses said", "12."};
    keepParagraphDirection(plain, "Moses said 12.");
    EXPECT_EQ(plain, (std::vector<std::string>{"Moses said", "12."}));
}

// containsRTL detects Hebrew presence.
TEST(Rtl, ContainsRtlDetection)
{
    EXPECT_FALSE(rtl::containsRTL({72, 105}));      // "Hi"
    EXPECT_TRUE(rtl::containsRTL({72, 1513}));       // "H" + shin
    EXPECT_FALSE(rtl::containsRTL({}));              // empty
}

// In-place form matches the value-returning form.
TEST(Rtl, InPlaceMatchesValueForm)
{
    std::vector<uint32_t> cps = {72, 105, 32, 1513, 1500, 1493, 1501};
    const std::vector<uint32_t> expected = rtl::toVisualOrder(cps);
    rtl::toVisualOrderInPlace(cps);
    EXPECT_EQ(cps, expected);
}
