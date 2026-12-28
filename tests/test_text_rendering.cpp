// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_text_rendering.cpp
/// @brief Tests for text rendering subsystem (Font, GlyphInfo, TextRenderer).
#include <gtest/gtest.h>
#include "renderer/font.h"
#include "renderer/font_stack.h"
#include "renderer/text_renderer.h"
#include "utils/utf8.h"
#include "core/logger.h"

#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "test_helpers.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

using namespace Vestige;

// =============================================================================
// GlyphInfo structure
// =============================================================================

TEST(TextRendering, GlyphInfoDefaultValues)
{
    GlyphInfo glyph;
    EXPECT_EQ(glyph.atlasOffset, glm::vec2(0.0f));
    EXPECT_EQ(glyph.atlasSize, glm::vec2(0.0f));
    EXPECT_EQ(glyph.size, glm::ivec2(0));
    EXPECT_EQ(glyph.bearing, glm::ivec2(0));
    EXPECT_EQ(glyph.advance, 0);
}

// =============================================================================
// Font (without GL context — tests design expectations)
// =============================================================================

TEST(TextRendering, FontDefaultNotLoaded)
{
    Font font;
    EXPECT_FALSE(font.isLoaded());
    EXPECT_EQ(font.getGlyphCount(), 0u);
    EXPECT_EQ(font.getPixelSize(), 0);
}

TEST(TextRendering, FontLoadNonexistentFails)
{
    Font font;
    // Without a GL context, this will fail (can't create textures)
    // But it should not crash
    bool result = font.loadFromFile("nonexistent_font.ttf", 24);
    EXPECT_FALSE(result);
}

TEST(TextRendering, FontFallbackGlyphReturned)
{
    Font font;
    // Before loading, fallback glyph should be returned for any character
    const GlyphInfo& glyph = font.getGlyph(static_cast<uint32_t>('A'));
    // Should be the default-constructed fallback
    EXPECT_EQ(glyph.advance, 0);
}

// =============================================================================
// Phase 10 Localization L1 — codepoint Font API (headless parts)
// =============================================================================

TEST(TextRendering, GlyphInfoEqualityIsFieldwise)
{
    GlyphInfo a;
    GlyphInfo b;
    EXPECT_TRUE(a == b);   // two default glyphs compare equal
    EXPECT_FALSE(a != b);

    b.advance = 1;
    EXPECT_FALSE(a == b);  // a single differing field breaks equality
    EXPECT_TRUE(a != b);

    GlyphInfo c;
    c.bearing = glm::ivec2(3, -2);
    EXPECT_NE(a, c);
}

TEST(TextRendering, HasGlyphFalseOnUnloadedFont)
{
    Font font;
    // No glyphs rasterised yet — hasGlyph is false for everything, including
    // the char-shim path. getGlyph still returns the fallback (no crash).
    EXPECT_FALSE(font.hasGlyph(static_cast<uint32_t>('A')));
    EXPECT_FALSE(font.hasGlyph(0x05D0));  // Hebrew aleph
}

// Ad-hoc timing probe (design § 1 / § 8: each pre-L6 slice records a
// lightweight baseline for the work it adds; L6 test 23 supersedes it as the
// pinned HUD-pass gate). Non-gating — it asserts only correctness of the walk,
// and records the decode time as a gtest property rather than failing a budget.
TEST(TextRendering, Utf8DecodeWalkProbe_L1)
{
    // ~800-codepoint mixed-script workload, mirroring the § 9 HUD estimate.
    std::string sample;
    for (int i = 0; i < 100; ++i)
    {
        sample += "Holy ";          // Latin
        sample += "\xCE\x91\xCF\x81";  // Greek Α ρ
        sample += "\xD7\xA9\xD7\x9C";  // Hebrew ש ל
    }

    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<uint32_t> cps = utf8::decode(sample);
    const auto t1 = std::chrono::steady_clock::now();

    // 100 reps * (5 ASCII "Holy " + 2 Greek + 2 Hebrew) = 900 codepoints.
    EXPECT_EQ(cps.size(), 900u);

    const double us =
        std::chrono::duration<double, std::micro>(t1 - t0).count();
    RecordProperty("utf8_decode_us_900cp", static_cast<int>(us));
}

// =============================================================================
// TextRenderer (without GL context)
// =============================================================================

TEST(TextRendering, TextRendererDefaultNotInitialized)
{
    TextRenderer renderer;
    EXPECT_FALSE(renderer.isInitialized());
}

TEST(TextRendering, TextRendererInitWithBadFontFails)
{
    TextRenderer renderer;
    bool result = renderer.initialize("bad_font.ttf", "bad_path");
    EXPECT_FALSE(result);
    EXPECT_FALSE(renderer.isInitialized());
}

TEST(TextRendering, MeasureEmptyStringIsZero)
{
    TextRenderer renderer;
    // Not initialized, but measureTextWidth should handle gracefully
    float width = renderer.measureTextWidth("");
    EXPECT_FLOAT_EQ(width, 0.0f);
    // L2 — a NON-empty string before init must also be safe (empty font stack
    // would otherwise deref a null Hit::glyph). Pins the m_initialized guard.
    EXPECT_FLOAT_EQ(renderer.measureTextWidth("Hello"), 0.0f);
}

TEST(TextRendering, RenderText2DNoOpWhenNotInitialized)
{
    TextRenderer renderer;
    // Should not crash when called before initialization
    renderer.renderText2D("Hello", 10.0f, 10.0f, 1.0f, glm::vec3(1.0f), 800, 600);
}

TEST(TextRendering, RenderText3DNoOpWhenNotInitialized)
{
    TextRenderer renderer;
    renderer.renderText3D("Hello", glm::mat4(1.0f), 1.0f, glm::vec3(1.0f),
                           glm::mat4(1.0f), glm::mat4(1.0f));
}

TEST(TextRendering, GenerateHeightMapNullWhenNotInitialized)
{
    TextRenderer renderer;
    auto tex = renderer.generateTextHeightMap("HOLY", 512, 512, true);
    EXPECT_EQ(tex, nullptr);
}

// =============================================================================
// Phase 10.9 Slice 18 Ts1 cleanup: dropped the previous "documented
// behavior" trio (LineHeightIsPositive, AscenderGreaterThanDescender,
// ASCIIRangeIs95Printable) — each was a tautology on a local literal,
// not a SUT assertion. Font-metric properties are pinned at engine
// launch when a GL context is available.
//
// Phase 10.9 Pe1 — TextRenderer batch state machine
//
// The batched-draw path collapses ~18 per-string HUD draws into one upload +
// draw at `endBatch2D`. The full upload + draw needs a GL context (so it's
// runtime-verified at engine launch per the project's `test_gpu_cloth_simulator.cpp`
// precedent), but the begin / end state machine is testable headlessly.
// =============================================================================

TEST(TextRendering, BatchStartsClosed_Pe1)
{
    TextRenderer renderer;
    EXPECT_FALSE(renderer.isBatching());
}

TEST(TextRendering, BeginBatchOnUninitializedIsNoOp_Pe1)
{
    TextRenderer renderer;
    // Renderer is uninitialised — beginBatch2D must not flip to batching
    // because the underlying VBO doesn't exist.
    renderer.beginBatch2D(800, 600);
    EXPECT_FALSE(renderer.isBatching());
}

TEST(TextRendering, EndBatchOnUninitializedIsNoOp_Pe1)
{
    TextRenderer renderer;
    // Closing a batch that was never opened (or that the uninitialised
    // beginBatch2D rejected) must not crash.
    renderer.endBatch2D();
    EXPECT_FALSE(renderer.isBatching());
}

TEST(TextRendering, RenderText2DInBatchIsSafeWhenUninitialised_Pe1)
{
    TextRenderer renderer;
    renderer.beginBatch2D(800, 600);
    // Both immediate and oblique paths should no-op safely.
    renderer.renderText2D("HP: 100", 10.0f, 10.0f, 1.0f,
                          glm::vec3(1.0f), 800, 600);
    renderer.renderText2DOblique("Quote", 20.0f, 20.0f, 1.0f,
                                  glm::vec3(0.5f), 800, 600);
    renderer.endBatch2D();
    EXPECT_FALSE(renderer.isBatching());
}

// =============================================================================
// Phase 10 Localization L1 — Font codepoint API under a real GL context.
// Loading a TTF needs a GL context for the atlas texture, so these run under
// GLTestFixture (skips when no display — see gl_test_fixture.h). Mirrors the
// design's § 8 test 5 (Font.AsciiBackwardCompat) + the ranges-API exercise.
// =============================================================================

namespace
{
std::string arimoPath()
{
    return std::string(VESTIGE_FONT_DIR) + "/arimo.ttf";
}

std::string frankRuhlPath()
{
    return std::string(VESTIGE_FONT_DIR) + "/frank_ruhl_libre.ttf";
}

// Asset root = parent of the fonts dir; TextRenderer::initialize appends
// "/shaders/text.{vert,frag}.glsl" to this.
std::string assetRoot()
{
    return std::string(VESTIGE_FONT_DIR) + "/..";
}

// Count non-fallback glyphs a font carries within an inclusive codepoint range.
int countGlyphsInRange(const Font& font, uint32_t first, uint32_t last)
{
    int n = 0;
    for (uint32_t cp = first; cp <= last; ++cp)
    {
        if (font.hasGlyph(cp)) ++n;
    }
    return n;
}
}  // namespace

class FontGLTest : public ::Vestige::Test::GLTestFixture
{
};

// Test 5 — the default (two-arg) load is byte-identical to an explicit
// ASCII_RANGE load, and 'A' is a real glyph. Pins the L1 back-compat claim:
// the codepoint migration did not change what the ASCII path produces.
TEST_F(FontGLTest, AsciiBackwardCompat)
{
    Font defaultLoad;
    ASSERT_TRUE(defaultLoad.loadFromFile(arimoPath(), 48));
    ASSERT_TRUE(defaultLoad.isLoaded());

    Font explicitAscii;
    ASSERT_TRUE(explicitAscii.loadFromFile(arimoPath(), 48, ASCII_RANGE));

    // Default range == ASCII_RANGE: same glyph count and same 'A' geometry.
    EXPECT_EQ(defaultLoad.getGlyphCount(), explicitAscii.getGlyphCount());
    EXPECT_EQ(defaultLoad.getGlyph(static_cast<uint32_t>('A')),
              explicitAscii.getGlyph(static_cast<uint32_t>('A')));

    // 'A' is a real (non-fallback) glyph with sane metrics.
    EXPECT_TRUE(defaultLoad.hasGlyph(static_cast<uint32_t>('A')));
    const GlyphInfo& a = defaultLoad.getGlyph(static_cast<uint32_t>('A'));
    EXPECT_GT(a.advance, 0);
    EXPECT_GT(a.size.x, 0);
}

// A pixel size that needs an atlas taller than GL_MAX_TEXTURE_SIZE is refused
// instead of reporting success with a texture that has no storage.
TEST_F(FontGLTest, AtlasTallerThanTextureLimitFailsTheLoad)
{
    GLint maxTex = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTex);
    ASSERT_GT(maxTex, 0);

    // About one glyph a row, and none wider than a row: a wider one is left out,
    // which is what a size of maxTex / 10 did on a card that allows 32768.
    // 82 capitals, each about 0.7 * PIXEL_SIZE tall, pass 100000 pixels.
    constexpr int PIXEL_SIZE = 1900;
    const std::vector<CodepointRange> capitals = {{'A', 'Z'}, {0x0391, 0x03A9}, {0x0410, 0x042F}};
    ASSERT_LT(maxTex, 82 * PIXEL_SIZE / 2) << "this card needs more letters to go over its limit";
    Font font;
    EXPECT_FALSE(font.loadFromFile(arimoPath(), PIXEL_SIZE, capitals));
    EXPECT_FALSE(font.isLoaded());
}

// Range scoping — an ASCII-only load must NOT carry Hebrew/Greek glyphs.
// A bitmap font stores one bit a pixel, so a glyph is far fewer bytes than its
// width times its height. Reading it as grayscale ran past its end.
TEST_F(FontGLTest, AOneBitFontIsRefusedAndNotReadPastItsEnd_1620)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_one_bit_" + Vestige::Testing::vestigeTestStamp() + ".bdf");
    {
        std::ofstream bdf(path);
        bdf << "STARTFONT 2.1\nFONT -test-onebit-medium-r-normal--16-160-75-75-c-160-iso10646-1\n"
               "SIZE 16 75 75\nFONTBOUNDINGBOX 16 16 0 0\nSTARTPROPERTIES 5\nPIXEL_SIZE 16\n"
               "FONT_ASCENT 16\nFONT_DESCENT 0\nCHARSET_REGISTRY \"ISO10646\"\n"
               "CHARSET_ENCODING \"1\"\nENDPROPERTIES\nCHARS 1\nSTARTCHAR A\nENCODING 65\n"
               "SWIDTH 1000 0\nDWIDTH 16 0\nBBX 16 16 0 0\nBITMAP\n";
        for (int row = 0; row < 16; ++row)
        {
            bdf << "FFFF\n";
        }
        bdf << "ENDCHAR\nENDFONT\n";
    }

    Logger::clearEntries();
    Font font;
    EXPECT_FALSE(font.loadFromFile(path.string(), 16));
    EXPECT_FALSE(font.isLoaded());
    const auto entries = Logger::getEntries();
    EXPECT_TRUE(std::any_of(entries.begin(), entries.end(), [](const LogEntry& entry)
        { return entry.message.find("U+65: not a grayscale bitmap") != std::string::npos; }))
        << "the glyph did not get as far as its bitmap";
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

TEST_F(FontGLTest, AsciiLoadExcludesNonAsciiCodepoints)
{
    Font font;
    ASSERT_TRUE(font.loadFromFile(arimoPath(), 48, ASCII_RANGE));
    EXPECT_FALSE(font.hasGlyph(0x05D0));  // Hebrew aleph — not requested
    EXPECT_FALSE(font.hasGlyph(0x0391));  // Greek capital alpha — not requested
}

// 3D_E-0874 lane-05: loading a Font again replaces the first load. Its glyphs
// must go, and its atlas texture must be freed, not leaked.
TEST_F(FontGLTest, ReloadReplacesGlyphsAndFreesTheOldAtlas)
{
    Font font;
    ASSERT_TRUE(font.loadFromFile(arimoPath(), 48, ASCII_RANGE));
    const GLuint firstAtlas = font.getAtlasTextureId();
    ASSERT_TRUE(font.loadFromFile(arimoPath(), 48, GREEK_RANGES));
    EXPECT_FALSE(font.hasGlyph(static_cast<uint32_t>('A'))) << "ASCII glyph kept from the first load";
    EXPECT_TRUE(font.hasGlyph(0x0391));
    // The driver may hand the freed name straight to the new atlas.
    EXPECT_TRUE(font.getAtlasTextureId() == firstAtlas || !glIsTexture(firstAtlas))
        << "the first atlas was leaked";
}

// 3D_E-1287 (C-505): a reload that fails keeps the metrics of the load that
// worked, so they still match the glyphs and atlas that load left behind.
TEST_F(FontGLTest, FailedReloadKeepsTheMetricsOfTheLastLoad)
{
    Font font;
    ASSERT_TRUE(font.loadFromFile(arimoPath(), 24, ASCII_RANGE));
    const float ascender = font.getAscender();
    const float descender = font.getDescender();
    const float lineHeight = font.getLineHeight();

    // Arimo has no glyph in this Private Use Area block, so the reload loads
    // nothing and fails, at a pixel size whose metrics would all differ.
    const std::vector<CodepointRange> noGlyphs = {{0xE000, 0xE00F}};
    ASSERT_FALSE(font.loadFromFile(arimoPath(), 96, noGlyphs));

    EXPECT_EQ(font.getPixelSize(), 24);
    EXPECT_FLOAT_EQ(font.getAscender(), ascender);
    EXPECT_FLOAT_EQ(font.getDescender(), descender);
    EXPECT_FLOAT_EQ(font.getLineHeight(), lineHeight);
    EXPECT_TRUE(font.hasGlyph(static_cast<uint32_t>('A')));
}

// The new `ranges` parameter loads beyond ASCII — Greek from Arimo.
// (Full per-script coverage counts are pinned by the L2 test 6/7 once the
// dedicated Hebrew face is in tree; here we only prove the L1 API works.)
TEST_F(FontGLTest, LoadsGreekRange)
{
    Font font;
    ASSERT_TRUE(font.loadFromFile(arimoPath(), 48, GREEK_RANGES));
    EXPECT_TRUE(font.hasGlyph(0x0391));   // Greek capital alpha
    EXPECT_TRUE(font.hasGlyph(0x03C9));   // Greek small omega
    EXPECT_FALSE(font.hasGlyph(static_cast<uint32_t>('A')));  // ASCII not requested
    EXPECT_GE(font.getGlyphCount(), 100u);
}

// =============================================================================
// Phase 10 Localization L2 — FontStack + bundled Frank Ruhl Libre Hebrew face
// =============================================================================

// Test 6 — the bundled Hebrew face carries the full Hebrew alphabet, and Arimo
// carries the Greek block. Pins the per-script glyph coverage of the default
// stack's two fonts.
TEST_F(FontGLTest, LoadsHebrewRangeFromFrankRuhlLibre)
{
    Font hebrew;
    ASSERT_TRUE(hebrew.loadFromFile(frankRuhlPath(), 48, HEBREW_RANGE));
    // 22 base letters + 5 final forms = 27 floor (forces the finals present).
    EXPECT_GE(countGlyphsInRange(hebrew, 0x0590, 0x05FF), 27);
    EXPECT_TRUE(hebrew.hasGlyph(0x05D0));  // aleph
    EXPECT_TRUE(hebrew.hasGlyph(0x05EA));  // tav

    Font greek;
    ASSERT_TRUE(greek.loadFromFile(arimoPath(), 48, GREEK_RANGES));
    EXPECT_GE(countGlyphsInRange(greek, 0x0370, 0x1FFF), 120);
}

// Test 7 — the default 2-font stack routes each script to its own font, each
// returning a real (non-fallback) glyph from a distinct Font*.
TEST_F(FontGLTest, FontStackRoutesLatinAndHebrewToDistinctFonts)
{
    auto latinGreek = std::make_shared<Font>();
    ASSERT_TRUE(latinGreek->loadFromFile(arimoPath(), 48, ASCII_RANGE));
    auto hebrew = std::make_shared<Font>();
    ASSERT_TRUE(hebrew->loadFromFile(frankRuhlPath(), 48, HEBREW_RANGE));

    FontStack stack;
    stack.addFont(latinGreek);
    stack.addFont(hebrew);

    FontStack::Hit latinHit = stack.lookup(static_cast<uint32_t>('A'));
    FontStack::Hit hebrewHit = stack.lookup(0x05D0);  // aleph

    EXPECT_EQ(latinHit.font, latinGreek.get());
    EXPECT_EQ(hebrewHit.font, hebrew.get());
    EXPECT_NE(latinHit.font, hebrewHit.font);
    // Both are real glyphs (non-zero advance, not the fallback box).
    EXPECT_GT(latinHit.glyph->advance, 0);
    EXPECT_GT(hebrewHit.glyph->advance, 0);
}

// Test 8 — an unmapped codepoint returns the first font's fallback '?' glyph,
// with a non-null font, never a crash (pins § 6 deferral 3 + the miss contract).
TEST_F(FontGLTest, FontStackMissingCodepointReturnsFallback)
{
    auto latinGreek = std::make_shared<Font>();
    ASSERT_TRUE(latinGreek->loadFromFile(arimoPath(), 48, ASCII_RANGE));
    auto hebrew = std::make_shared<Font>();
    ASSERT_TRUE(hebrew->loadFromFile(frankRuhlPath(), 48, HEBREW_RANGE));

    FontStack stack;
    stack.addFont(latinGreek);
    stack.addFont(hebrew);

    FontStack::Hit miss = stack.lookup(0x4E2D);  // Chinese — covered by neither

    ASSERT_NE(miss.font, nullptr);
    EXPECT_EQ(miss.font, latinGreek.get());  // first font in the stack
    ASSERT_NE(miss.glyph, nullptr);
    // The fallback is a copy of the '?' glyph (font.cpp populates m_fallbackGlyph
    // from '?'), so getGlyph on a miss equals getGlyph('?').
    EXPECT_EQ(*miss.glyph, latinGreek->getGlyph(static_cast<uint32_t>('?')));
}

// Test 9 — the TextRenderer's one-element MRU cache short-circuits the stack
// walk on a pure-script string: FontStack::lookup is hit exactly once (the
// first glyph), zero additional times for the remaining same-font glyphs.
TEST_F(FontGLTest, MruCacheSkipsStackWalk)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(arimoPath(), assetRoot(), 48));

    const std::string latin(1000, 'A');  // 1000-glyph pure-Latin string
    tr.getFontStack().resetLookupCalls();
    {
        // The first glDrawArrays makes the llvmpipe software rasterizer (CI's
        // headless GL) JIT-compile pipe-state it never frees — a known
        // third-party process-lifetime allocation, not a Vestige leak. Bracket
        // the draw so LeakSanitizer doesn't flag it (same idiom as
        // shader_parity_helpers.cpp; see tests/lsan_guard.h + engine
        // CMakeLists.txt § "Debug sanitizers").
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        tr.renderText2D(latin, 10.0f, 10.0f, 1.0f, glm::vec3(1.0f), 1920, 1080);
    }

    // First glyph warms the MRU (1 lookup); the next 999 reuse the cached font.
    EXPECT_EQ(tr.getFontStack().lookupCalls(), 1u);
}

// 3D_E-0874 lane-05 (text_renderer.cpp generateTextHeightMap): the height-map
// path had no glyph cap, so text longer than the VBO's 8192 glyphs overflowed
// glNamedBufferSubData (GL_INVALID_VALUE) and drew nothing. It now stops at
// the per-call cap the 2D and 3D paths use.
TEST_F(FontGLTest, HeightMapOfOverlongTextRaisesNoGlError)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(arimoPath(), assetRoot(), 48));
    while (glGetError() != GL_NO_ERROR) {}

    const std::string overlong(9000, 'A');  // past the 8192-glyph VBO
    std::shared_ptr<Texture> tex;
    {
        // First draw on llvmpipe allocates JIT state it never frees.
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        tex = tr.generateTextHeightMap(overlong, 256, 64, false);
    }
    EXPECT_NE(tex, nullptr);
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
}

// An initialised renderer, so the empty-text check is what returns null.
TEST_F(FontGLTest, HeightMapNullForEmptyString)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(arimoPath(), assetRoot(), 48));
    EXPECT_EQ(tr.generateTextHeightMap("", 512, 512, true), nullptr);
}

// The interface font loads no combining accents. A Greek word whose accents are
// separate characters must measure and draw as the bare letters, not with a "?"
// after each accented one.
TEST_F(FontGLTest, AccentsNoFontHasTakeNoRoomAndDrawNothing)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(std::string(VESTIGE_FONT_DIR) + "/inter_tight.ttf", assetRoot(), 48));
    const std::string bare = "λογος";
    std::string accented;
    for (std::size_t i = 0; i < bare.size(); i += 2)  // two bytes a letter
    {
        accented += bare.substr(i, 2);
        utf8::encode(0x0301, accented);  // combining acute
        utf8::encode(0x0313, accented);  // combining smooth breathing
    }
    ASSERT_FALSE(tr.getFontStack().fontAt(0)->hasGlyph(0x0301));
    EXPECT_FLOAT_EQ(tr.measureTextWidth(accented), tr.measureTextWidth(bare));

    // renderText2D, renderText3D and the height map share one glyph list, and
    // the height map hands its pixels back.
    const auto pixelsOf = [&tr](const std::string& text)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        const std::shared_ptr<Texture> map = tr.generateTextHeightMap(text, 256, 64);
        std::vector<unsigned char> px(256u * 64u, 0);
        if (map != nullptr)
        {
            glGetTextureImage(map->getId(), 0, GL_RED, GL_UNSIGNED_BYTE,
                              static_cast<GLsizei>(px.size()), px.data());
        }
        return px;
    };
    const std::vector<unsigned char> expected = pixelsOf(bare);
    ASSERT_GT(std::count(expected.begin(), expected.end(), 255), 0)
        << "the word itself did not draw";
    EXPECT_EQ(pixelsOf(accented), expected);
}

// A direction mark at the start of a line is invisible and takes no room, but
// the line is drawn in its direction.
TEST_F(FontGLTest, DirectionMarkTurnsTheLineAndDrawsNothing)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(std::string(VESTIGE_FONT_DIR) + "/inter_tight.ttf", assetRoot(), 48));
    const auto pixelsOf = [&tr](const std::string& text)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        const std::shared_ptr<Texture> map = tr.generateTextHeightMap(text, 256, 64);
        std::vector<unsigned char> px(256u * 64u, 0);
        if (map != nullptr)
        {
            glGetTextureImage(map->getId(), 0, GL_RED, GL_UNSIGNED_BYTE,
                              static_cast<GLsizei>(px.size()), px.data());
        }
        return px;
    };
    const std::string marked = "\xE2\x80\x8F" "FXAA.";
    EXPECT_FLOAT_EQ(tr.measureTextWidth(marked), tr.measureTextWidth("FXAA."));
    ASSERT_NE(pixelsOf(".FXAA"), pixelsOf("FXAA."));
    EXPECT_EQ(pixelsOf(marked), pixelsOf(".FXAA"));
}

// A Hebrew vowel point the font does have is drawn, over its letter: it takes
// no room of its own.
TEST_F(FontGLTest, HebrewVowelPointsTakeNoRoom)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(std::string(VESTIGE_FONT_DIR) + "/inter_tight.ttf", assetRoot(), 48));
    ASSERT_EQ(tr.getFontStack().fontCount(), 2u);
    const std::string shin = "ש";
    for (const std::uint32_t point : {0x05B0u, 0x05B4u, 0x05B7u, 0x05B8u, 0x05B9u, 0x05BCu, 0x05C1u})
    {
        EXPECT_TRUE(tr.getFontStack().fontAt(1)->hasGlyph(point)) << point;
        std::string pointed = shin;
        utf8::encode(point, pointed);
        EXPECT_FLOAT_EQ(tr.measureTextWidth(pointed), tr.measureTextWidth(shin)) << point;
    }
}

// 3D_E-0874 lane-05: the height map draws into its own framebuffer, then must
// hand back the caller's framebuffer, viewport, clear colour, depth test and
// blending as they were.
TEST_F(FontGLTest, HeightMapLeavesTheCallersGlStateAsItWas)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(arimoPath(), assetRoot(), 48));

    GLuint callerFbo = 0;
    glCreateFramebuffers(1, &callerFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, callerFbo);
    glViewport(7, 9, 33, 21);
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    std::shared_ptr<Texture> tex;
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        tex = tr.generateTextHeightMap("HOLY", 64, 32, true);
    }
    ASSERT_NE(tex, nullptr);

    GLint fbo = 0;
    GLint viewport[4] = {0, 0, 0, 0};
    GLfloat clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    GLint blendSrc = 0;
    GLint blendDst = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrc);
    glGetIntegerv(GL_BLEND_DST_RGB, &blendDst);
    EXPECT_EQ(static_cast<GLuint>(fbo), callerFbo);
    EXPECT_EQ(viewport[0], 7);
    EXPECT_EQ(viewport[1], 9);
    EXPECT_EQ(viewport[2], 33);
    EXPECT_EQ(viewport[3], 21);
    EXPECT_FLOAT_EQ(clear[0], 0.25f);
    EXPECT_FLOAT_EQ(clear[2], 0.75f);
    EXPECT_FALSE(glIsEnabled(GL_DEPTH_TEST));
    EXPECT_TRUE(glIsEnabled(GL_BLEND));
    EXPECT_EQ(blendSrc, GL_ONE);
    EXPECT_EQ(blendDst, GL_ONE);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &callerFbo);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

// 3D_E-1285 (C-256): each draw saved only the RGB blend factors and put them
// back with glBlendFunc, which also overwrote the caller's alpha factors;
// renderText3D did not put the factors back at all. Every path must leave a
// glBlendFuncSeparate state, and the enable bit, as it found them.
namespace
{
void setCallerBlendState()
{
    glDisable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ZERO, GL_ZERO, GL_ONE);
}

void expectCallerBlendState(const char* path)
{
    GLint srcRgb = 0;
    GLint dstRgb = 0;
    GLint srcAlpha = 0;
    GLint dstAlpha = 0;
    glGetIntegerv(GL_BLEND_SRC_RGB, &srcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &dstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
    EXPECT_FALSE(glIsEnabled(GL_BLEND)) << path;
    EXPECT_EQ(srcRgb, GL_ONE) << path;
    EXPECT_EQ(dstRgb, GL_ZERO) << path;
    EXPECT_EQ(srcAlpha, GL_ZERO) << path;
    EXPECT_EQ(dstAlpha, GL_ONE) << path;
}
}  // namespace

TEST_F(FontGLTest, EveryDrawPathKeepsTheCallersSeparateBlendFactors)
{
    TextRenderer tr;
    ASSERT_TRUE(tr.initialize(arimoPath(), assetRoot(), 48));
    Vestige::Test::ScopedLeakCheckDisable noLeakCheck;  // llvmpipe's first-draw state

    setCallerBlendState();
    tr.renderText2D("Hello", 10.0f, 40.0f, 1.0f, glm::vec3(1.0f), 640, 480);
    expectCallerBlendState("renderText2D");

    setCallerBlendState();
    tr.beginBatch2D(640, 480);
    tr.renderText2D("Batched", 10.0f, 80.0f, 1.0f, glm::vec3(1.0f), 640, 480);
    tr.endBatch2D();
    expectCallerBlendState("endBatch2D");

    setCallerBlendState();
    tr.renderText3D("World", glm::mat4(1.0f), 1.0f, glm::vec3(1.0f),
                    glm::mat4(1.0f), glm::mat4(1.0f));
    expectCallerBlendState("renderText3D");

    setCallerBlendState();
    ASSERT_NE(tr.generateTextHeightMap("Height", 128, 64), nullptr);
    expectCallerBlendState("generateTextHeightMap");

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
