// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file subtitle_renderer.cpp
/// @brief Phase 10.7 slice B2 — SubtitleRenderer implementation.
#include "ui/subtitle_renderer.h"
#include "localization/localization_service.h"

#include "renderer/text_renderer.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/text_wrap.h"
#include "utils/utf8.h"

#include <algorithm>

namespace Vestige
{

SubtitleStyle styleFor(SubtitleCategory category,
                       SubtitleNarratorStyle narratorStyle,
                       bool highContrast)
{
    SubtitleStyle style;
    // 85 % black: over a white scene the plate still blends dark enough for
    // 4.5:1 text contrast (3D_E-1060, C-038). A half-clear plate did not.
    // High contrast lets nothing of the scene through.
    style.plateColor = glm::vec4(0.0f, 0.0f, 0.0f, highContrast ? 1.0f : 0.85f);
    switch (category)
    {
        case SubtitleCategory::Dialogue:
            style.textColor    = glm::vec3(1.0f, 1.0f, 1.0f);
            // TLOU2-style yellow for speaker labels — high contrast on
            // the black plate; distinct from white body text so the
            // attribution is legible at a glance.
            style.speakerColor = glm::vec3(1.0f, 0.87f, 0.32f);
            break;
        case SubtitleCategory::Narrator:
            // Phase 10.9 P6 — two paths; the queue's narrator-style
            // selector picks at runtime. Italic is the §4.2 original
            // (renders via the oblique-shear path — no second font
            // atlas shipped); Colour is the accessibility-first
            // default (warm-amber, upright; easier reading for low-
            // vision users than italic typography).
            if (narratorStyle == SubtitleNarratorStyle::Italic)
            {
                style.textColor = glm::vec3(1.0f, 1.0f, 1.0f);
                style.italic    = true;
            }
            else
            {
                // The theme's accent, and in high contrast the
                // high-contrast theme's.
                style.textColor = highContrast
                    ? glm::vec3(1.0f, 0.85f, 0.25f)
                    : glm::vec3(0.784f, 0.604f, 0.243f);
                style.italic    = false;
            }
            style.speakerColor = style.textColor;
            break;
        case SubtitleCategory::SoundCue:
            // Cyan-grey for non-speech audio cues, matching the Sea of
            // Thieves convention for SFX captions.
            style.textColor    = glm::vec3(0.65f, 0.85f, 0.95f);
            style.speakerColor = style.textColor;
            break;
    }
    return style;
}

std::string composeSubtitleText(const Subtitle& s)
{
    switch (s.category)
    {
        case SubtitleCategory::Dialogue:
            if (!s.speaker.empty())
            {
                return trf("subtitle.speaker_line", {{"speaker", s.speaker}, {"text", s.text}});
            }
            return s.text;
        case SubtitleCategory::SoundCue:
            return trf("subtitle.sound_cue", {{"text", s.text}});
        case SubtitleCategory::Narrator:
            break;
    }
    return s.text;
}

namespace
{

/// @brief Wraps a caption by the letter limit and, where a row then does not
///        fit the window, by width too. The text keeps the size the player
///        chose, so a narrow window costs extra rows and never words.
std::vector<std::string> wrapCaption(const std::string& text,
                                     const std::function<bool(const std::string&)>& fitsWidth)
{
    std::vector<std::string> rows = wrapSubtitleText(text);
    if (std::all_of(rows.begin(), rows.end(), fitsWidth))
    {
        return rows;
    }

    const auto fitsLetters = [](const std::string& row)
    {
        return utf8::letterCount(row) <= SUBTITLE_SOFT_WRAP_CHARS;
    };
    std::string kept = text;
    if (wrapText(text, fitsLetters, rows.size() + 1).size() > rows.size())
    {
        // Longer than the reading limit: only what that leaves is shown.
        kept.clear();
        for (const std::string& row : rows)
        {
            kept += (kept.empty() ? "" : " ") + row;
        }
    }
    return wrapText(kept,
                    [&](const std::string& row) { return fitsLetters(row) && fitsWidth(row); },
                    kUnlimitedLines);
}

} // namespace

std::vector<SubtitleLineLayout> computeSubtitleLayout(
    const SubtitleQueue& queue,
    const SubtitleLayoutParams& params,
    const std::function<float(const std::string&)>& measureTextWidthPx)
{
    std::vector<SubtitleLineLayout> out;

    const std::vector<ActiveSubtitle>& active = queue.activeSubtitles();
    if (active.empty())
    {
        return out;
    }

    // basePx = 46 × (viewport_h / 1080) — GAG 1080p minimum, scaled
    // linearly with resolution. Preset multiplier on top.
    const float resolutionScale =
        static_cast<float>(params.screenHeight) / params.referenceHeight;
    const float basePx =
        params.baseReferencePx * resolutionScale *
        subtitleScaleFactorOf(queue.sizePreset());

    // Convert target pixel height to `TextRenderer::renderText2D`
    // scale — renderText2D multiplies the font atlas pixel size by
    // `scale`, so for a target of basePx pixels the scale is
    // basePx / fontPixelSize.
    const float fontPixelSize = static_cast<float>(std::max(1, params.fontPixelSize));
    const float textScale = basePx / fontPixelSize;

    // From the top of a row to under its descenders: taller than the type
    // size, so a plate sized from basePx would leave the tails of g and y out.
    const float rowHeightPx = params.fontTextHeightPx * textScale;
    const float lineHeightPx = rowHeightPx + 2.0f * params.platePaddingY;

    // The widest a row may be, at the font's own size as the measurer sees it.
    const float maxRowWidthPx =
        (static_cast<float>(params.screenWidth) * (1.0f - 2.0f * params.sideMarginFrac)
         - 2.0f * params.platePaddingX) / textScale;
    const auto fitsWidth = [&](const std::string& row)
    {
        // A window with no room at all sets no limit: nothing can be read in it.
        return !measureTextWidthPx || maxRowWidthPx <= 0.0f
            || measureTextWidthPx(row) <= maxRowWidthPx;
    };

    // Stack plates from the bottom upward. activeSubtitles() returns
    // entries in enqueue order (oldest first). Convention: newest
    // caption sits at the bottom-most slot; older captions stack
    // above — matches TLOU2 / Sea of Thieves reading order.
    const std::size_t count = active.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        // The bottom-most row is activeSubtitles[count-1]; the vertical
        // stacking is done after this loop, once every plate has a height.
        const Subtitle& sub = active[i].subtitle;
        // P6: the queue owns the narrator-style preference; forward
        // it so styleFor's Narrator branch picks italic vs colour.
        // Dialogue / SoundCue ignore the selector.
        const SubtitleStyle style = styleFor(sub.category, queue.narratorStyle(),
                                             params.highContrast);

        SubtitleLineLayout line;
        line.fullText      = composeSubtitleText(sub);
        line.wrappedLines  = wrapCaption(line.fullText, fitsWidth);
        keepParagraphDirection(line.wrappedLines, line.fullText);
        line.category      = sub.category;
        line.textColor     = style.textColor;
        line.plateColor    = style.plateColor;
        line.textScale     = textScale;
        line.italic        = style.italic;

        // Plate width uses the LONGEST wrapped row, not the
        // pre-wrap total — Phase 10.9 P1 / design doc §4.2.
        float maxRawWidthPx = 0.0f;
        std::vector<float> rowWidthsPx;
        for (const std::string& row : line.wrappedLines)
        {
            const float rowWidthPx = measureTextWidthPx
                ? measureTextWidthPx(row)
                : 0.0f;
            rowWidthsPx.push_back(rowWidthPx * textScale);
            if (rowWidthPx > maxRawWidthPx)
            {
                maxRawWidthPx = rowWidthPx;
            }
        }
        const float textWidthPx = maxRawWidthPx * textScale;
        line.plateSize.x = textWidthPx + 2.0f * params.platePaddingX;

        // Plate height grows with wrapped-row count: one lineHeight
        // per row plus the top / bottom padding (already folded into
        // lineHeightPx).
        const std::size_t rowCount = std::max<std::size_t>(
            1u, line.wrappedLines.size());
        const float perRowAdvance = rowHeightPx + params.lineSpacingPx;
        line.lineStepPx = perRowAdvance;
        line.plateSize.y = lineHeightPx
            + static_cast<float>(rowCount - 1) * perRowAdvance;

        // Center horizontally.
        line.platePos.x = 0.5f * (static_cast<float>(params.screenWidth)
                                  - line.plateSize.x);

        // Text baseline: inside the plate, offset by padding.
        line.textBaseline.x = line.platePos.x + params.platePaddingX;
        for (const float rowWidth : rowWidthsPx)
        {
            line.rowStartX.push_back(
                lineStartX(line.fullText, line.textBaseline.x, textWidthPx, rowWidth));
        }

        out.push_back(line);
    }

    // Y: distance from top (renderText2D uses top-left origin).
    // bottomY = screenHeight × (1 - bottomMarginFrac) = the bottom edge of
    // the newest plate. Each older plate sits one lineSpacingPx above the
    // plate below it, whatever that plate's height: taller plates
    // (multi-line wraps) push the ones above them up.
    float plateBottomY =
        static_cast<float>(params.screenHeight) *
        (1.0f - params.bottomMarginFrac);
    for (auto it = out.rbegin(); it != out.rend(); ++it)
    {
        it->platePos.y = plateBottomY - it->plateSize.y;
        it->textBaseline.y = it->platePos.y + params.platePaddingY;
        plateBottomY = it->platePos.y - params.lineSpacingPx;
    }

    // Large captions may not all fit. Those that would run off the top wait;
    // the newest always shows.
    while (out.size() > 1 && out.front().platePos.y < 0.0f)
    {
        out.erase(out.begin());
    }

    return out;
}

void renderSubtitles(const std::vector<SubtitleLineLayout>& lines,
                     SpriteBatchRenderer& batch,
                     TextRenderer& textRenderer,
                     int screenWidth,
                     int screenHeight)
{
    if (lines.empty())
    {
        return;
    }

    // Plates first, through the already-open sprite batch.
    for (const auto& line : lines)
    {
        batch.drawQuad(line.platePos, line.plateSize, line.plateColor);
    }

    // Flush plate batch so text draws land on top of the plates.
    // SpriteBatchRenderer::end()→flush() is idempotent: the caller's
    // eventual outer `batch.end()` is a no-op after this one, so no
    // re-begin is needed here. If a future caller wants to continue
    // pushing quads after `renderSubtitles` returns, it should call
    // `batch.begin()` itself before doing so.
    batch.end();

    // Then text, which uses its own shader + VAO and manages its own
    // blend state internally. Multi-line captions (P1) emit one call
    // per wrapped row, offset by `lineStepPx` per row. Falls back to
    // `fullText` if `wrappedLines` is empty (defensive — every live
    // caller populates it, but keeps the renderer robust if a future
    // caller forgets).
    // P6: narrator italic path branches per-line. Upright captions
    // (dialogue, soundcue, narrator-in-Colour-mode) go through
    // renderText2D; italic ones route through renderText2DOblique so
    // the glyph quads are sheared at emit time.
    auto drawRow = [&](const std::string& row, float baselineX, float baselineY,
                       float textScale, const glm::vec3& color, bool italic)
    {
        if (italic)
        {
            textRenderer.renderText2DOblique(
                row, baselineX, baselineY, textScale, color,
                screenWidth, screenHeight);
        }
        else
        {
            textRenderer.renderText2D(
                row, baselineX, baselineY, textScale, color,
                screenWidth, screenHeight);
        }
    };

    for (const auto& line : lines)
    {
        if (line.wrappedLines.empty())
        {
            drawRow(line.fullText,
                    line.textBaseline.x, line.textBaseline.y,
                    line.textScale, line.textColor, line.italic);
            continue;
        }
        for (std::size_t r = 0; r < line.wrappedLines.size(); ++r)
        {
            drawRow(line.wrappedLines[r],
                    line.rowStartX[r],
                    line.textBaseline.y + static_cast<float>(r) * line.lineStepPx,
                    line.textScale, line.textColor, line.italic);
        }
    }
}

} // namespace Vestige
