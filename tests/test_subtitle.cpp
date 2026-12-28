// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_subtitle.cpp
/// @brief Phase 10 accessibility coverage for the subtitle / closed-
///        caption queue and size presets.

#include <gtest/gtest.h>

#include "ui/subtitle.h"
#include "ui/text_wrap.h"
#include "subtitle_test_helpers.h"

using namespace Vestige;
using Vestige::Testing::makeLine;

// -- Size presets --

TEST(SubtitleSize, PresetFactorsMatchUiScaleLadder)
{
    // Intentionally the same 1.0 / 1.25 / 1.5 / 2.0 ratios as UI scale,
    // so a user who knows the UI ladder understands the subtitle ladder.
    EXPECT_FLOAT_EQ(subtitleScaleFactorOf(SubtitleSizePreset::Small),  1.00f);
    EXPECT_FLOAT_EQ(subtitleScaleFactorOf(SubtitleSizePreset::Medium), 1.25f);
    EXPECT_FLOAT_EQ(subtitleScaleFactorOf(SubtitleSizePreset::Large),  1.50f);
    EXPECT_FLOAT_EQ(subtitleScaleFactorOf(SubtitleSizePreset::XL),     2.00f);
}

// The lines past the limit are not shown, so they must not be worked out: a
// caption is wrapped every frame.
TEST(TextWrap, StopsOnceThereAreMoreLinesThanAllowed_1618)
{
    int asked = 0;
    const auto fits = [&asked](const std::string& line)
    {
        ++asked;
        return line.size() <= 40;
    };
    const auto lines = wrapText(std::string(4000, 'x'), fits, 2);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], std::string(40, 'x'));
    EXPECT_LT(asked, 200) << "it went on past the last line shown";

    asked = 0;
    std::string words;
    for (int i = 0; i < 2000; ++i)
    {
        words += "word ";
    }
    EXPECT_EQ(wrapText(words, fits, 2).size(), 2u);
    EXPECT_LT(asked, 200);
}

// -- Empty queue baseline --

// While captions are off none is waiting for room, so all of them run out.
TEST(SubtitleQueue, HeldBackCaptionsRunOutWhileCaptionsAreOff_1441)
{
    SubtitleQueue q;
    q.enqueue(makeLine("older", 1.0f));
    q.enqueue(makeLine("newer", 1.0f));
    q.showOnlyNewest(1);
    q.setEnabled(false);
    q.tick(2.0f);
    q.setEnabled(true);
    EXPECT_TRUE(q.empty());
}

// Back for half a second, it would be a flash nobody can read.
TEST(SubtitleQueue, AHeldBackCaptionWithTooLittleTimeLeftIsDropped_1441)
{
    SubtitleQueue q;
    q.enqueue(makeLine("older", 3.0f));
    q.tick(2.5f);
    ASSERT_EQ(q.size(), 1u);
    q.enqueue(makeLine("newer", 3.0f));
    q.showOnlyNewest(1);
    q.tick(0.1f);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "newer");
}

// One drawing said there was no room and none came after, as when the editor
// goes to Edit mode: the caption does not wait for ever either.
TEST(SubtitleQueue, ACaptionHeldBackTooLongIsDropped_1441)
{
    SubtitleQueue q;
    q.enqueue(makeLine("older", 60.0f));
    q.enqueue(makeLine("newer", 60.0f));
    q.showOnlyNewest(1);
    q.tick(SubtitleQueue::MAX_WAIT_SECONDS - 0.5f);
    ASSERT_EQ(q.size(), 2u);
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].remainingSeconds, 60.0f);
    q.tick(1.0f);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "newer");
}

TEST(SubtitleQueue, DefaultsAreEmptyAndMedium)
{
    SubtitleQueue q;
    EXPECT_TRUE(q.empty());
    EXPECT_EQ(q.size(), 0u);
    EXPECT_EQ(q.maxConcurrent(), SubtitleQueue::DEFAULT_MAX_CONCURRENT);
    EXPECT_EQ(q.sizePreset(), SubtitleSizePreset::Medium);
}

TEST(SubtitleQueue, TickingEmptyQueueIsSafe)
{
    SubtitleQueue q;
    q.tick(1.0f);
    q.tick(100.0f);
    EXPECT_TRUE(q.empty());
}

// -- Enqueue + tick --

TEST(SubtitleQueue, EnqueueMakesLineActiveForItsDuration)
{
    SubtitleQueue q;
    q.enqueue(makeLine("The curtain billows.", 2.0f, SubtitleCategory::Narrator));

    ASSERT_EQ(q.size(), 1u);
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].remainingSeconds, 2.0f);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "The curtain billows.");
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.category, SubtitleCategory::Narrator);
}

TEST(SubtitleQueue, TickCountsDownRemainingTime)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A", 2.0f));
    q.tick(0.5f);
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].remainingSeconds, 1.5f);
    q.tick(1.0f);
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].remainingSeconds, 0.5f);
}

TEST(SubtitleQueue, TickExpiresEntryWhenTimeReachesZero)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A", 1.0f));
    q.tick(1.0f);
    EXPECT_TRUE(q.empty());
}

TEST(SubtitleQueue, TickExpiresEntryWhenTimeOvershoots)
{
    // A long frame (e.g. a hitch) should still drop the entry
    // cleanly, not leave it at negative remaining-time.
    SubtitleQueue q;
    q.enqueue(makeLine("A", 1.0f));
    q.tick(5.0f);
    EXPECT_TRUE(q.empty());
}

TEST(SubtitleQueue, OnlyExpiredEntriesAreDropped)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A", 1.0f));
    q.enqueue(makeLine("B", 5.0f));
    q.tick(1.0f);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "B");
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].remainingSeconds, 4.0f);
}

TEST(SubtitleQueue, ActiveOrderIsEnqueueOrder)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A"));
    q.enqueue(makeLine("B"));
    q.enqueue(makeLine("C"));
    ASSERT_EQ(q.size(), 3u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "A");
    EXPECT_EQ(q.activeSubtitles()[1].subtitle.text, "B");
    EXPECT_EQ(q.activeSubtitles()[2].subtitle.text, "C");
}

// -- Concurrent cap + eviction --

TEST(SubtitleQueue, CapOfThreeEvictsOldestOnOverflow)
{
    SubtitleQueue q;
    // Default cap is 3.
    q.enqueue(makeLine("A"));
    q.enqueue(makeLine("B"));
    q.enqueue(makeLine("C"));
    q.enqueue(makeLine("D"));  // Evicts "A".

    ASSERT_EQ(q.size(), 3u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "B");
    EXPECT_EQ(q.activeSubtitles()[1].subtitle.text, "C");
    EXPECT_EQ(q.activeSubtitles()[2].subtitle.text, "D");
}

TEST(SubtitleQueue, LoweringMaxConcurrentEvictsOldestImmediately)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A"));
    q.enqueue(makeLine("B"));
    q.enqueue(makeLine("C"));

    q.setMaxConcurrent(1);

    ASSERT_EQ(q.size(), 1u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "C");
    EXPECT_EQ(q.maxConcurrent(), 1);
}

TEST(SubtitleQueue, RaisingMaxConcurrentDoesNotAffectActiveList)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A"));
    q.enqueue(makeLine("B"));

    q.setMaxConcurrent(10);
    EXPECT_EQ(q.size(), 2u);
    EXPECT_EQ(q.maxConcurrent(), 10);
}

// -- Clear --

TEST(SubtitleQueue, ClearEmptiesEverything)
{
    SubtitleQueue q;
    q.enqueue(makeLine("A"));
    q.enqueue(makeLine("B"));
    q.clear();
    EXPECT_TRUE(q.empty());
}

// -- Size preset state --

TEST(SubtitleQueue, SetSizePresetIsStored)
{
    SubtitleQueue q;
    q.setSizePreset(SubtitleSizePreset::XL);
    EXPECT_EQ(q.sizePreset(), SubtitleSizePreset::XL);
    // No effect on the active list.
    EXPECT_TRUE(q.empty());
}

// -- Category + spatial metadata round-trip --

TEST(SubtitleQueue, SoundCueWithDirectionPreservesMetadata)
{
    SubtitleQueue q;
    Subtitle cue;
    cue.text = "[rustling leaves]";
    cue.category = SubtitleCategory::SoundCue;
    cue.directionDegrees = 90.0f;  // To the right.
    cue.durationSeconds = 2.0f;
    q.enqueue(cue);

    ASSERT_EQ(q.size(), 1u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.category, SubtitleCategory::SoundCue);
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].subtitle.directionDegrees, 90.0f);
}

TEST(SubtitleQueue, DialogueSpeakerPrefixPreserved)
{
    SubtitleQueue q;
    q.enqueue(makeLine("Come forth.", 3.0f, SubtitleCategory::Dialogue, "Moses"));
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.speaker, "Moses");
}

// -- Robustness --

TEST(SubtitleQueue, NegativeDurationIsClampedToZero)
{
    // A caption authored with a nonsensical negative duration should
    // disappear on the first tick, not show forever.
    SubtitleQueue q;
    q.enqueue(makeLine("bogus", -5.0f));
    ASSERT_EQ(q.size(), 1u);
    EXPECT_FLOAT_EQ(q.activeSubtitles()[0].remainingSeconds, 0.0f);
    q.tick(0.016f);
    EXPECT_TRUE(q.empty());
}

// =============================================================================
// Phase 10.9 Slice 2 P1 — wrapSubtitleText: 40-char soft-wrap + 2-line cap
// =============================================================================
//
// docs/phases/phase_10_7_design.md §4.2: "Line budget: soft-wrap at 40 characters; hard
// max 2 lines per entry." Captions that exceed this quietly overflowed the
// plate in shipping code; these tests pin the word-boundary packing and
// the ellipsis-truncate behaviour.

TEST(SubtitleWrap, EmptyInputReturnsEmpty_P1)
{
    auto lines = wrapSubtitleText("");
    EXPECT_TRUE(lines.empty());
}

TEST(SubtitleWrap, ShortTextReturnsSingleLine_P1)
{
    // 22 chars, well under the 40-char soft wrap.
    auto lines = wrapSubtitleText("Draw near the mountain.");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0], "Draw near the mountain.");
}

TEST(SubtitleWrap, ExactBoundaryFitsOnOneLine_P1)
{
    // Build an input that is exactly 40 chars (including spaces).
    const std::string exact40 = "Moses climbed Sinai under thunder clouds"; // 40 chars
    ASSERT_EQ(exact40.size(), 40u);
    auto lines = wrapSubtitleText(exact40);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0], exact40);
}

TEST(SubtitleWrap, WrapsOnWordBoundary_P1)
{
    // Greedy word packing: first line fills up under 40 chars, next
    // word would push past, so new line starts. Result: NO split
    // mid-word.
    // 45 chars total, should split after "clouds".
    const std::string text =
        "Moses climbed Sinai under thunder clouds now";
    auto lines = wrapSubtitleText(text);
    ASSERT_EQ(lines.size(), 2u);
    // Line 1 is the 40-char block above ("Moses...clouds").
    EXPECT_EQ(lines[0], "Moses climbed Sinai under thunder clouds");
    EXPECT_EQ(lines[1], "now");
}

TEST(SubtitleWrap, HardBreaksOverlongToken_P1)
{
    // A single token > 40 chars must hard-break at the limit, not
    // overflow the plate. Token is 55 chars.
    const std::string longWord(55, 'X');
    auto lines = wrapSubtitleText(longWord);
    ASSERT_GE(lines.size(), 2u);
    EXPECT_LE(lines[0].size(), 40u);
    // First line is exactly 40 X's; remainder spills.
    EXPECT_EQ(lines[0], std::string(40, 'X'));
}

namespace
{
/// True when `s` has no truncated or stray UTF-8 sequence.
bool isWholeUtf8(const std::string& s)
{
    std::size_t i = 0;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t len = 1;
        if (c >= 0xF0) len = 4;
        else if (c >= 0xE0) len = 3;
        else if (c >= 0xC0) len = 2;
        else if (c >= 0x80) return false;
        if (i + len > s.size()) return false;
        for (std::size_t k = 1; k < len; ++k)
        {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += len;
    }
    return true;
}

/// @a letter written @a count times.
std::string repeated(const std::string& letter, int count)
{
    std::string out;
    for (int i = 0; i < count; ++i)
    {
        out += letter;
    }
    return out;
}
}  // namespace

TEST(SubtitleWrap, HardBreakNeverSplitsAMultiByteLetter)
{
    // 39 ASCII letters then Greek letters (two bytes each): a cut at byte
    // 40 would land inside the first Greek letter.
    const std::string text = std::string(39, 'a') + "\xCE\xB1\xCE\xB2\xCE\xB3";
    auto lines = wrapSubtitleText(text);
    ASSERT_GE(lines.size(), 2u);
    for (const auto& line : lines)
    {
        EXPECT_TRUE(isWholeUtf8(line)) << line;
    }
}

TEST(SubtitleWrap, EllipsisTruncationNeverSplitsAMultiByteLetter)
{
    // Three full lines of two-byte letters force the last kept line to be
    // truncated with an ellipsis: 39 letters, then the ellipsis in the 40th
    // place.
    const std::string word = repeated("\xCE\xB1", 40);
    const auto lines = wrapSubtitleText(word + " " + word + " " + word);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], word);
    EXPECT_EQ(lines[1], repeated("\xCE\xB1", 39) + "\xE2\x80\xA6");
}

// The 40-letter limit is about what a reader sees, so a caption in a script
// whose letters take two bytes gets the same line length as an English one.
TEST(SubtitleWrap, LineLimitCountsLettersNotBytes)
{
    const std::string greek40 = repeated("\xCE\xB1", 19) + " " + repeated("\xCE\xB2", 20);
    EXPECT_EQ(wrapSubtitleText(greek40), std::vector<std::string>{greek40});

    const auto split = wrapSubtitleText(greek40 + "\xCE\xB2");  // 41 letters
    ASSERT_EQ(split.size(), 2u);
    EXPECT_EQ(split[0], repeated("\xCE\xB1", 19));
}

// Hebrew points and accents written as separate characters sit on the letter
// before them: they add nothing to the count, and no cut parts them from it.
TEST(SubtitleWrap, MarksStayOnTheirLetterAndAreNotCounted)
{
    const std::string beth = "\xD7\x91\xD6\xBC\xD6\xB0";          // beth, dagesh, sheva
    const std::string alphaAcute = "\xCE\xB1\xCC\x93\xCC\x81";    // alpha, breathing, acute
    for (const std::string& letter : {beth, alphaAcute})
    {
        SCOPED_TRACE(letter);
        const std::string full = repeated(letter, 40);
        EXPECT_EQ(wrapSubtitleText(full), std::vector<std::string>{full});

        const auto broken = wrapSubtitleText(repeated(letter, 45));
        ASSERT_EQ(broken.size(), 2u);
        EXPECT_EQ(broken[0], full) << "the hard break parted a letter from its marks";
        EXPECT_EQ(broken[1], repeated(letter, 5));

        const auto trimmed = wrapSubtitleText(full + " " + full + " " + full);
        ASSERT_EQ(trimmed.size(), 2u);
        EXPECT_EQ(trimmed[1], repeated(letter, 39) + "\xE2\x80\xA6")
            << "the ellipsis cut parted a letter from its marks";
    }
}

// Broken UTF-8 in a caption file must not hang or lose the text around it.
TEST(SubtitleWrap, InvalidBytesCountAsOneLetterEach)
{
    const std::string stray = std::string(39, 'a') + "\x80\x80";
    const auto lines = wrapSubtitleText(stray);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0] + lines[1], stray);
}

TEST(SubtitleWrap, ClampsToMaxLinesWithEllipsis_P1)
{
    // A 3-line input must truncate to 2 lines and end in "…".
    // Build three ~35-char chunks joined by spaces so each fills a
    // line cleanly.
    const std::string line1(35, 'a');
    const std::string line2(35, 'b');
    const std::string line3(35, 'c');
    const std::string text = line1 + " " + line2 + " " + line3;
    auto lines = wrapSubtitleText(text);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], line1);
    // Second line must carry the ellipsis marker. Greedy packing +
    // truncation is implementation-defined beyond that, but the user
    // MUST see the "…" so they know content was cut.
    const std::string ellipsis = "\xE2\x80\xA6"; // U+2026
    EXPECT_NE(lines[1].find(ellipsis), std::string::npos)
        << "Truncated caption must suffix with U+2026 so the user "
           "knows content was trimmed, not silently dropped.";
}

TEST(SubtitleWrap, CustomMaxLinesOneEllipsizesOverflow_P1)
{
    // maxLines=1 reduces even a two-line natural wrap to one line.
    const std::string text =
        "One two three four five six seven eight nine ten eleven";
    auto lines = wrapSubtitleText(text, SUBTITLE_SOFT_WRAP_CHARS, 1u);
    ASSERT_EQ(lines.size(), 1u);
    const std::string ellipsis = "\xE2\x80\xA6";
    EXPECT_NE(lines[0].find(ellipsis), std::string::npos);
}

TEST(SubtitleWrap, SingleWordUnderLimitIsPreserved_P1)
{
    auto lines = wrapSubtitleText("Hallelujah");
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0], "Hallelujah");
}

// =============================================================================
// Phase 10.9 Slice 2 P5 — subtitles-enabled consumer read path
// =============================================================================
//
// SubtitleQueueApplySink::setSubtitlesEnabled stored a flag that nothing
// read: the queue kept draining, the UI kept rendering. Users toggling
// "Subtitles: off" in the settings menu saw captions continue to appear
// on screen. These tests pin the fix — a `setEnabled(false)` on the
// queue hides every consumer view (activeSubtitles/size/empty) while
// the internal tick/enqueue machinery stays intact.

TEST(SubtitleQueue, DefaultIsEnabled_P5)
{
    SubtitleQueue q;
    EXPECT_TRUE(q.isEnabled());
}

TEST(SubtitleQueue, SetEnabledFalseHidesActiveSubtitles_P5)
{
    SubtitleQueue q;
    q.enqueue(makeLine("visible-when-on", 5.0f));
    ASSERT_EQ(q.activeSubtitles().size(), 1u);

    q.setEnabled(false);
    EXPECT_TRUE(q.activeSubtitles().empty())
        << "Disabled queue must not expose captions to the renderer.";
}

TEST(SubtitleQueue, SetEnabledFalseMakesSizeReportZero_P5)
{
    SubtitleQueue q;
    q.enqueue(makeLine("a", 5.0f));
    q.enqueue(makeLine("b", 5.0f));
    q.setEnabled(false);
    EXPECT_EQ(q.size(), 0u);
    EXPECT_TRUE(q.empty());
}

TEST(SubtitleQueue, ReEnablingRestoresUnexpiredCaptions_P5)
{
    SubtitleQueue q;
    q.enqueue(makeLine("still-valid", 10.0f));
    q.setEnabled(false);
    q.tick(1.0f);               // time advances while disabled
    q.setEnabled(true);
    ASSERT_EQ(q.activeSubtitles().size(), 1u);
    EXPECT_NEAR(q.activeSubtitles()[0].remainingSeconds, 9.0f, 1e-3f)
        << "Caption remaining-time must keep counting down while disabled "
           "so the user doesn't see stale captions on re-enable.";
}

TEST(SubtitleQueue, TickExpiresCaptionsWhileDisabled_P5)
{
    SubtitleQueue q;
    q.enqueue(makeLine("short", 0.5f));
    q.setEnabled(false);
    q.tick(1.0f);   // long enough to expire
    q.setEnabled(true);
    EXPECT_TRUE(q.empty())
        << "Caption that expired during the disabled window must stay "
           "expired after re-enable.";
}

TEST(SubtitleQueue, EnqueueWhileDisabledStillCapsAtMaxConcurrent_P5)
{
    // Disabled-visibility doesn't suspend the internal eviction rules.
    // Enqueueing four while disabled still leaves three on the queue
    // (DEFAULT_MAX_CONCURRENT); re-enable and the user sees the three
    // newest.
    SubtitleQueue q;
    q.setEnabled(false);
    q.enqueue(makeLine("a", 10.0f));
    q.enqueue(makeLine("b", 10.0f));
    q.enqueue(makeLine("c", 10.0f));
    q.enqueue(makeLine("d", 10.0f));
    q.setEnabled(true);
    ASSERT_EQ(q.activeSubtitles().size(), 3u);
    EXPECT_EQ(q.activeSubtitles()[0].subtitle.text, "b");
    EXPECT_EQ(q.activeSubtitles()[2].subtitle.text, "d");
}
