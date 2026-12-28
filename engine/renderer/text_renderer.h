// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file text_renderer.h
/// @brief 2D/3D text rendering and text-based height map generation.
#pragma once

#include "renderer/font.h"
#include "renderer/font_stack.h"
#include "renderer/shader.h"
#include "renderer/texture.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Codepoint ranges loaded from the primary UI face: ASCII, Latin-1
///        Supplement and Latin Extended-A (accented Latin, 3D_E-0024), Greek
///        and General Punctuation. Ranges the face lacks are skipped glyph by
///        glyph at load.
const std::vector<CodepointRange>& primaryUiGlyphRanges();

/// @brief Oblique (italic) shear helpers (Phase 10.9 P6).
///
/// `renderText2DOblique` approximates italic rendering by shearing each
/// glyph-quad vertex horizontally based on its distance from the font
/// baseline. No second font atlas is needed — the existing upright
/// atlas is re-used at vertex-emit time. Extracted here as a free
/// function so the math is unit-testable without a GL context.
///
/// The standard typographic oblique is ~11° (tan ≈ 0.194), matching
/// common italic designs. Applied as:
///
///     x' = x + (baselineY - y) × factor
///
/// In top-left-origin screen space, smaller Y is higher on screen; a
/// vertex above the baseline receives a positive shift (leans right),
/// a descender below the baseline receives a negative shift (leans
/// back), and a vertex exactly at the baseline is identity.
namespace text_oblique
{

/// @brief Default shear strength — ~11° oblique.
inline constexpr float DEFAULT_SHEAR_FACTOR = 0.2f;

/// @brief Applies the italic horizontal shear to a glyph-quad vertex X.
/// @param x         Original X coordinate.
/// @param y         Vertex Y (top-left-origin: smaller Y = higher).
/// @param baselineY Font baseline Y in the same space.
/// @param factor    Shear strength; `0.0` = no shear, `0.2` ≈ 11°.
/// @return Sheared X coordinate.
float applyShear(float x, float y, float baselineY, float factor);

} // namespace text_oblique

/// @brief Renders text in screen-space (2D) and world-space (3D).
class TextRenderer
{
public:
    TextRenderer();
    ~TextRenderer();

    // Non-copyable
    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    /// @brief Initializes the text renderer with a font and shader.
    /// @param fontPath Path to a .ttf font file.
    /// @param shaderPath Base path to the assets directory (for text shaders).
    /// @param pixelSize Font size in pixels.
    /// @return True if initialization succeeded.
    bool initialize(const std::string& fontPath, const std::string& shaderPath,
                    int pixelSize = 48);

    /// @brief Renders text in screen-space (2D overlay).
    /// @param text The string to render.
    /// @param x Screen X position (pixels from left).
    /// @param y Screen Y position (pixels from top).
    /// @param scale Text scale factor (1.0 = pixel size).
    /// @param color Text color.
    /// @param screenWidth Viewport width for ortho projection.
    /// @param screenHeight Viewport height for ortho projection.
    /// @param alpha Opacity: 1 is solid, 0 is invisible. The text blends
    ///        with what is already drawn behind it.
    ///
    /// Phase 10.9 Pe1 — when a frame batch is open
    /// (`beginBatch2D` ↔ `endBatch2D`), this call accumulates glyphs into the
    /// shared batch buffer instead of issuing its own upload + draw, so the
    /// HUD pass collapses ~18 per-string draws into one. Outside of a batch
    /// the call retains pre-Pe1 single-string behaviour.
    void renderText2D(const std::string& text, float x, float y, float scale,
                      const glm::vec3& color, int screenWidth, int screenHeight,
                      float alpha = 1.0f);

    /// @brief Renders text with italic-oblique shear (Phase 10.9 P6).
    ///
    /// Same semantics as `renderText2D`, but each glyph quad is
    /// horizontally sheared so the result approximates italic
    /// typography without needing a separate italic font atlas. Used
    /// by the subtitle renderer for narrator captions when
    /// `SubtitleQueue::narratorStyle() == SubtitleNarratorStyle::Italic`.
    /// @param shearFactor Shear strength; default ≈ 11° oblique.
    void renderText2DOblique(const std::string& text, float x, float y, float scale,
                             const glm::vec3& color, int screenWidth, int screenHeight,
                             float shearFactor = text_oblique::DEFAULT_SHEAR_FACTOR);

    /// @brief Renders text in world-space (3D positioned).
    /// @param text The string to render.
    /// @param modelMatrix World transform for the text origin.
    /// @param scale Text scale in world units.
    /// @param color Text color.
    /// @param view View matrix.
    /// @param projection Projection matrix.
    void renderText3D(const std::string& text, const glm::mat4& modelMatrix,
                      float scale, const glm::vec3& color,
                      const glm::mat4& view, const glm::mat4& projection);

    /// @brief Generates a height map texture from text for POM embossing/engraving.
    /// @param text The text to render into the height map.
    /// @param textureWidth Width of the generated texture.
    /// @param textureHeight Height of the generated texture.
    /// @param embossed If true, text is raised (white on black). If false, engraved (black on white).
    /// @return Shared pointer to the generated texture.
    std::shared_ptr<Texture> generateTextHeightMap(const std::string& text,
                                                     int textureWidth, int textureHeight,
                                                     bool embossed = true);

    /// @brief Gets the primary (first) font of the default stack — the
    ///        Latin/Greek face. Valid only when initialized.
    Font& getFont();

    /// @brief Read-only access to the multi-script font stack (Phase 10
    ///        Localization L2). Exposed for the MRU-cache test (§ 8 test 9),
    ///        which counts FontStack::lookup invocations.
    const FontStack& getFontStack() const { return m_fontStack; }

    /// @brief How tall a line of text is at scale 1: from the `y` given to
    ///        renderText2D to under the lowest descender of any font in the
    ///        stack. More than the pixel size. 0 when not initialized.
    float getTextHeight() const;

    /// @brief Checks if the text renderer is initialized.
    bool isInitialized() const;

    /// @brief Measures the width of a text string in pixels (at scale 1.0).
    float measureTextWidth(const std::string& text) const;

    /// @brief @a scale, or the smaller scale at which @a text is exactly
    ///        @a maxWidth pixels wide when it would otherwise be wider.
    ///        Returns @a scale when no font is loaded or @a maxWidth is not
    ///        positive (3D_E-0994).
    float scaleToFit(const std::string& text, float scale, float maxWidth) const;

    /// @brief The `y` to pass to `renderText2D` so a line of capitals at
    ///        @a scale is centred on @a centerY. `renderText2D`'s `y` is the
    ///        top of the line: the baseline sits one ascender below it
    ///        (3D_E-0748). Returns @a centerY when no font is loaded.
    float topForCenteredCaps(float centerY, float scale) const;

    /// @brief Phase 10.9 Pe1 — open a frame-scoped batch. While a batch
    ///        is open, every `renderText2D` / `renderText2DOblique` call
    ///        merely appends glyphs to the shared batch buffer; nothing
    ///        is drawn until `endBatch2D` flushes the whole queue in one
    ///        upload + draw. Nested begin calls are ignored (same screen
    ///        dims) or logged + treated as start-fresh (different dims).
    /// @param screenWidth  Viewport width (must match every queued call).
    /// @param screenHeight Viewport height (must match every queued call).
    void beginBatch2D(int screenWidth, int screenHeight);

    /// @brief The same, but drawn through @a projection instead of one canvas
    ///        pixel per viewport pixel. Queued calls still pass the canvas's
    ///        @a screenWidth and @a screenHeight.
    void beginBatch2D(int screenWidth, int screenHeight, const glm::mat4& projection);

    /// @brief Phase 10.9 Pe1 — close the batch and flush every glyph
    ///        queued since `beginBatch2D` in a single upload + draw.
    ///        No-op when no batch is open or the batch is empty.
    void endBatch2D();

    /// @brief True iff a batch is currently open. Tests + the
    ///        UI render pass use this to assert correct begin/end pairing.
    bool isBatching() const { return m_batchActive; }

private:
    void setupQuadBuffers();

    /// @brief A run of glyph quads that all sample one font's atlas. The
    ///        per-font draw split (Phase 10 Localization L2): a single
    ///        string/batch can mix fonts (e.g. Latin + Hebrew), and each
    ///        font owns its own atlas, so glyphs are grouped by source font
    ///        and drawn one bind+draw per run. Pure-script strings produce a
    ///        single run — same cost as the pre-L2 single-atlas path.
    struct GlyphRun
    {
        Font* font = nullptr;
        std::vector<float> verts;
    };

    /// @brief Shared impl behind `renderText2D` and
    ///        `renderText2DOblique`. `shearFactor == 0.0f` produces
    ///        upright text; non-zero applies the italic shear.
    void renderText2DImpl(const std::string& text, float x, float y, float scale,
                          const glm::vec4& color, int screenWidth, int screenHeight,
                          float shearFactor);

    /// @brief Resolve a codepoint to its (font, glyph) via the stack, with a
    ///        one-element MRU short-circuit: when the previous glyph's font
    ///        also covers this codepoint (the pure-script common case), the
    ///        stack walk is skipped entirely. Resets per top-level render call
    ///        so the lookup count is deterministic (§ 8 test 9). Const because
    ///        it only mutates the mutable MRU cache.
    FontStack::Hit resolveGlyph(uint32_t codepoint) const;

    /// @brief True for a zero-width mark (`utf8::isZeroWidthMark`) that no font
    ///        in the stack has. Such a mark is neither drawn nor measured: the
    ///        fallback '?' would take a letter's room beside the letter it
    ///        belongs to.
    bool isMissingMark(uint32_t codepoint) const;

    /// @brief Decode @p text into codepoints, reorder them into visual
    ///        (left-to-right screen) order for RTL scripts (Phase 10
    ///        Localization L3), and leave out the marks no font has
    ///        (`isMissingMark`). Returns a reference to a REUSED scratch buffer
    ///        — valid only until the next call. Reuse keeps the hot path free
    ///        of per-frame allocation; the RTL pass is a no-op for pure-LTR
    ///        text. Pure-Latin HUD strings pay one extra O(n) scan, no alloc.
    ///        @p maxGlyphs caps the decode in LOGICAL order BEFORE reordering,
    ///        so an over-long RTL string clips its logical tail (matching the
    ///        pre-L3 byte-walk truncation) rather than its visual head.
    const std::vector<uint32_t>& toVisualCodepoints(const std::string& text,
                                                    std::size_t maxGlyphs = SIZE_MAX);

    /// @brief Issue one bind+upload+draw per run. Assumes the caller has set
    ///        the shader, uniforms, blend state and bound the VAO; only the
    ///        atlas binding + VBO upload + draw vary per run.
    void drawRuns(const std::vector<GlyphRun>& runs);

    /// @brief Find-or-append the vertex buffer for @p font within @p runs
    ///        (grouping glyphs by source atlas for the per-font draw split).
    ///        A run whose `font` is null is a retired slot and is reclaimed
    ///        (verts cleared, capacity kept) before a fresh push_back — this
    ///        is how the batch buffers survive across frames without
    ///        per-frame heap churn.
    static std::vector<float>& runVertsFor(std::vector<GlyphRun>& runs, Font* font);

    /// @brief Retire the batch runs for reuse next frame WITHOUT freeing their
    ///        vertex buffers: each run's verts is `clear()`ed (capacity kept)
    ///        and its font nulled. Keeps the steady-state HUD batch at zero
    ///        per-frame allocations (the pre-L2 m_batchVerts.clear() property).
    void resetBatchRuns();

    /// @brief Upper bound on glyphs per non-batched renderText2D / renderText3D call.
    /// HUD lines in practice are much shorter; truncation keeps a single-string
    /// upload + draw bounded.
    static constexpr int  MAX_GLYPHS_PER_CALL  = 1024;
    /// @brief Phase 10.9 Pe1 — upper bound on glyphs in one batched flush.
    /// 8192 glyphs covers a frame full of HUD labels + subtitles + toasts
    /// with comfortable headroom; VBO_BYTES below is the buffer size it implies.
    static constexpr int  MAX_GLYPHS_PER_BATCH = 8192;
    static constexpr int  VERTS_PER_GLYPH      = 6;
    /// @brief Per-vertex layout: xy position, uv texcoord, rgba color.
    /// Pe1 added the per-vertex color so a single batch can mix HUD
    /// element colors without splitting the draw.
    static constexpr int  FLOATS_PER_VERT      = 8;
    static constexpr std::size_t VBO_BYTES     =
        sizeof(float) * VERTS_PER_GLYPH * FLOATS_PER_VERT * MAX_GLYPHS_PER_BATCH;

    FontStack m_fontStack;          // default 2-font stack (Latin/Greek + Hebrew)
    Shader m_textShader;
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    bool m_initialized = false;

    // Phase 10 Localization L2 — one-element MRU cache wrapping
    // FontStack::lookup. mutable so the const resolveGlyph() can update it.
    mutable Font*       m_mruFont           = nullptr;

    // Phase 10 Localization L3 — reused decode + RTL-reorder scratch. Holds
    // the visual-order codepoints for the string currently being emitted;
    // reused across calls so the render path allocates only on first growth.
    std::vector<uint32_t> m_cpScratch;

    // Phase 10.9 Pe1 — batch state. While `m_batchActive`, every queued
    // call's vertex data accumulates in `m_batchRuns` (grouped by font, L2)
    // instead of going straight to the GPU; `endBatch2D` flushes the whole
    // queue at once. `m_batchGlyphCount` is the running total across runs,
    // used only to enforce the per-batch glyph cap.
    bool                m_batchActive       = false;
    int                 m_batchScreenWidth  = 0;
    int                 m_batchScreenHeight = 0;
    glm::mat4           m_batchProjection   = glm::mat4(1.0f);
    std::vector<GlyphRun> m_batchRuns;
    int                 m_batchGlyphCount   = 0;
};

} // namespace Vestige
