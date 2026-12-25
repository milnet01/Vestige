// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file utf8.h
/// @brief Pure-function UTF-8 decoding for the text renderer (Phase 10
///        Localization, slice L1). No allocation on the hot decode path;
///        `decode()` is the convenience wrapper for random-access callers.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Vestige::utf8
{

/// @brief Decode result for one codepoint.
struct DecodeResult
{
    uint32_t codepoint;  // 0xFFFD on invalid sequence
    int      bytesRead;  // 1..4; always >= 1 so callers can advance
};

/// @brief Decode the codepoint at byte offset @p pos in @p s.
/// On invalid input, returns {0xFFFD (replacement char), 1}.
/// @pre pos < s.size().
DecodeResult decodeAt(std::string_view s, size_t pos);

/// @brief Decode an entire string into a codepoint vector.
/// Convenience wrapper around decodeAt for callers needing random access
/// (e.g. RTL reversal) rather than a stream-style walk.
std::vector<uint32_t> decode(std::string_view s);

/// @brief Encode a single codepoint into 1-4 bytes appended to @p out.
/// @return The number of bytes written. Codepoints > U+10FFFF (and UTF-16
///         surrogates U+D800..U+DFFF) are clamped to U+FFFD.
int encode(uint32_t codepoint, std::string& out);

/// @brief @p s cut to at most @p maxBytes bytes, at the end of a codepoint. A
///        cut inside one leaves bytes that are not UTF-8, which JSON refuses
///        to write.
std::string truncated(std::string s, size_t maxBytes);

/// @brief True iff @p cp is in the Hebrew block (U+0590..U+05FF) or the
///        Hebrew Presentation Forms block (U+FB1D..U+FB4F).
bool isHebrew(uint32_t cp);

/// @brief True iff @p cp is in the Greek block (U+0370..U+03FF) or Greek
///        Extended (U+1F00..U+1FFF) — polytonic glyphs live in the latter.
bool isGreek(uint32_t cp);

/// @brief True iff @p cp takes no room of its own on screen: an accent or
///        vowel point drawn on the letter before it (Hebrew points, Greek and
///        Latin accents written as separate characters, variation selectors),
///        or an invisible joiner or direction mark.
///
/// Covers the scripts the engine ships fonts for plus the general combining
/// blocks. It is not the full Unicode grapheme-cluster table.
bool isZeroWidthMark(uint32_t cp);

/// @brief Byte offset just past the displayed letter that starts at @p pos:
///        one codepoint and every zero-width mark after it. An invalid byte
///        counts as a letter of its own.
/// @pre pos < s.size().
size_t letterEnd(std::string_view s, size_t pos);

/// @brief How many letters a reader sees in @p s, marks not counted. This is
///        the length to use for a reading limit; `s.size()` counts bytes, and a
///        Greek or Hebrew letter is two or more of them.
size_t letterCount(std::string_view s);

} // namespace Vestige::utf8
