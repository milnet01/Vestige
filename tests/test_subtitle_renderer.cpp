// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_subtitle_renderer.cpp
/// @brief Phase 10.7 slice B2 — pure-function layout coverage for
///        the subtitle HUD pass. No GL state touched.

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include "ui/subtitle.h"
#include "ui/subtitle_renderer.h"
#include "ui/ui_theme.h"
#include "utils/utf8.h"
#include "subtitle_test_helpers.h"
#include "localization_test_helpers.h"

using namespace Vestige;
using Vestige::Testing::makeLine;

namespace
{

// Deterministic measurer used throughout: every character is 10 px wide
// at scale = 1 (font atlas pixel size). Production passes
// TextRenderer::measureTextWidth; tests use this stub so layout math is
// verifiable without a GL context.
auto fixedWidth = [](const std::string& s) -> float
{
    return static_cast<float>(s.size()) * 10.0f;
};

}

// -- styleFor --

TEST(SubtitleRenderer, DialogueStyleUsesYellowSpeakerWhiteBody)
{
    const SubtitleStyle s = styleFor(SubtitleCategory::Dialogue);
    EXPECT_FLOAT_EQ(s.textColor.r,    1.0f);
    EXPECT_FLOAT_EQ(s.textColor.g,    1.0f);
    EXPECT_FLOAT_EQ(s.textColor.b,    1.0f);
    EXPECT_GT(s.speakerColor.r,       0.9f);
    EXPECT_GT(s.speakerColor.g,       0.8f);
    EXPECT_LT(s.speakerColor.b,       0.5f);
}

// Slice 18 Ts3: dropped `NarratorStyleDefaultsToWarmAmber` — the
// warm-amber default is canonical at
// `test_subtitle_narrator_style.cpp::ColourPathUsesWarmAmberNotItalic_P6`
// (same assertions plus the italic-false pin).

TEST(SubtitleRenderer, SoundCueStyleIsCyanGrey)
{
    const SubtitleStyle s = styleFor(SubtitleCategory::SoundCue);
    EXPECT_LT(s.textColor.r,          s.textColor.b);
    EXPECT_GT(s.textColor.b,          0.8f);
}

// 3D_E-1060 (C-038): at 50 % the plate blended to mid-grey over a white scene
// (white text about 4.0:1, amber narrator text about 1.57:1, below the 4.5:1
// the spec asks for). At 85 % or more every category clears 4.5:1 over white.
TEST(SubtitleRenderer, PlateIsDarkEnoughForReadableCaptionsOverWhite)
{
    for (SubtitleCategory category : {SubtitleCategory::Dialogue, SubtitleCategory::Narrator,
                                      SubtitleCategory::SoundCue})
    {
        const SubtitleStyle s = styleFor(category);
        EXPECT_FLOAT_EQ(s.plateColor.r, 0.0f);
        EXPECT_FLOAT_EQ(s.plateColor.g, 0.0f);
        EXPECT_FLOAT_EQ(s.plateColor.b, 0.0f);
        EXPECT_GE(s.plateColor.a, 0.85f);

        // WCAG contrast of the text over a plate blended onto a white scene.
        auto lin = [](float c) { return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
        auto lum = [&](float r, float g, float b) { return 0.2126f * lin(r) + 0.7152f * lin(g) + 0.0722f * lin(b); };
        const float bg = 1.0f - s.plateColor.a;  // white scene under a black plate
        const float textL = lum(s.textColor.r, s.textColor.g, s.textColor.b);
        const float bgL = lum(bg, bg, bg);
        EXPECT_GE((textL + 0.05f) / (bgL + 0.05f), 4.5f) << static_cast<int>(category);
    }
}

// Every caption a player can see, over the brightest and the darkest scene:
// 4.5:1 (WCAG 1.4.3) normally, 7:1 (WCAG 1.4.6) in high-contrast mode.
TEST(SubtitleRendererLayout, EveryCaptionStyleIsReadableOverAnyScene)
{
    for (const bool highContrast : {false, true})
    {
        for (const SubtitleNarratorStyle narrator :
             {SubtitleNarratorStyle::Italic, SubtitleNarratorStyle::Colour})
        {
            SubtitleQueue queue;
            queue.setNarratorStyle(narrator);
            queue.enqueue(makeLine("Who goes there?", 3.0f, SubtitleCategory::Dialogue, "Joshua"));
            queue.enqueue(makeLine("The heavens declare.", 3.0f, SubtitleCategory::Narrator));
            queue.enqueue(makeLine("wind howls", 3.0f, SubtitleCategory::SoundCue));
            SubtitleLayoutParams params;
            params.highContrast = highContrast;
            const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
            ASSERT_EQ(lines.size(), 3u);

            for (const SubtitleLineLayout& line : lines)
            {
                for (const float scene : {0.0f, 1.0f})
                {
                    const glm::vec3 plate =
                        ui_contrast::compositeOver(line.plateColor, glm::vec3(scene));
                    EXPECT_GE(ui_contrast::contrastRatio(line.textColor, plate),
                              highContrast ? 7.0f : 4.5f)
                        << "category " << static_cast<int>(line.category)
                        << ", narrator style " << static_cast<int>(narrator)
                        << ", scene brightness " << scene
                        << ", high contrast " << highContrast;
                }
            }
        }
    }
}

// The amber is written out in the caption style table, so this keeps it the
// theme's accent in both modes.
TEST(SubtitleRenderer, AmberNarratorTextIsTheThemesAccent)
{
    const UITheme theme = UITheme::defaultTheme();
    const auto amber = [](bool highContrast)
    {
        return styleFor(SubtitleCategory::Narrator, SubtitleNarratorStyle::Colour, highContrast)
            .textColor;
    };
    EXPECT_EQ(amber(false), glm::vec3(theme.accent));
    EXPECT_EQ(amber(true), glm::vec3(theme.withHighContrast().accent));
}

// A player picks XL to be able to read, so in a narrow window the text keeps its
// size and takes more rows: every word shows, and nothing runs off the screen.
TEST(SubtitleRendererLayout, XlCaptionsKeepEveryWordOnScreenInANarrowWindow)
{
    // The interface font's average letter: about 0.45 of the type size.
    const auto measure = [](const std::string& s)
    {
        return static_cast<float>(utf8::letterCount(s)) * 21.6f;
    };
    // Each fits the two rows of 40 letters the reading limit allows.
    const std::string texts[] = {
        "And Moses went up into the mount, and a cloud covered the mountain for six days",
        "Και ανέβη ο Μωυσής στο όρος, και η νεφέλη σκέπασε το βουνό για έξι ημέρες",
        "ויעל משה אל ההר ויכס הענן את ההר וישכן כבוד יהוה על הר סיני ששת ימים רצופים",
    };
    struct Window { int width; int height; };
    for (const Window window : {Window{1280, 1024}, Window{800, 600}})
    {
        for (const std::string& text : texts)
        {
            SCOPED_TRACE(std::to_string(window.width) + " wide: " + text);
            ASSERT_LE(wrapSubtitleText(text, SUBTITLE_SOFT_WRAP_CHARS, 99).size(),
                      SUBTITLE_MAX_LINES);
            SubtitleQueue queue;
            queue.setSizePreset(SubtitleSizePreset::XL);
            queue.enqueue(makeLine(text, 3.0f, SubtitleCategory::Narrator));
            SubtitleLayoutParams params;
            params.screenWidth  = window.width;
            params.screenHeight = window.height;
            const auto lines = computeSubtitleLayout(queue, params, measure);
            ASSERT_EQ(lines.size(), 1u);
            const SubtitleLineLayout& line = lines[0];

            const float margin = params.sideMarginFrac * static_cast<float>(window.width);
            EXPECT_GE(line.platePos.x, margin - 0.01f);
            EXPECT_LE(line.platePos.x + line.plateSize.x,
                      static_cast<float>(window.width) - margin + 0.01f);
            EXPECT_GE(line.platePos.y, 0.0f);

            // XL: twice 46 px at 1080 lines, not shrunk to fit.
            EXPECT_NEAR(line.textScale * static_cast<float>(params.fontPixelSize),
                        92.0f * static_cast<float>(window.height) / 1080.0f, 0.01f);

            std::string shown;
            for (const std::string& row : line.wrappedLines)
            {
                EXPECT_LE(utf8::letterCount(row), SUBTITLE_SOFT_WRAP_CHARS);
                shown += (shown.empty() ? "" : " ") + row;
            }
            EXPECT_EQ(shown, text) << "a word was lost";
        }
    }
}

// Three XL captions are taller than a small window. The newest that fit show,
// and the others get their whole time if room comes soon enough.
TEST(SubtitleRendererLayout, CaptionsWithNoRoomWaitForIt_1441)
{
    const auto measure = [](const std::string& s)
    {
        return static_cast<float>(utf8::letterCount(s)) * 21.6f;
    };
    const std::string texts[] = {
        "And Moses went up into the mount, and a cloud covered the mountain for six days",
        "Και ανέβη ο Μωυσής στο όρος, και η νεφέλη σκέπασε το βουνό για έξι ημέρες",
        "ויעל משה אל ההר ויכס הענן את ההר וישכן כבוד יהוה על הר סיני ששת ימים רצופים",
    };
    struct Window { int width; int height; };
    for (const Window window : {Window{1280, 1024}, Window{800, 600}})
    {
        SCOPED_TRACE(window.width);
        SubtitleQueue queue;
        queue.setSizePreset(SubtitleSizePreset::XL);
        for (const std::string& text : texts)
        {
            queue.enqueue(makeLine(text, 2.0f, SubtitleCategory::Narrator));
        }
        SubtitleLayoutParams params;
        params.screenWidth  = window.width;
        params.screenHeight = window.height;
        params.fontTextHeightPx = 58.0f;

        constexpr float kFrame = 0.125f;
        std::map<std::string, float> secondsShown;
        for (int frame = 0; frame < 200 && !queue.empty(); ++frame)
        {
            const auto lines = computeSubtitleLayout(queue, params, measure);
            ASSERT_FALSE(lines.empty());
            EXPECT_EQ(lines.back().fullText, queue.activeSubtitles().back().subtitle.text)
                << "the newest must show";
            for (const SubtitleLineLayout& line : lines)
            {
                EXPECT_GE(line.platePos.y, 0.0f) << line.fullText;
                secondsShown[line.fullText] += kFrame;
            }
            if (frame == 0)
            {
                EXPECT_LT(lines.size(), 3u) << "this window has room for all three";
            }
            queue.showOnlyNewest(lines.size());
            queue.tick(kFrame);
        }
        EXPECT_TRUE(queue.empty());
        for (const std::string& text : texts)
        {
            EXPECT_FLOAT_EQ(secondsShown[text], 2.0f) << text;
        }
    }
}

// -- computeSubtitleLayout --

TEST(SubtitleRendererLayout, EmptyQueueProducesEmptyLayout)
{
    SubtitleQueue queue;
    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    EXPECT_TRUE(lines.empty());
}

TEST(SubtitleRendererLayout, SingleDialogueLineComposesSpeakerPrefix)
{
    TestLocalization::EnglishStrings english;  // the pattern comes from en.json
    ASSERT_TRUE(english.loaded());
    SubtitleQueue queue;
    queue.enqueue(makeLine("Draw near the mountain.", 3.0f,
                           SubtitleCategory::Dialogue, "Moses"));
    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].fullText, "Moses: Draw near the mountain.");
    EXPECT_EQ(lines[0].category, SubtitleCategory::Dialogue);
}

TEST(SubtitleRendererLayout, SoundCueWrapsTextInBrackets)
{
    TestLocalization::EnglishStrings english;
    ASSERT_TRUE(english.loaded());
    SubtitleQueue queue;
    queue.enqueue(makeLine("wind howls", 3.0f, SubtitleCategory::SoundCue));
    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].fullText, "[wind howls]");
}

TEST(SubtitleRendererLayout, NarratorHasNoSpeakerPrefix)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("The heavens declare.", 3.0f,
                           SubtitleCategory::Narrator));
    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].fullText, "The heavens declare.");
}

TEST(SubtitleRendererLayout, BasePixelScalesLinearlyWithViewportHeight)
{
    // At 1080p, Medium preset (1.25×), font pixel size 48:
    //   basePx = 46 × (1080 / 1080) × 1.25 = 57.5
    //   textScale = 57.5 / 48 ≈ 1.1979
    SubtitleQueue queue;
    queue.setSizePreset(SubtitleSizePreset::Medium);
    queue.enqueue(makeLine("test", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params1080;
    params1080.screenWidth   = 1920;
    params1080.screenHeight  = 1080;
    params1080.fontPixelSize = 48;
    const auto lines1080 = computeSubtitleLayout(queue, params1080, fixedWidth);
    ASSERT_EQ(lines1080.size(), 1u);
    EXPECT_NEAR(lines1080[0].textScale, 57.5f / 48.0f, 1e-4f);

    // At 2160p (4K), same preset: basePx doubles → textScale doubles.
    SubtitleLayoutParams params2160 = params1080;
    params2160.screenWidth   = 3840;
    params2160.screenHeight  = 2160;
    const auto lines2160 = computeSubtitleLayout(queue, params2160, fixedWidth);
    ASSERT_EQ(lines2160.size(), 1u);
    EXPECT_NEAR(lines2160[0].textScale, 2.0f * lines1080[0].textScale, 1e-4f);
}

TEST(SubtitleRendererLayout, SizePresetMultiplesBasePx)
{
    // Small (1.0×) vs XL (2.0×) at the same resolution should produce
    // exactly a 2× text scale ratio.
    SubtitleLayoutParams params;
    params.screenWidth   = 1920;
    params.screenHeight  = 1080;
    params.fontPixelSize = 48;

    SubtitleQueue small;
    small.setSizePreset(SubtitleSizePreset::Small);
    small.enqueue(makeLine("x", 1.0f, SubtitleCategory::Narrator));
    const auto smallLines = computeSubtitleLayout(small, params, fixedWidth);

    SubtitleQueue xl;
    xl.setSizePreset(SubtitleSizePreset::XL);
    xl.enqueue(makeLine("x", 1.0f, SubtitleCategory::Narrator));
    const auto xlLines = computeSubtitleLayout(xl, params, fixedWidth);

    ASSERT_EQ(smallLines.size(), 1u);
    ASSERT_EQ(xlLines.size(),    1u);
    EXPECT_NEAR(xlLines[0].textScale / smallLines[0].textScale, 2.0f, 1e-4f);
}

TEST(SubtitleRendererLayout, PlateWidthEqualsTextWidthPlusPadding)
{
    SubtitleQueue queue;
    queue.setSizePreset(SubtitleSizePreset::Medium);
    queue.enqueue(makeLine("abcde", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.screenWidth   = 1920;
    params.screenHeight  = 1080;
    params.fontPixelSize = 48;
    params.platePaddingX = 8.0f;

    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    // 5 chars × 10 px × textScale + 16 px padding
    const float textScale = lines[0].textScale;
    EXPECT_NEAR(lines[0].plateSize.x,
                5.0f * 10.0f * textScale + 16.0f, 1e-3f);
}

TEST(SubtitleRendererLayout, PlateIsHorizontallyCentered)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("centered", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.screenWidth   = 1920;
    params.screenHeight  = 1080;
    params.fontPixelSize = 48;

    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    const float leftMargin  = lines[0].platePos.x;
    const float rightMargin = static_cast<float>(params.screenWidth)
                              - (lines[0].platePos.x + lines[0].plateSize.x);
    EXPECT_NEAR(leftMargin, rightMargin, 1e-3f);
}

TEST(SubtitleRendererLayout, NewestCaptionIsAtBottom)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("oldest",  3.0f, SubtitleCategory::Narrator));
    queue.enqueue(makeLine("middle",  3.0f, SubtitleCategory::Narrator));
    queue.enqueue(makeLine("newest",  3.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 3u);

    // activeSubtitles() order matches enqueue order. Layout stacks
    // newest-at-bottom, so the *last* line in the output should have
    // the largest Y (furthest from top / closest to bottom).
    EXPECT_LT(lines[0].platePos.y, lines[1].platePos.y);
    EXPECT_LT(lines[1].platePos.y, lines[2].platePos.y);

    // All three plates share the same size (same text length, same
    // preset), so the vertical gap between each should be constant.
    const float gap01 = lines[1].platePos.y - lines[0].platePos.y;
    const float gap12 = lines[2].platePos.y - lines[1].platePos.y;
    EXPECT_NEAR(gap01, gap12, 1e-3f);
}

TEST(SubtitleRendererLayout, BottomMarginRespectsFraction)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("x", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.screenWidth     = 1920;
    params.screenHeight    = 1080;
    params.bottomMarginFrac= 0.12f;
    params.fontPixelSize   = 48;

    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    // Plate bottom edge (= platePos.y + plateSize.y) should sit at
    // screenHeight × (1 - bottomMarginFrac) = 1080 × 0.88 = 950.4.
    const float plateBottom = lines[0].platePos.y + lines[0].plateSize.y;
    EXPECT_NEAR(plateBottom,
                static_cast<float>(params.screenHeight) *
                (1.0f - params.bottomMarginFrac),
                1e-3f);
}

TEST(SubtitleRendererLayout, TextBaselineIsInsidePlate)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("x", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.platePaddingX = 8.0f;
    params.platePaddingY = 4.0f;

    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_NEAR(lines[0].textBaseline.x,
                lines[0].platePos.x + params.platePaddingX, 1e-3f);
    EXPECT_NEAR(lines[0].textBaseline.y,
                lines[0].platePos.y + params.platePaddingY, 1e-3f);
}

TEST(SubtitleRendererLayout, NullMeasureCallableProducesPaddingOnlyPlate)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("anything", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.platePaddingX = 8.0f;

    // Passing an empty std::function is treated as "width = 0".
    const auto lines = computeSubtitleLayout(
        queue, params, std::function<float(const std::string&)>{});
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_NEAR(lines[0].plateSize.x, 2.0f * params.platePaddingX, 1e-3f);
}

// =============================================================================
// Phase 10.9 Slice 2 P1 — multi-line plate sizing from wrapped text
// =============================================================================
//
// Captions that wrap to 2 lines must produce a plate that is:
//   - wide enough for the LONGEST rendered line (not the total length)
//   - tall enough for N rows × line-height + padding
// and must expose both lines in `wrappedLines` so the renderer can
// draw one `renderText2D` call per row.

TEST(SubtitleRendererLayout, ShortCaptionPopulatesSingleWrappedLine_P1)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("Draw near.", 1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    ASSERT_EQ(lines[0].wrappedLines.size(), 1u);
    EXPECT_EQ(lines[0].wrappedLines[0], "Draw near.");
}

TEST(SubtitleRendererLayout, LongCaptionWrapsToTwoLines_P1)
{
    // 45-char narrator caption ("Moses climbed Sinai under thunder clouds now")
    // wraps to {"Moses climbed Sinai under thunder clouds", "now"}.
    SubtitleQueue queue;
    queue.enqueue(makeLine(
        "Moses climbed Sinai under thunder clouds now",
        1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    ASSERT_EQ(lines[0].wrappedLines.size(), 2u);
    EXPECT_EQ(lines[0].wrappedLines[0],
              "Moses climbed Sinai under thunder clouds");
    EXPECT_EQ(lines[0].wrappedLines[1], "now");
}

TEST(SubtitleRendererLayout, PlateWidthUsesLongestWrappedLine_P1)
{
    // Wrapped output is {"40-char line", "3-char line"}. Plate width
    // must match the 40-char row, not the 43-char total of both.
    SubtitleQueue queue;
    queue.setSizePreset(SubtitleSizePreset::Medium);
    queue.enqueue(makeLine(
        "Moses climbed Sinai under thunder clouds now",
        1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.screenWidth   = 1920;
    params.screenHeight  = 1080;
    params.fontPixelSize = 48;
    params.platePaddingX = 8.0f;

    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    ASSERT_GE(lines[0].wrappedLines.size(), 2u);

    const float textScale   = lines[0].textScale;
    const float longestChars = 40.0f; // "Moses climbed Sinai under thunder clouds"
    const float expectedW   = longestChars * 10.0f * textScale
                              + 2.0f * params.platePaddingX;
    EXPECT_NEAR(lines[0].plateSize.x, expectedW, 1e-2f);
}

TEST(SubtitleRendererLayout, PlateHeightScalesWithLineCount_P1)
{
    SubtitleQueue queueOne;
    queueOne.enqueue(makeLine("short", 1.0f, SubtitleCategory::Narrator));

    SubtitleQueue queueTwo;
    queueTwo.enqueue(makeLine(
        "Moses climbed Sinai under thunder clouds now",
        1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    const auto oneLine = computeSubtitleLayout(queueOne, params, fixedWidth);
    const auto twoLine = computeSubtitleLayout(queueTwo, params, fixedWidth);
    ASSERT_EQ(oneLine.size(), 1u);
    ASSERT_EQ(twoLine.size(), 1u);
    ASSERT_EQ(oneLine[0].wrappedLines.size(), 1u);
    ASSERT_EQ(twoLine[0].wrappedLines.size(), 2u);

    // Two-line plate must be taller than the one-line plate by at
    // least one line-height increment.
    EXPECT_GT(twoLine[0].plateSize.y, oneLine[0].plateSize.y)
        << "Two-line plate height must exceed one-line plate height.";
}

TEST(SubtitleRendererLayout, TwoLinePlateBottomEdgeStillRespectsMargin_P1)
{
    // With multi-line plates, the bottom edge of the bottom-most row
    // must still sit at screenHeight × (1 - bottomMarginFrac) — i.e.
    // plates grow UPWARD as they get taller, not downward off-screen.
    SubtitleQueue queue;
    queue.enqueue(makeLine(
        "Moses climbed Sinai under thunder clouds now",
        1.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    params.screenWidth      = 1920;
    params.screenHeight     = 1080;
    params.bottomMarginFrac = 0.12f;

    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 1u);
    const float plateBottom = lines[0].platePos.y + lines[0].plateSize.y;
    EXPECT_NEAR(plateBottom,
                static_cast<float>(params.screenHeight) *
                (1.0f - params.bottomMarginFrac),
                1e-2f);
}

// 3D_E-0874: each plate was lifted by multiples of its OWN height, so a
// two-line newest caption reached up into the one-line caption above it.
TEST(SubtitleRendererLayout, TallNewestCaptionDoesNotOverlapTheOneAbove)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("short", 3.0f, SubtitleCategory::Narrator));
    queue.enqueue(makeLine(
        "Moses climbed Sinai under thunder clouds now",
        3.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
    ASSERT_EQ(lines.size(), 2u);
    ASSERT_EQ(lines[0].wrappedLines.size(), 1u);
    ASSERT_EQ(lines[1].wrappedLines.size(), 2u);

    const float olderBottom = lines[0].platePos.y + lines[0].plateSize.y;
    const float newerTop    = lines[1].platePos.y;
    EXPECT_NEAR(newerTop - olderBottom, params.lineSpacingPx, 1e-3f);

    // The text moves with its plate.
    EXPECT_NEAR(lines[0].textBaseline.y,
                lines[0].platePos.y + params.platePaddingY, 1e-3f);
}

// The interface font's letters, tails included, are about 1.21 times the type
// size tall. Rows as tall as the type size left the tails out of the plate.
TEST(SubtitleRendererLayout, ThePlateCoversTheTailsOfItsLastRow_1615)
{
    for (const SubtitleSizePreset preset : {SubtitleSizePreset::Small, SubtitleSizePreset::Medium,
                                            SubtitleSizePreset::Large, SubtitleSizePreset::XL})
    {
        SCOPED_TRACE(subtitleScaleFactorOf(preset));
        SubtitleQueue queue;
        queue.setSizePreset(preset);
        queue.enqueue(makeLine("Moses climbed Sinai under thunder clouds now", 3.0f,
                               SubtitleCategory::Narrator));
        SubtitleLayoutParams params;
        params.fontTextHeightPx = 58.0f;
        const auto lines = computeSubtitleLayout(queue, params, fixedWidth);
        ASSERT_EQ(lines.size(), 1u);
        const SubtitleLineLayout& line = lines[0];
        ASSERT_EQ(line.wrappedLines.size(), 2u);

        const float rowHeight = params.fontTextHeightPx * line.textScale;
        EXPECT_GE(line.lineStepPx, rowHeight) << "the rows overlap";
        EXPECT_NEAR(line.textBaseline.y + line.lineStepPx + rowHeight + params.platePaddingY,
                    line.platePos.y + line.plateSize.y, 0.01f);
    }
}

// Hebrew is read from the right edge, so that is where its rows stand; a row's
// own first letter changes nothing.
TEST(SubtitleRendererLayout, RowsStandAtTheEdgeTheirCaptionIsReadFrom)
{
    const auto measure = [](const std::string& s)
    {
        return static_cast<float>(utf8::letterCount(s)) * 10.0f;
    };
    const auto layoutOf = [&](const std::string& text)
    {
        SubtitleQueue queue;
        queue.enqueue(makeLine(text, 3.0f, SubtitleCategory::Narrator));
        return computeSubtitleLayout(queue, SubtitleLayoutParams{}, measure).at(0);
    };

    const SubtitleLineLayout hebrew =
        layoutOf("שלום עולם שלום עולם שלום עולם שלום עולם FXAA שלום");
    ASSERT_EQ(hebrew.wrappedLines.size(), 2u);
    ASSERT_EQ(hebrew.rowStartX.size(), 2u);
    const float right = hebrew.platePos.x + hebrew.plateSize.x - SubtitleLayoutParams{}.platePaddingX;
    for (std::size_t r = 0; r < 2; ++r)
    {
        EXPECT_NEAR(hebrew.rowStartX[r] + measure(hebrew.wrappedLines[r]) * hebrew.textScale,
                    right, 0.01f) << "row " << r;
    }
    EXPECT_GT(hebrew.rowStartX[1], hebrew.rowStartX[0]);

    const SubtitleLineLayout english =
        layoutOf("Moses climbed Sinai under thunder clouds שלום");
    ASSERT_EQ(english.rowStartX.size(), 2u);
    EXPECT_FLOAT_EQ(english.rowStartX[0], english.textBaseline.x);
    EXPECT_FLOAT_EQ(english.rowStartX[1], english.textBaseline.x);
}

// The second row starts with a Latin word, but its caption is Hebrew.
TEST(SubtitleRendererLayout, WrappedHebrewCaptionReadsRightToLeftOnEveryRow)
{
    SubtitleQueue queue;
    queue.enqueue(makeLine("שלום עולם שלום עולם שלום עולם שלום עולם FXAA שלום",
                           3.0f, SubtitleCategory::Narrator));

    SubtitleLayoutParams params;
    const auto lines = computeSubtitleLayout(queue, params, nullptr);
    ASSERT_EQ(lines.size(), 1u);
    ASSERT_EQ(lines[0].wrappedLines.size(), 2u);
    EXPECT_EQ(lines[0].wrappedLines[0], "שלום עולם שלום עולם שלום עולם שלום עולם");
    EXPECT_EQ(lines[0].wrappedLines[1], "\xE2\x80\x8F" "FXAA שלום");
}
