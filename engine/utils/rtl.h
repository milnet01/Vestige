// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file rtl.h
/// @brief Puts one line of text that holds Hebrew into the order it is drawn
///        in, left to right, by the Unicode Bidirectional Algorithm (UAX #9,
///        https://www.unicode.org/reports/tr9/).
///
/// Covers what a line of interface text needs: the base direction from the
/// first letter (P2-P3), numbers (W1-W7), brackets and other neutrals (N0-N2),
/// the reordering itself (L1-L2) and mirrored brackets (L4).
///
/// Left out: the explicit embedding, override and isolate characters, which
/// are ignored, and Arabic, which also needs letter shaping. To set a line's
/// direction by hand, start it with U+200F (right to left) or U+200E (left to
/// right); both are invisible.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace Vestige::rtl
{

/// @brief The codepoints of one line, as typed (@p logical), in the order they
///        are drawn from left to right.
///
/// - A line for which containsRTL is false comes back unchanged.
/// - The line's first letter sets its base direction. In a Hebrew-first line
///   the first word is on the right and closing punctuation on the left;
///   Latin words and numbers inside it still read left to right.
/// - A bracket drawn right to left becomes its mirror image, so it still
///   encloses its text.
/// - A vowel point comes directly before its Hebrew letter: the Hebrew face
///   draws a point from the left edge of the letter it belongs to.
///
/// Wrap long text into lines before calling this, never after.
std::vector<uint32_t> toVisualOrder(const std::vector<uint32_t>& logical);

/// @brief In-place form of toVisualOrder, for the text renderer, which calls it
///        for every string it draws. A line without Hebrew costs one scan; the
///        working memory for the rest is kept between calls.
void toVisualOrderInPlace(std::vector<uint32_t>& cps);

/// @brief True iff @p cps holds a Hebrew character or the invisible
///        right-to-left mark U+200F.
bool containsRTL(const std::vector<uint32_t>& cps);

/// @brief The same for UTF-8 text.
bool textContainsRTL(std::string_view text);

/// @brief True iff the first letter of @p text, or a direction mark before it,
///        is right to left. This is the base direction toVisualOrder uses.
bool isRightToLeft(std::string_view text);

} // namespace Vestige::rtl
