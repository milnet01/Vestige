// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file text_renderer.cpp
/// @brief TextRenderer implementation.
#include "renderer/text_renderer.h"
#include "core/logger.h"
#include "renderer/scoped_blend_state.h"
#include "utils/rtl.h"
#include "utils/utf8.h"

#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <vector>

namespace Vestige
{

TextRenderer::TextRenderer() = default;

TextRenderer::~TextRenderer()
{
    if (m_vao != 0)
    {
        glDeleteVertexArrays(1, &m_vao);
    }
    if (m_vbo != 0)
    {
        glDeleteBuffers(1, &m_vbo);
    }
}

const std::vector<CodepointRange>& primaryUiGlyphRanges()
{
    static const std::vector<CodepointRange> ranges = {
        {0x0020, 0x007E},  // printable ASCII (Latin)
        {0x00A0, 0x00FF},  // Latin-1 Supplement — é ü ñ ç ã (3D_E-0024)
        {0x0100, 0x017F},  // Latin Extended-A — œ, Latin macrons
        {0x0370, 0x03FF},  // basic Greek
        {0x1F00, 0x1FFF},  // Greek Extended (polytonic) — loaded if the face has it
        {0x2010, 0x2027},  // General Punctuation — dashes, quotes, ellipsis
    };
    return ranges;
}

bool TextRenderer::initialize(const std::string& fontPath, const std::string& shaderPath,
                                int pixelSize)
{
    // Phase 10 Localization L2 — build the default multi-script font stack.
    // Primary: the passed UI face, loaded with Latin + Greek ranges. Fallback:
    // the bundled Frank Ruhl Libre Hebrew serif, loaded with the Hebrew range.
    // Pure-script strings hit a single font (and atlas), so the common HUD
    // path keeps its single bind+draw (see drawRuns / the MRU cache).
    const std::vector<CodepointRange>& latinGreek = primaryUiGlyphRanges();

    auto primary = std::make_shared<Font>();
    if (!primary->loadFromFile(fontPath, pixelSize, latinGreek))
    {
        Logger::error("TextRenderer: failed to load font: " + fontPath);
        return false;
    }
    m_fontStack.addFont(std::move(primary));

    // Frank Ruhl Libre lives alongside the primary in the fonts dir. A missing
    // Hebrew face is non-fatal: the stack still renders Latin/Greek, and Hebrew
    // codepoints degrade to the primary's '?' fallback rather than failing boot.
    const auto slash = fontPath.find_last_of("/\\");
    const std::string fontsDir =
        (slash == std::string::npos) ? std::string() : fontPath.substr(0, slash + 1);
    const std::string hebrewPath = fontsDir + "frank_ruhl_libre.ttf";

    auto hebrew = std::make_shared<Font>();
    if (hebrew->loadFromFile(hebrewPath, pixelSize, HEBREW_RANGE))
    {
        m_fontStack.addFont(std::move(hebrew));
    }
    else
    {
        Logger::warning("TextRenderer: Hebrew face not loaded (" + hebrewPath
            + "); Hebrew text will render as the fallback glyph.");
    }

    // Load text shader
    std::string vertPath = shaderPath + "/shaders/text.vert.glsl";
    std::string fragPath = shaderPath + "/shaders/text.frag.glsl";
    if (!m_textShader.loadFromFiles(vertPath, fragPath))
    {
        Logger::error("TextRenderer: failed to load text shaders");
        return false;
    }

    setupQuadBuffers();
    m_initialized = true;

    Logger::info("TextRenderer initialized");
    return true;
}

void TextRenderer::setupQuadBuffers()
{
    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_vbo);

    // A whole string, or a frame's batch of them, goes up in one upload and
    // draws in one call; the VBO holds MAX_GLYPHS_PER_BATCH glyphs of
    // xy + uv + rgba vertices (FLOATS_PER_VERT).
    glNamedBufferStorage(m_vbo, VBO_BYTES, nullptr, GL_DYNAMIC_STORAGE_BIT);

    constexpr GLsizei kStride = FLOATS_PER_VERT * sizeof(float);
    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, kStride);

    // Attribute 0: vec4 (x, y, u, v) at binding 0
    glEnableVertexArrayAttrib(m_vao, 0);
    glVertexArrayAttribFormat(m_vao, 0, 4, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_vao, 0, 0);

    // Attribute 1: vec4 (r, g, b, a) at offset 16 (Pe1).
    glEnableVertexArrayAttrib(m_vao, 1);
    glVertexArrayAttribFormat(m_vao, 1, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float));
    glVertexArrayAttribBinding(m_vao, 1, 0);
}

namespace text_oblique
{

float applyShear(float x, float y, float baselineY, float factor)
{
    // Top-left-origin: smaller Y is higher on screen. A vertex above
    // the baseline (baselineY > y) gains a positive shift (leans
    // right); a descender below (baselineY < y) gets a negative
    // shift (leans back, matching italic descenders).
    return x + (baselineY - y) * factor;
}

} // namespace text_oblique

void TextRenderer::renderText2D(const std::string& text, float x, float y, float scale,
                                  const glm::vec3& color, int screenWidth, int screenHeight,
                                  float alpha)
{
    renderText2DImpl(text, x, y, scale, glm::vec4(color, alpha), screenWidth, screenHeight, 0.0f);
}

void TextRenderer::renderText2DOblique(const std::string& text, float x, float y, float scale,
                                         const glm::vec3& color, int screenWidth, int screenHeight,
                                         float shearFactor)
{
    renderText2DImpl(text, x, y, scale, glm::vec4(color, 1.0f), screenWidth, screenHeight,
                     shearFactor);
}

namespace
{
// Helper: append the vertex data for one glyph quad into `verts` with
// position + UV + rgba (FLOATS_PER_VERT × 6 verts). Pulled out so the
// batched and immediate paths share one source of truth.
void appendGlyphVerts(std::vector<float>& verts,
                      float xpos, float ypos, float w, float h,
                      float u0, float v0, float u1, float v1,
                      float baselineY, float shearFactor,
                      const glm::vec4& color)
{
    const float topY    = ypos;
    const float bottomY = ypos + h;
    const float xTopL    = text_oblique::applyShear(xpos,     topY,    baselineY, shearFactor);
    const float xTopR    = text_oblique::applyShear(xpos + w, topY,    baselineY, shearFactor);
    const float xBottomL = text_oblique::applyShear(xpos,     bottomY, baselineY, shearFactor);
    const float xBottomR = text_oblique::applyShear(xpos + w, bottomY, baselineY, shearFactor);

    verts.insert(verts.end(), {
        xTopL,    topY,    u0, v0, color.r, color.g, color.b, color.a,
        xTopR,    topY,    u1, v0, color.r, color.g, color.b, color.a,
        xBottomL, bottomY, u0, v1, color.r, color.g, color.b, color.a,
        xTopR,    topY,    u1, v0, color.r, color.g, color.b, color.a,
        xBottomR, bottomY, u1, v1, color.r, color.g, color.b, color.a,
        xBottomL, bottomY, u0, v1, color.r, color.g, color.b, color.a,
    });
}
} // namespace

// Find-or-append the vertex buffer for `font` within `runs`. The default
// stack is 2 fonts and runs are mostly single-font, so the linear scan is
// over ≤2 entries — and the MRU back()-match catches the dominant case.
std::vector<float>& TextRenderer::runVertsFor(std::vector<GlyphRun>& runs, Font* font)
{
    if (!runs.empty() && runs.back().font == font)
    {
        return runs.back().verts;
    }
    for (auto& run : runs)
    {
        if (run.font == font)
        {
            return run.verts;
        }
    }
    // No active run for this font. Reclaim a retired slot (font == nullptr,
    // verts already cleared but capacity retained by resetBatchRuns) before
    // allocating a fresh GlyphRun — this is what keeps the batched path free
    // of per-frame heap churn.
    for (auto& run : runs)
    {
        if (run.font == nullptr)
        {
            run.font = font;
            return run.verts;
        }
    }
    runs.push_back(GlyphRun{font, {}});
    return runs.back().verts;
}

void TextRenderer::resetBatchRuns()
{
    for (auto& run : m_batchRuns)
    {
        run.font = nullptr;
        run.verts.clear();  // keeps capacity — no realloc next frame
    }
    m_batchGlyphCount = 0;
}

FontStack::Hit TextRenderer::resolveGlyph(uint32_t codepoint) const
{
    if (m_mruFont && m_mruFont->hasGlyph(codepoint))
    {
        return FontStack::Hit{m_mruFont, &m_mruFont->getGlyph(codepoint)};
    }
    FontStack::Hit hit = m_fontStack.lookup(codepoint);
    if (hit.font)
    {
        m_mruFont = hit.font;
    }
    return hit;
}

bool TextRenderer::isMissingMark(uint32_t codepoint) const
{
    // The first zero-width mark is U+0300, so plain Latin text stops here.
    if (codepoint < 0x0300 || !utf8::isZeroWidthMark(codepoint))
    {
        return false;
    }
    for (std::size_t i = 0; i < m_fontStack.fontCount(); ++i)
    {
        if (m_fontStack.fontAt(i)->hasGlyph(codepoint))
        {
            return false;
        }
    }
    return true;
}

const std::vector<uint32_t>& TextRenderer::toVisualCodepoints(const std::string& text,
                                                              std::size_t maxGlyphs)
{
    m_cpScratch.clear();
    // Cap in LOGICAL order so an over-long RTL string clips its tail, then
    // reorders the kept prefix — not the post-reversal visual head.
    std::size_t missingMarks = 0;
    for (size_t i = 0; i < text.size() && m_cpScratch.size() - missingMarks < maxGlyphs;)
    {
        const auto [cp, n] = utf8::decodeAt(text, i);
        i += static_cast<size_t>(n);
        m_cpScratch.push_back(cp);
        if (isMissingMark(cp))
        {
            ++missingMarks;
        }
    }
    // Leaves text without Hebrew as it is.
    rtl::toVisualOrderInPlace(m_cpScratch);
    // Only now: the invisible direction marks steer the reordering.
    if (missingMarks > 0)
    {
        m_cpScratch.erase(std::remove_if(m_cpScratch.begin(), m_cpScratch.end(),
                                         [this](uint32_t cp) { return isMissingMark(cp); }),
                          m_cpScratch.end());
    }
    return m_cpScratch;
}

void TextRenderer::drawRuns(const std::vector<GlyphRun>& runs)
{
    // Each run uploads to VBO offset 0 then draws, sequentially. A pure-script
    // string (the HUD case) is a single run → one upload + one draw, identical
    // to the pre-L2 cost. A mixed-script string (≥2 runs) reuses offset 0, so
    // the driver inserts an implicit sync between runs — acceptable because
    // mixed-script strings are rare (plaques) and never on the per-frame HUD
    // path. Switch to distinct per-run offsets only if that ever shows up hot.
    m_textShader.setInt("u_glyphAtlas", 0);
    for (const auto& run : runs)
    {
        if (run.font == nullptr || run.verts.empty())
        {
            continue;
        }
        glBindTextureUnit(0, run.font->getAtlasTextureId());
        glNamedBufferSubData(m_vbo, 0,
            static_cast<GLsizeiptr>(run.verts.size() * sizeof(float)),
            run.verts.data());
        glDrawArrays(GL_TRIANGLES, 0,
            static_cast<GLsizei>(run.verts.size() / FLOATS_PER_VERT));
    }
}

void TextRenderer::beginBatch2D(int screenWidth, int screenHeight)
{
    beginBatch2D(screenWidth, screenHeight,
                 glm::ortho(0.0f, static_cast<float>(screenWidth),
                            static_cast<float>(screenHeight), 0.0f));
}

void TextRenderer::beginBatch2D(int screenWidth, int screenHeight, const glm::mat4& projection)
{
    if (!m_initialized) return;

    if (m_batchActive)
    {
        // Re-entry. If dimensions match, treat as no-op (caller's begin
        // pairs with their own end). If they differ, flush the existing
        // batch then open a fresh one — the screen resized mid-frame.
        if (screenWidth == m_batchScreenWidth && screenHeight == m_batchScreenHeight)
        {
            return;
        }
        Logger::warning("TextRenderer: beginBatch2D called with new dims while batch open; flushing.");
        endBatch2D();
    }

    m_batchActive       = true;
    m_batchScreenWidth  = screenWidth;
    m_batchScreenHeight = screenHeight;
    m_batchProjection   = projection;
    resetBatchRuns();  // retire last frame's runs, keep their buffers
}

void TextRenderer::endBatch2D()
{
    if (!m_initialized || !m_batchActive)
    {
        return;
    }

    // Empty batch — nothing to draw.
    if (m_batchGlyphCount <= 0)
    {
        m_batchActive = false;
        resetBatchRuns();
        return;
    }

    m_textShader.use();
    m_textShader.setMat4("u_projection", m_batchProjection);
    m_textShader.setMat4("u_model", glm::mat4(1.0f));

    // Save GL state. The blend guard puts back the caller's enable bit and all
    // four blend factors (RGB and alpha) when it goes out of scope.
    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    {
        ScopedBlendState blendGuard{true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
        glDisable(GL_DEPTH_TEST);

        glBindVertexArray(m_vao);
        drawRuns(m_batchRuns);  // L2 — one bind+draw per font (≤2 for the default stack)
    }

    // Restore GL state
    if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);

    m_batchActive = false;
    resetBatchRuns();
}

void TextRenderer::renderText2DImpl(const std::string& text, float x, float y, float scale,
                                      const glm::vec4& color, int screenWidth, int screenHeight,
                                      float shearFactor)
{
    if (!m_initialized || text.empty())
    {
        return;
    }

    // Pe1 — when a frame batch is open, accumulate into the shared buffer
    // and skip the per-call upload + draw. Caller is `UISystem::renderUI`
    // which wraps the HUD pass in begin/endBatch2D.
    const bool batched = m_batchActive
                      && screenWidth  == m_batchScreenWidth
                      && screenHeight == m_batchScreenHeight;

    float cursorX = x;
    float cursorY = y + m_fontStack.fontAt(0)->getAscender() * scale;

    // L2 — glyphs are grouped by source font (per-font draw split). Batched
    // calls append to the shared m_batchRuns; immediate calls use a local set.
    std::vector<GlyphRun> localRuns;
    std::vector<GlyphRun>& runs = batched ? m_batchRuns : localRuns;

    const int perCallCap = batched
        ? std::max(0, MAX_GLYPHS_PER_BATCH - m_batchGlyphCount)
        : MAX_GLYPHS_PER_CALL;

    // L3 — decode + RTL-reorder into visual order before emission. Cap in
    // logical order (perCallCap) so RTL truncation clips the logical tail.
    const std::vector<uint32_t>& cps =
        toVisualCodepoints(text, static_cast<std::size_t>(std::max(0, perCallCap)));
    m_mruFont = nullptr;  // reset MRU per string for deterministic lookup count
    int emitted = 0;
    for (uint32_t cp : cps)
    {
        if (emitted >= perCallCap)
        {
            break;
        }
        const FontStack::Hit hit = resolveGlyph(cp);
        const GlyphInfo& glyph = *hit.glyph;

        float xpos = cursorX + static_cast<float>(glyph.bearing.x) * scale;
        float ypos = cursorY - static_cast<float>(glyph.bearing.y) * scale;
        float w = static_cast<float>(glyph.size.x) * scale;
        float h = static_cast<float>(glyph.size.y) * scale;

        float u0 = glyph.atlasOffset.x;
        float v0 = glyph.atlasOffset.y;
        float u1 = u0 + glyph.atlasSize.x;
        float v1 = v0 + glyph.atlasSize.y;

        appendGlyphVerts(runVertsFor(runs, hit.font), xpos, ypos, w, h,
                         u0, v0, u1, v1, cursorY, shearFactor, color);
        ++emitted;
        cursorX += static_cast<float>(glyph.advance) / 64.0f * scale;
    }

    if (batched)
    {
        m_batchGlyphCount += emitted;
        return;
    }

    // Immediate (non-batched) path — single string, one draw per font.
    if (emitted == 0)
    {
        return;
    }

    glm::mat4 ortho = glm::ortho(0.0f, static_cast<float>(screenWidth),
                                   static_cast<float>(screenHeight), 0.0f);

    m_textShader.use();
    m_textShader.setMat4("u_projection", ortho);
    m_textShader.setMat4("u_model", glm::mat4(1.0f));

    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    ScopedBlendState blendGuard{true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
    glDisable(GL_DEPTH_TEST);

    glBindVertexArray(m_vao);
    drawRuns(localRuns);

    if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
}

void TextRenderer::renderText3D(const std::string& text, const glm::mat4& modelMatrix,
                                  float scale, const glm::vec3& color,
                                  const glm::mat4& view, const glm::mat4& projection)
{
    if (!m_initialized || text.empty())
    {
        return;
    }

    // Save GL state
    GLboolean prevDepthWrite;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthWrite);

    m_textShader.use();
    m_textShader.setMat4("u_projection", projection * view);
    m_textShader.setMat4("u_model", modelMatrix);

    ScopedBlendState blendGuard{true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
    glDepthMask(GL_FALSE);  // Don't write depth — text shouldn't occlude geometry

    glBindVertexArray(m_vao);

    float cursorX = 0.0f;
    float pixelScale = scale / static_cast<float>(m_fontStack.fontAt(0)->getPixelSize());

    // Glyphs grouped by font, one upload+draw per font.
    // L3: decode + RTL-reorder into visual order before emission (cap in
    // logical order so RTL truncation clips the logical tail).
    const std::vector<uint32_t>& cps = toVisualCodepoints(text, MAX_GLYPHS_PER_CALL);
    std::vector<GlyphRun> runs;
    m_mruFont = nullptr;
    int emitted = 0;
    for (uint32_t cp : cps)
    {
        if (emitted >= MAX_GLYPHS_PER_CALL)
        {
            break;
        }
        const FontStack::Hit hit = resolveGlyph(cp);
        const GlyphInfo& glyph = *hit.glyph;

        float xpos = cursorX + static_cast<float>(glyph.bearing.x) * pixelScale;
        float ypos = -static_cast<float>(glyph.bearing.y) * pixelScale;
        float w = static_cast<float>(glyph.size.x) * pixelScale;
        float h = static_cast<float>(glyph.size.y) * pixelScale;

        float u0 = glyph.atlasOffset.x;
        float v0 = glyph.atlasOffset.y;
        float u1 = u0 + glyph.atlasSize.x;
        float v1 = v0 + glyph.atlasSize.y;

        // 3D path — no italic shear, baseline = ypos so applyShear is identity.
        appendGlyphVerts(runVertsFor(runs, hit.font), xpos, ypos, w, h,
                         u0, v0, u1, v1, ypos, 0.0f, glm::vec4(color, 1.0f));
        ++emitted;

        cursorX += static_cast<float>(glyph.advance) / 64.0f * pixelScale;
    }

    drawRuns(runs);

    // Restore GL state (the blend guard restores blending)
    glDepthMask(prevDepthWrite ? GL_TRUE : GL_FALSE);
}

std::shared_ptr<Texture> TextRenderer::generateTextHeightMap(const std::string& text,
                                                                int textureWidth, int textureHeight,
                                                                bool embossed)
{
    if (!m_initialized || text.empty())
    {
        return nullptr;
    }

    // Create an offscreen FBO with a single-channel texture (DSA)
    GLuint fbo = 0;
    GLuint texId = 0;

    glCreateFramebuffers(1, &fbo);
    glCreateTextures(GL_TEXTURE_2D, 1, &texId);

    glTextureStorage2D(texId, 1, GL_R8, textureWidth, textureHeight);
    glTextureParameteri(texId, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(texId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(texId, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(texId, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, texId, 0);

    // Check completeness
    if (glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        Logger::error("TextRenderer: height map FBO not complete");
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &texId);
        return nullptr;
    }

    // Save what this draw changes, so the caller's frame carries on as it was.
    GLint prevFbo = 0;
    GLint prevViewport[4] = {0, 0, 0, 0};
    GLfloat prevClear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);

    // Bind FBO for rendering (need bind for draw operations)
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    // Clear to background (embossed: black=low, engraved: white=high)
    glViewport(0, 0, textureWidth, textureHeight);
    if (embossed)
    {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    }
    else
    {
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT);

    // Set text color (embossed: white=raised, engraved: black=cut)
    glm::vec3 textColor = embossed ? glm::vec3(1.0f) : glm::vec3(0.0f);

    // Use ortho projection matching texture dimensions
    glm::mat4 ortho = glm::ortho(0.0f, static_cast<float>(textureWidth),
                                   static_cast<float>(textureHeight), 0.0f);

    // Calculate scale to fit text within texture
    float textWidth = measureTextWidth(text);
    float margin = static_cast<float>(textureWidth) * 0.1f;
    float availableWidth = static_cast<float>(textureWidth) - 2.0f * margin;
    float scale = availableWidth / textWidth;
    float textHeightVal = m_fontStack.fontAt(0)->getLineHeight() * scale;
    float yOffset = (static_cast<float>(textureHeight) - textHeightVal) * 0.5f;

    m_textShader.use();
    m_textShader.setMat4("u_projection", ortho);
    m_textShader.setMat4("u_model", glm::mat4(1.0f));

    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(m_vao);

    float cursorX = margin;
    float cursorY = yOffset + m_fontStack.fontAt(0)->getAscender() * scale;

    // Pe1 / L2 — glyphs grouped by font, one upload+draw per font. Same
    // per-vertex colour layout as the 2D / 3D paths so the shader matches.
    // L3 — decode + RTL-reorder into visual order before emission.
    // Capped like the 2D / 3D paths: a run past the VBO's size uploads nothing.
    const std::vector<uint32_t>& cps = toVisualCodepoints(text, MAX_GLYPHS_PER_CALL);
    std::vector<GlyphRun> runs;
    m_mruFont = nullptr;
    for (uint32_t cp : cps)
    {
        const FontStack::Hit hit = resolveGlyph(cp);
        const GlyphInfo& glyph = *hit.glyph;

        float xpos = cursorX + static_cast<float>(glyph.bearing.x) * scale;
        float ypos = cursorY - static_cast<float>(glyph.bearing.y) * scale;
        float w = static_cast<float>(glyph.size.x) * scale;
        float h = static_cast<float>(glyph.size.y) * scale;

        float u0 = glyph.atlasOffset.x;
        float v0 = glyph.atlasOffset.y;
        float u1 = u0 + glyph.atlasSize.x;
        float v1 = v0 + glyph.atlasSize.y;

        appendGlyphVerts(runVertsFor(runs, hit.font), xpos, ypos, w, h,
                         u0, v0, u1, v1, cursorY, 0.0f, glm::vec4(textColor, 1.0f));

        cursorX += static_cast<float>(glyph.advance) / 64.0f * scale;
    }

    {
        ScopedBlendState blendGuard{true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
        drawRuns(runs);
    }

    if (prevDepthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glDeleteFramebuffers(1, &fbo);

    // Wrap the GL texture in a Texture object
    // Note: We can't directly assign the texture ID to a Texture since it manages ownership.
    // Instead, read the pixels back and load into a Texture.
    std::vector<unsigned char> pixels(static_cast<size_t>(textureWidth) * static_cast<size_t>(textureHeight));
    glGetTextureImage(texId, 0, GL_RED, GL_UNSIGNED_BYTE,
                      static_cast<GLsizei>(pixels.size()), pixels.data());
    glDeleteTextures(1, &texId);

    auto texture = std::make_shared<Texture>();
    // The data is already in OpenGL orientation (bottom-up), so loadFromMemory will flip it
    // which means we need to pass it as top-down. Since the FBO renders top-down and GL
    // stores bottom-up, the glGetTexImage gives bottom-up data. loadFromMemory flips again,
    // which gives bottom-up (correct for GL). So we pass it directly.
    texture->loadFromMemory(pixels.data(), textureWidth, textureHeight, 1, true);

    Logger::debug("Text height map generated: \"" + text + "\" ("
        + std::to_string(textureWidth) + "x" + std::to_string(textureHeight)
        + (embossed ? ", embossed" : ", engraved") + ")");

    return texture;
}

Font& TextRenderer::getFont()
{
    return *m_fontStack.fontAt(0);
}

float TextRenderer::getTextHeight() const
{
    // Every font is drawn on the first one's baseline.
    float height = 0.0f;
    for (std::size_t i = 0; i < m_fontStack.fontCount(); ++i)
    {
        height = std::max(height, m_fontStack.fontAt(0)->getAscender()
                                      - m_fontStack.fontAt(i)->getDescender());
    }
    return height;
}

bool TextRenderer::isInitialized() const
{
    return m_initialized;
}

float TextRenderer::topForCenteredCaps(float centerY, float scale) const
{
    if (m_fontStack.fontCount() == 0)
    {
        return centerY;
    }
    const Font& font = *m_fontStack.fontAt(0);  // renderText2D's baseline font
    const float capHeight = font.hasGlyph('H')
        ? static_cast<float>(font.getGlyph('H').bearing.y)
        : font.getAscender() * 0.7f;
    return centerY + capHeight * scale * 0.5f - font.getAscender() * scale;
}

float TextRenderer::measureTextWidth(const std::string& text) const
{
    // Not initialized → empty stack; resolveGlyph would return a null Hit.
    // Match the pre-L2 graceful behaviour (zero width) rather than deref null.
    if (!m_initialized)
    {
        return 0.0f;
    }

    float width = 0.0f;
    m_mruFont = nullptr;
    for (size_t i = 0; i < text.size();)
    {
        const auto [cp, n] = utf8::decodeAt(text, i);
        i += static_cast<size_t>(n);
        if (isMissingMark(cp))
        {
            continue;
        }
        const FontStack::Hit hit = resolveGlyph(cp);
        width += static_cast<float>(hit.glyph->advance) / 64.0f;
    }
    return width;
}

float TextRenderer::scaleToFit(const std::string& text, float scale, float maxWidth) const
{
    const float width = measureTextWidth(text) * scale;
    if (maxWidth <= 0.0f || width <= maxWidth)
    {
        return scale;
    }
    return scale * maxWidth / width;
}

} // namespace Vestige
