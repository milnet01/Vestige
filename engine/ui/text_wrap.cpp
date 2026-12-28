// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file text_wrap.cpp
/// @brief `wrapText` and `keepParagraphDirection` implementation.
#include "ui/text_wrap.h"
#include "utils/rtl.h"
#include "utils/utf8.h"

#include <utility>

namespace Vestige
{

namespace
{

/// @brief UTF-8 ellipsis ("…", U+2026).
constexpr const char* kEllipsis = "\xE2\x80\xA6";

/// @brief UTF-8 for the invisible marks U+200E and U+200F.
constexpr const char* kLeftToRightMark = "\xE2\x80\x8E";
constexpr const char* kRightToLeftMark = "\xE2\x80\x8F";

/// @brief Splits `text` on ASCII spaces, emitting each run of non-space
///        chars as one word. Empty inputs and runs are dropped.
std::vector<std::string> splitWords(const std::string& text)
{
    std::vector<std::string> words;
    std::string current;
    for (char c : text)
    {
        if (c != ' ')
        {
            current += c;
        }
        else if (!current.empty())
        {
            words.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty())
    {
        words.push_back(std::move(current));
    }
    return words;
}

/// @brief The byte length of the longest run of whole letters at the start of
///        `word` that fits, and at least its first letter.
std::size_t fittingPrefix(const std::string& word,
                          const std::function<bool(const std::string&)>& fits)
{
    std::size_t end = utf8::letterEnd(word, 0);
    while (end < word.size())
    {
        const std::size_t next = utf8::letterEnd(word, end);
        if (!fits(word.substr(0, next)))
        {
            break;
        }
        end = next;
    }
    return end;
}

void dropLastLetter(std::string& line)
{
    std::size_t start = 0;
    for (std::size_t end = 0; end < line.size();)
    {
        start = end;
        end = utf8::letterEnd(line, end);
    }
    line.erase(start);
}

/// @brief Appends the ellipsis, dropping as many letters as it needs to fit.
void endWithEllipsis(std::string& line, const std::function<bool(const std::string&)>& fits)
{
    while (!line.empty() && !fits(line + kEllipsis))
    {
        dropLastLetter(line);
        // No space before the ellipsis.
        while (!line.empty() && line.back() == ' ')
        {
            line.pop_back();
        }
    }
    line += kEllipsis;
}

} // namespace

std::vector<std::string> wrapText(const std::string& text,
                                  const std::function<bool(const std::string&)>& fits,
                                  std::size_t maxLines)
{
    std::vector<std::string> lines;
    if (maxLines == 0)
    {
        return lines;
    }

    std::string current;
    for (std::string& word : splitWords(text))
    {
        if (lines.size() > maxLines)
        {
            break;  // nothing after this is shown
        }
        if (!current.empty())
        {
            const std::string joined = current + ' ' + word;
            if (fits(joined))
            {
                current = joined;
                continue;
            }
            lines.push_back(std::move(current));
            current.clear();
        }
        while (lines.size() <= maxLines && !fits(word))
        {
            const std::size_t cut = fittingPrefix(word, fits);
            if (cut >= word.size())
            {
                break;  // one letter, and even that is too wide
            }
            lines.push_back(word.substr(0, cut));
            word.erase(0, cut);
        }
        current = std::move(word);
    }
    if (!current.empty())
    {
        lines.push_back(std::move(current));
    }

    if (lines.size() > maxLines)
    {
        lines.resize(maxLines);
        endWithEllipsis(lines.back(), fits);
    }
    return lines;
}

void keepParagraphDirection(std::vector<std::string>& lines, const std::string& paragraph)
{
    if (!rtl::textContainsRTL(paragraph))
    {
        return;
    }
    const bool rightToLeft = rtl::isRightToLeft(paragraph);
    for (std::string& line : lines)
    {
        if (rtl::isRightToLeft(line) != rightToLeft)
        {
            line.insert(0, rightToLeft ? kRightToLeftMark : kLeftToRightMark);
        }
    }
}

float lineStartX(const std::string& paragraph, float left, float boxWidth, float lineWidth)
{
    return rtl::isRightToLeft(paragraph) ? left + boxWidth - lineWidth : left;
}

} // namespace Vestige
