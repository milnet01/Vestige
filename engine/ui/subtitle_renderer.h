// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file subtitle_renderer.h
/// @brief Phase 10.7 slice B2 — renders `SubtitleQueue::activeSubtitles()`
///        through the existing `SpriteBatchRenderer` (plate quads) and
///        `TextRenderer` (glyph runs). Pure-function layout + thin GL
///        dispatch so the layout math is unit-testable without a GL
///        context.
///
/// Design references: `docs/phases/phase_10_7_design.md` §4.2, Game
/// Accessibility Guidelines, FCC 2024 caption-display rule.
#pragma once

#include "ui/subtitle.h"

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Vestige
{

class SpriteBatchRenderer;
class TextRenderer;

/// @brief Per-category styling baked into the layout output so the
///        renderer does not branch on `SubtitleCategory` at draw time.
struct SubtitleStyle
{
    glm::vec3 textColor   = glm::vec3(1.0f); ///< Body text (RGB).
    glm::vec3 speakerColor= glm::vec3(1.0f); ///< Speaker-label colour (dialogue only).
    glm::vec4 plateColor  = glm::vec4(0.0f, 0.0f, 0.0f, 0.85f); ///< 85 % black plate.

    /// @brief Render with italic-oblique shear (Phase 10.9 P6).
    ///
    /// Only Narrator with `SubtitleNarratorStyle::Italic` sets this
    /// true in the shipped style table; consumers branch between
    /// `TextRenderer::renderText2D` and `renderText2DOblique` on it.
    bool italic = false;
};

/// @brief Returns the default style for a category.
///
/// * `Dialogue` — yellow speaker label, white body text, upright.
/// * `Narrator` — depends on `narratorStyle`:
///     - `Italic` → white body, italic flag set (oblique render).
///     - `Colour` → warm-amber body, upright.
/// * `SoundCue` — cyan-grey body, upright, text pre-bracketed by
///   the layout pass.
///
/// `narratorStyle` defaults to `Colour` to match the queue default.
///
/// With `highContrast` the plate is opaque and the amber narrator text takes
/// the high-contrast theme's brighter accent. The other text colours already
/// pass 7:1 on black. The colours live here and not in `UITheme` because a
/// caption sits on its own black plate over the scene, never on a theme
/// background.
SubtitleStyle styleFor(SubtitleCategory category,
                       SubtitleNarratorStyle narratorStyle = SubtitleNarratorStyle::Colour,
                       bool highContrast = false);

/// @brief Pure layout parameters — everything the layout pass needs.
///
/// Kept as a small struct so unit tests can build fixed inputs.
struct SubtitleLayoutParams
{
    int   screenWidth  = 1920;   ///< Viewport width in pixels.
    int   screenHeight = 1080;   ///< Viewport height in pixels.
    int   fontPixelSize= 48;     ///< Pixel size the font atlas was loaded at.
    float fontTextHeightPx = 48.0f; ///< How tall a row of text is at that size, descenders included (`TextRenderer::getTextHeight`).
    float baseReferencePx = 46.0f; ///< GAG 1080p minimum. Scaled with resolution.
    float referenceHeight = 1080.0f; ///< Reference viewport height for basePx scaling.
    float bottomMarginFrac = 0.12f;  ///< Distance from bottom of viewport, as fraction of height.
    float sideMarginFrac = 0.025f;   ///< Clear space left and right of a plate, as fraction of width.
    float platePaddingX = 8.0f;  ///< Horizontal padding (pixels) inside the plate.
    float platePaddingY = 4.0f;  ///< Vertical padding (pixels) inside the plate.
    float lineSpacingPx = 4.0f;  ///< Gap between stacked plates.
    bool  highContrast  = false; ///< Styles captions for high contrast; see `styleFor`.
};

/// @brief One laid-out subtitle line. Every field is pre-computed so
///        the GL pass only needs to issue draw calls.
struct SubtitleLineLayout
{
    std::string fullText;          ///< Composed string (pre-wrap) for back-compat.
    /// Wrapped caption rows (Phase 10.9 P1): `SUBTITLE_MAX_LINES` at most by
    /// the letter limit, and more only where a narrow window cannot hold those
    /// rows at the chosen size. `wrappedLines[0]` is the
    /// topmost row; `wrappedLines.back()` is the bottommost. `fullText`
    /// is preserved as the pre-wrap composition so existing callers
    /// (and tests) that check composition can keep doing so without
    /// touching wrap-specific concerns.
    std::vector<std::string> wrappedLines;
    /// Where each of them starts (px): `textBaseline.x`, or further right in a
    /// right-to-left caption, whose rows all end at the right edge.
    std::vector<float> rowStartX;
    glm::vec2   platePos{0.0f};    ///< Top-left of the background plate (px).
    glm::vec2   plateSize{0.0f};   ///< Width × height of the background plate (px).
    glm::vec4   plateColor{0.0f};  ///< RGBA of the plate.
    glm::vec2   textBaseline{0.0f};///< (x, y) passed to `renderText2D` for line 0.
    float       lineStepPx = 0.0f; ///< Y increment between wrapped rows (px).
    float       textScale = 1.0f;  ///< Multiplier on font atlas pixel size.
    glm::vec3   textColor{1.0f};   ///< Body text colour.
    SubtitleCategory category = SubtitleCategory::Dialogue;

    /// @brief Render italic (Phase 10.9 P6). Only narrator entries
    ///        with `SubtitleNarratorStyle::Italic` set it true;
    ///        `renderSubtitles` branches to the oblique path.
    bool italic = false;
};

/// @brief The text shown for one subtitle (3D_E-0024): a dialogue line with a
///        speaker from the `subtitle.speaker_line` pattern, a sound cue from
///        `subtitle.sound_cue`, anything else as written.
std::string composeSubtitleText(const Subtitle& s);

/// @brief Pure layout pass. Produces one `SubtitleLineLayout` per
///        caption returned by `queue.activeSubtitles()`, stacked from
///        the bottom of the viewport upward (newest caption at bottom).
///
/// Older captions with no room left above the newer ones are left out, so the
/// result may be shorter than the queue. Pass its size to
/// `SubtitleQueue::showOnlyNewest` so that they wait instead of running out.
///
/// No GL dependencies — callable from tests.
///
/// `measureTextWidthPx` is a callable that returns the rendered width
/// of a string at the font's base pixel size (i.e. scale = 1). The
/// production caller passes `TextRenderer::measureTextWidth`; tests
/// pass a deterministic stub. Returning 0 is safe (plate will shrink
/// to padding only).
std::vector<SubtitleLineLayout> computeSubtitleLayout(
    const SubtitleQueue& queue,
    const SubtitleLayoutParams& params,
    const std::function<float(const std::string&)>& measureTextWidthPx);

/// @brief Renders a laid-out caption set to the current GL context.
///
/// Caller is responsible for:
///   - Having already set up a 2D overlay pass (depth-test off,
///     blend src-alpha / one-minus-src-alpha). `UISystem::renderUI`
///     does this.
///   - Having called `batch.begin()` before `renderSubtitles`.
///
/// Draws plates through the sprite batch, then **ends the batch** so the
/// plates land under the text, and draws the text through
/// `TextRenderer::renderText2D`. To draw more sprites afterwards the caller
/// calls `batch.begin()` again; calling `batch.end()` again is harmless.
/// An empty @a lines returns at once and leaves the batch open. Plates and text end
/// up on separate draw calls, but that is fine at < 10 plates per
/// frame.
void renderSubtitles(const std::vector<SubtitleLineLayout>& lines,
                     SpriteBatchRenderer& batch,
                     TextRenderer& textRenderer,
                     int screenWidth,
                     int screenHeight);

} // namespace Vestige
