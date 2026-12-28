// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file font.cpp
/// @brief Font implementation using FreeType for glyph rasterization.
#include "renderer/font.h"
#include "profiler/run_inputs.h"
#include "core/logger.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <glad/gl.h>

#include <algorithm>
#include <vector>

namespace Vestige
{

Font::Font() = default;

Font::~Font()
{
    if (m_atlasTexture != 0)
    {
        glDeleteTextures(1, &m_atlasTexture);
    }
}

Font::Font(Font&& other) noexcept
    : m_glyphs(std::move(other.m_glyphs))
    , m_atlasTexture(other.m_atlasTexture)
    , m_atlasWidth(other.m_atlasWidth)
    , m_atlasHeight(other.m_atlasHeight)
    , m_lineHeight(other.m_lineHeight)
    , m_ascender(other.m_ascender)
    , m_descender(other.m_descender)
    , m_pixelSize(other.m_pixelSize)
    , m_fallbackGlyph(other.m_fallbackGlyph)
{
    other.m_atlasTexture = 0;
    other.m_atlasWidth = 0;
    other.m_atlasHeight = 0;
    other.m_lineHeight = 0.0f;
    other.m_ascender = 0.0f;
    other.m_descender = 0.0f;
    other.m_pixelSize = 0;
    other.m_fallbackGlyph = GlyphInfo{};
}

Font& Font::operator=(Font&& other) noexcept
{
    if (this != &other)
    {
        // Destroy own GPU resources
        if (m_atlasTexture != 0)
        {
            glDeleteTextures(1, &m_atlasTexture);
        }

        // Transfer all state
        m_glyphs = std::move(other.m_glyphs);
        m_atlasTexture = other.m_atlasTexture;
        m_atlasWidth = other.m_atlasWidth;
        m_atlasHeight = other.m_atlasHeight;
        m_lineHeight = other.m_lineHeight;
        m_ascender = other.m_ascender;
        m_descender = other.m_descender;
        m_pixelSize = other.m_pixelSize;
        m_fallbackGlyph = other.m_fallbackGlyph;

        // Zero the source
        other.m_atlasTexture = 0;
        other.m_atlasWidth = 0;
        other.m_atlasHeight = 0;
        other.m_lineHeight = 0.0f;
        other.m_ascender = 0.0f;
        other.m_descender = 0.0f;
        other.m_pixelSize = 0;
        other.m_fallbackGlyph = GlyphInfo{};
    }
    return *this;
}

bool Font::loadFromFile(const std::string& filePath, int pixelSize,
                        const std::vector<CodepointRange>& ranges)
{
    FT_Library ft;
    if (FT_Init_FreeType(&ft))
    {
        Logger::error("Failed to initialize FreeType");
        return false;
    }

    FT_Face face;
    noteRunInput(filePath);
    if (FT_New_Face(ft, filePath.c_str(), 0, &face))
    {
        Logger::error("Failed to load font: " + filePath);
        FT_Done_FreeType(ft);
        return false;
    }

    if (FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(pixelSize)))
    {
        Logger::error("Font has no size " + std::to_string(pixelSize) + " px: " + filePath);
        FT_Done_Face(face);
        FT_Done_FreeType(ft);
        return false;
    }

    // The atlas must fit the driver's texture limit; a glyph wider than the
    // atlas cannot be packed.
    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    if (maxTextureSize <= 0)
    {
        maxTextureSize = 2048;
    }
    const int maxAtlasWidth = std::min(2048, static_cast<int>(maxTextureSize));

    // Font metrics; stored only once nothing below can fail, so a failed
    // reload leaves the last load's metrics with its glyphs and atlas.
    const float ascender = static_cast<float>(face->size->metrics.ascender) / 64.0f;
    const float descender = static_cast<float>(face->size->metrics.descender) / 64.0f;
    const float lineHeight = static_cast<float>(face->size->metrics.height) / 64.0f;

    // First pass: rasterise every requested codepoint and size the atlas.
    int totalWidth = 0;
    int maxHeight = 0;

    struct GlyphBitmap
    {
        uint32_t codepoint;
        int width;
        int height;
        int bearingX;
        int bearingY;
        int advance;
        std::vector<unsigned char> buffer;
    };

    std::vector<GlyphBitmap> bitmaps;

    for (const auto& range : ranges)
    {
        for (uint32_t c = range.firstInclusive; c <= range.lastInclusive; ++c)
        {
            // Skip codepoints the face has no glyph for, so hasGlyph() means
            // "real glyph" rather than ".notdef box". FT_Load_Char on a missing
            // codepoint would otherwise insert the .notdef glyph silently.
            if (FT_Get_Char_Index(face, static_cast<FT_ULong>(c)) == 0)
            {
                continue;
            }

            // The outline, not a ready-made bitmap the file may carry.
            if (FT_Load_Char(face, static_cast<FT_ULong>(c), FT_LOAD_RENDER | FT_LOAD_NO_BITMAP))
            {
                Logger::warning("Failed to load glyph U+"
                                + std::to_string(c));
                continue;
            }

            if (static_cast<int>(face->glyph->bitmap.width) + 1 > maxAtlasWidth)
            {
                Logger::warning("Skipping glyph U+" + std::to_string(c)
                                + ": wider than the atlas");
                continue;
            }

            // A file with nothing but bitmaps still gives those, at one bit
            // or four bytes a pixel. The atlas holds one grey byte a pixel.
            const FT_Bitmap& source = face->glyph->bitmap;
            const bool hasPixels = source.buffer != nullptr && source.width > 0 && source.rows > 0;
            if (hasPixels && (source.pixel_mode != FT_PIXEL_MODE_GRAY
                              || source.pitch < static_cast<int>(source.width)))
            {
                Logger::warning("Skipping glyph U+" + std::to_string(c)
                                + ": not a grayscale bitmap");
                continue;
            }

            GlyphBitmap bmp;
            bmp.codepoint = c;
            bmp.width = static_cast<int>(face->glyph->bitmap.width);
            bmp.height = static_cast<int>(face->glyph->bitmap.rows);
            bmp.bearingX = face->glyph->bitmap_left;
            bmp.bearingY = face->glyph->bitmap_top;
            bmp.advance = static_cast<int>(face->glyph->advance.x);

            // Row by row: a row in the source may be padded.
            bmp.buffer.resize(static_cast<size_t>(bmp.width) * static_cast<size_t>(bmp.height));
            for (int y = 0; hasPixels && y < bmp.height; ++y)
            {
                std::copy_n(source.buffer + y * source.pitch, bmp.width,
                            bmp.buffer.begin() + y * bmp.width);
            }

            totalWidth += bmp.width + 1;  // +1 for padding
            maxHeight = std::max(maxHeight, bmp.height);

            bitmaps.push_back(std::move(bmp));
        }
    }

    FT_Done_Face(face);
    FT_Done_FreeType(ft);

    if (bitmaps.empty())
    {
        Logger::error("No glyphs loaded from font: " + filePath);
        return false;
    }

    // Shelf-packing: use a single row for simplicity (works well for ASCII)
    // Atlas width is clamped to max 2048, and rows wrap if needed
    int atlasWidth = std::min(totalWidth, maxAtlasWidth);
    int atlasHeight = 0;

    // Calculate needed height with row wrapping
    int curX = 0;
    int curY = 0;
    int rowHeight = maxHeight + 1;

    for (const auto& bmp : bitmaps)
    {
        if (curX + bmp.width + 1 > atlasWidth)
        {
            curX = 0;
            curY += rowHeight;
        }
        curX += bmp.width + 1;
    }
    atlasHeight = curY + rowHeight;

    // Checked before anything of the previous load is dropped.
    if (atlasHeight > maxTextureSize)
    {
        Logger::error("Font atlas would be " + std::to_string(atlasWidth) + "x"
                      + std::to_string(atlasHeight) + ", over the texture limit "
                      + std::to_string(maxTextureSize) + ": " + filePath);
        return false;
    }

    // Power-of-two is not required but can help
    m_atlasWidth = atlasWidth;
    m_atlasHeight = atlasHeight;
    m_pixelSize = pixelSize;
    m_ascender = ascender;
    m_descender = descender;
    m_lineHeight = lineHeight;

    // Create atlas pixel buffer (single-channel)
    std::vector<unsigned char> atlasData(
        static_cast<size_t>(atlasWidth) * static_cast<size_t>(atlasHeight), 0);

    // A reload replaces the last load: drop its glyphs and its atlas.
    m_glyphs.clear();
    m_fallbackGlyph = GlyphInfo{};
    if (m_atlasTexture != 0)
    {
        glDeleteTextures(1, &m_atlasTexture);
        m_atlasTexture = 0;
    }

    // Second pass: blit glyphs into atlas and record GlyphInfo
    curX = 0;
    curY = 0;

    for (const auto& bmp : bitmaps)
    {
        if (curX + bmp.width + 1 > atlasWidth)
        {
            curX = 0;
            curY += rowHeight;
        }

        // Blit glyph bitmap into atlas
        for (int y = 0; y < bmp.height; y++)
        {
            for (int x = 0; x < bmp.width; x++)
            {
                int atlasIdx = (curY + y) * atlasWidth + (curX + x);
                int bmpIdx = y * bmp.width + x;
                if (atlasIdx >= 0 && static_cast<size_t>(atlasIdx) < atlasData.size()
                    && bmpIdx >= 0 && static_cast<size_t>(bmpIdx) < bmp.buffer.size())
                {
                    atlasData[static_cast<size_t>(atlasIdx)] = bmp.buffer[static_cast<size_t>(bmpIdx)];
                }
            }
        }

        GlyphInfo info;
        info.atlasOffset = glm::vec2(
            static_cast<float>(curX) / static_cast<float>(atlasWidth),
            static_cast<float>(curY) / static_cast<float>(atlasHeight));
        info.atlasSize = glm::vec2(
            static_cast<float>(bmp.width) / static_cast<float>(atlasWidth),
            static_cast<float>(bmp.height) / static_cast<float>(atlasHeight));
        info.size = glm::ivec2(bmp.width, bmp.height);
        info.bearing = glm::ivec2(bmp.bearingX, bmp.bearingY);
        info.advance = bmp.advance;

        m_glyphs[bmp.codepoint] = info;

        curX += bmp.width + 1;
    }

    // Store '?' as fallback
    auto qIt = m_glyphs.find('?');
    if (qIt != m_glyphs.end())
    {
        m_fallbackGlyph = qIt->second;
    }

    // Upload atlas to GPU with DSA (single-channel GL_R8, immutable storage)
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);  // Byte-aligned rows

    glCreateTextures(GL_TEXTURE_2D, 1, &m_atlasTexture);

    glTextureParameteri(m_atlasTexture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_atlasTexture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_atlasTexture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_atlasTexture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTextureStorage2D(m_atlasTexture, 1, GL_R8, atlasWidth, atlasHeight);
    glTextureSubImage2D(m_atlasTexture, 0, 0, 0, atlasWidth, atlasHeight,
                        GL_RED, GL_UNSIGNED_BYTE, atlasData.data());

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);  // Restore default

    Logger::info("Font loaded: " + filePath + " (" + std::to_string(pixelSize)
        + "px, " + std::to_string(m_glyphs.size()) + " glyphs, atlas "
        + std::to_string(atlasWidth) + "x" + std::to_string(atlasHeight) + ")");

    return true;
}

const GlyphInfo& Font::getGlyph(uint32_t codepoint) const
{
    auto it = m_glyphs.find(codepoint);
    if (it != m_glyphs.end())
    {
        return it->second;
    }
    return m_fallbackGlyph;
}

bool Font::hasGlyph(uint32_t codepoint) const
{
    return m_glyphs.count(codepoint) != 0;
}

GLuint Font::getAtlasTextureId() const
{
    return m_atlasTexture;
}

int Font::getAtlasWidth() const
{
    return m_atlasWidth;
}

int Font::getAtlasHeight() const
{
    return m_atlasHeight;
}

float Font::getLineHeight() const
{
    return m_lineHeight;
}

float Font::getAscender() const
{
    return m_ascender;
}

float Font::getDescender() const
{
    return m_descender;
}

int Font::getPixelSize() const
{
    return m_pixelSize;
}

bool Font::isLoaded() const
{
    return m_atlasTexture != 0;
}

size_t Font::getGlyphCount() const
{
    return m_glyphs.size();
}

} // namespace Vestige
