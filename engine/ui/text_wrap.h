// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file text_wrap.h
/// @brief Word wrap for text drawn by the UI: captions and toasts.
#pragma once

#include <cstddef>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Pass as `maxLines` to keep every word however many lines it takes.
inline constexpr std::size_t kUnlimitedLines = std::numeric_limits<std::size_t>::max();

/// @brief Splits @a text at spaces into lines that each satisfy @a fits, as
///        many words to a line as go.
///
/// A single word that does not fit is broken between letters, never inside one
/// or between a letter and its accents or vowel points. Every line holds at
/// least one letter, even one that does not fit.
///
/// More than @a maxLines lines are cut to that many, and the last ends in an
/// ellipsis, so a reader sees that something is missing. Text with no words,
/// or a @a maxLines of 0, gives no lines.
///
/// @param fits Whether a line may be this text, such as a measured width
///        against a box. A longer line must never fit where a shorter one
///        does not.
std::vector<std::string> wrapText(const std::string& text,
                                  const std::function<bool(const std::string&)>& fits,
                                  std::size_t maxLines);

/// @brief Makes every line of a wrapped paragraph read in the paragraph's
///        direction. Call it last, on the lines wrapText made of @a paragraph.
///
/// The renderer takes a line's direction from its first letter. A line of a
/// Hebrew paragraph that happens to start with a Latin word or hold only a
/// number, or the reverse, gets an invisible direction mark in front instead.
/// Lines of a paragraph without Hebrew are left as they are.
void keepParagraphDirection(std::vector<std::string>& lines, const std::string& paragraph);

/// @brief The x at which to draw one line of a wrapped paragraph in a box from
///        @a left, @a boxWidth wide: at the left edge, or for a paragraph read
///        right to left, so that the line ends at the right edge. The
///        paragraph decides, not the line, so its lines stand together.
///        Everything that draws wrapped text places its lines with this.
float lineStartX(const std::string& paragraph, float left, float boxWidth, float lineWidth);

} // namespace Vestige
