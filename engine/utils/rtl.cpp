// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file rtl.cpp
/// @brief The Unicode Bidirectional Algorithm for one line of interface text.
///        Rule names (W1, N0, L2 ...) are those of UAX #9.
#include "utils/rtl.h"
#include "utils/utf8.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>

namespace Vestige::rtl
{
namespace
{

constexpr uint32_t kRightToLeftMark = 0x200Fu;

/// The character classes of UAX #9 (table 4) that this file tells apart.
enum class BidiClass : uint8_t
{
    L,    // left-to-right letter
    R,    // right-to-left letter
    EN,   // digit
    ES,   // plus or minus: part of a number between two digits
    ET,   // currency, percent and the like: part of the number it touches
    CS,   // comma, full stop, colon, slash: part of a number between two digits
    NSM,  // accent or vowel point
    BN,   // invisible, ignored
    S,    // tab or line break
    WS,   // space
    ON,   // any other neutral
};

struct ClassRange
{
    uint32_t first;
    uint32_t last;
    BidiClass type;
};

// Every range that is not L, for the scripts and symbols the engine's fonts
// can draw, in codepoint order. Checked before the Hebrew blocks, which are R
// where no row says otherwise.
constexpr ClassRange kClassRanges[] = {
    {0x0000u, 0x0008u, BidiClass::BN},
    {0x0009u, 0x000Bu, BidiClass::S},
    {0x000Cu, 0x000Cu, BidiClass::WS},
    {0x000Du, 0x000Du, BidiClass::S},
    {0x000Eu, 0x001Bu, BidiClass::BN},
    {0x001Cu, 0x001Fu, BidiClass::S},
    {0x0020u, 0x0020u, BidiClass::WS},
    {0x0021u, 0x0022u, BidiClass::ON},
    {0x0023u, 0x0025u, BidiClass::ET},  // # $ %
    {0x0026u, 0x002Au, BidiClass::ON},
    {0x002Bu, 0x002Bu, BidiClass::ES},  // +
    {0x002Cu, 0x002Cu, BidiClass::CS},  // ,
    {0x002Du, 0x002Du, BidiClass::ES},  // -
    {0x002Eu, 0x002Fu, BidiClass::CS},  // . /
    {0x0030u, 0x0039u, BidiClass::EN},
    {0x003Au, 0x003Au, BidiClass::CS},  // :
    {0x003Bu, 0x0040u, BidiClass::ON},
    {0x005Bu, 0x0060u, BidiClass::ON},
    {0x007Bu, 0x007Eu, BidiClass::ON},
    {0x007Fu, 0x0084u, BidiClass::BN},
    {0x0085u, 0x0085u, BidiClass::S},
    {0x0086u, 0x009Fu, BidiClass::BN},
    {0x00A0u, 0x00A0u, BidiClass::CS},  // no-break space
    {0x00A1u, 0x00A1u, BidiClass::ON},
    {0x00A2u, 0x00A5u, BidiClass::ET},  // currency
    {0x00A6u, 0x00A9u, BidiClass::ON},
    {0x00ABu, 0x00ACu, BidiClass::ON},
    {0x00ADu, 0x00ADu, BidiClass::BN},  // soft hyphen
    {0x00AEu, 0x00AFu, BidiClass::ON},
    {0x00B0u, 0x00B1u, BidiClass::ET},  // degree, plus-minus
    {0x00B2u, 0x00B3u, BidiClass::EN},
    {0x00B4u, 0x00B4u, BidiClass::ON},
    {0x00B6u, 0x00B8u, BidiClass::ON},
    {0x00B9u, 0x00B9u, BidiClass::EN},
    {0x00BBu, 0x00BFu, BidiClass::ON},
    {0x00D7u, 0x00D7u, BidiClass::ON},  // multiplication sign
    {0x00F7u, 0x00F7u, BidiClass::ON},
    {0x02B9u, 0x02BAu, BidiClass::ON},
    {0x02C2u, 0x02CFu, BidiClass::ON},
    {0x02D2u, 0x02DFu, BidiClass::ON},
    {0x02E5u, 0x02EDu, BidiClass::ON},
    {0x02EFu, 0x02FFu, BidiClass::ON},
    {0x0300u, 0x036Fu, BidiClass::NSM},
    {0x0374u, 0x0375u, BidiClass::ON},
    {0x037Eu, 0x037Eu, BidiClass::ON},
    {0x0384u, 0x0385u, BidiClass::ON},
    {0x0387u, 0x0387u, BidiClass::ON},
    {0x03F6u, 0x03F6u, BidiClass::ON},
    {0x0483u, 0x0489u, BidiClass::NSM},
    {0x0591u, 0x05BDu, BidiClass::NSM},
    {0x05BFu, 0x05BFu, BidiClass::NSM},
    {0x05C1u, 0x05C2u, BidiClass::NSM},
    {0x05C4u, 0x05C5u, BidiClass::NSM},
    {0x05C7u, 0x05C7u, BidiClass::NSM},
    {0x1AB0u, 0x1AFFu, BidiClass::NSM},
    {0x1DC0u, 0x1DFFu, BidiClass::NSM},
    {0x1FBDu, 0x1FBDu, BidiClass::ON},
    {0x1FBFu, 0x1FC1u, BidiClass::ON},
    {0x1FCDu, 0x1FCFu, BidiClass::ON},
    {0x1FDDu, 0x1FDFu, BidiClass::ON},
    {0x1FEDu, 0x1FEFu, BidiClass::ON},
    {0x1FFDu, 0x1FFEu, BidiClass::ON},
    {0x2000u, 0x200Au, BidiClass::WS},
    {0x200Bu, 0x200Du, BidiClass::BN},
    {kRightToLeftMark, kRightToLeftMark, BidiClass::R},
    {0x2010u, 0x2027u, BidiClass::ON},  // dashes, quotes, ellipsis
    {0x2028u, 0x2028u, BidiClass::WS},
    {0x2029u, 0x2029u, BidiClass::S},
    {0x202Au, 0x202Eu, BidiClass::BN},  // embeddings and overrides
    {0x202Fu, 0x202Fu, BidiClass::CS},
    {0x2030u, 0x2034u, BidiClass::ET},
    {0x2035u, 0x2043u, BidiClass::ON},
    {0x2044u, 0x2044u, BidiClass::CS},
    {0x2045u, 0x205Eu, BidiClass::ON},
    {0x205Fu, 0x205Fu, BidiClass::WS},
    {0x2060u, 0x206Fu, BidiClass::BN},  // word joiner, isolates
    {0x2070u, 0x2070u, BidiClass::EN},
    {0x2074u, 0x2079u, BidiClass::EN},
    {0x207Au, 0x207Bu, BidiClass::ES},
    {0x207Cu, 0x207Eu, BidiClass::ON},
    {0x2080u, 0x2089u, BidiClass::EN},
    {0x208Au, 0x208Bu, BidiClass::ES},
    {0x208Cu, 0x208Eu, BidiClass::ON},
    {0x20A0u, 0x20CFu, BidiClass::ET},  // currency
    {0x20D0u, 0x20FFu, BidiClass::NSM},
    {0x2116u, 0x2116u, BidiClass::ON},
    {0x2122u, 0x2122u, BidiClass::ON},
    {0x2190u, 0x2211u, BidiClass::ON},  // arrows
    {0x2212u, 0x2212u, BidiClass::ES},  // minus sign
    {0x2213u, 0x2213u, BidiClass::ET},
    {0x2214u, 0x2335u, BidiClass::ON},
    {0x237Bu, 0x2394u, BidiClass::ON},
    {0x2396u, 0x2429u, BidiClass::ON},
    {0x2460u, 0x2487u, BidiClass::ON},
    {0x2488u, 0x249Bu, BidiClass::EN},
    {0x24EAu, 0x26ABu, BidiClass::ON},  // shapes and symbols
    {0x26ADu, 0x27FFu, BidiClass::ON},
    {0x3000u, 0x3000u, BidiClass::WS},
    {0xFB1Eu, 0xFB1Eu, BidiClass::NSM},
    {0xFB29u, 0xFB29u, BidiClass::ES},  // Hebrew letter-form plus sign
    {0xFE00u, 0xFE0Fu, BidiClass::NSM},
    {0xFE20u, 0xFE2Fu, BidiClass::NSM},
    {0xFEFFu, 0xFEFFu, BidiClass::BN},
    {0xFFFDu, 0xFFFDu, BidiClass::ON},
    {0x1F300u, 0x1FAFFu, BidiClass::ON},  // pictographs
};

BidiClass classOf(uint32_t cp)
{
    const auto* row = std::lower_bound(
        std::begin(kClassRanges), std::end(kClassRanges), cp,
        [](const ClassRange& range, uint32_t value) { return range.last < value; });
    if (row != std::end(kClassRanges) && cp >= row->first)
    {
        return row->type;
    }
    return utf8::isHebrew(cp) ? BidiClass::R : BidiClass::L;
}

/// The closing bracket for @p cp, or 0 when it opens nothing.
uint32_t closingBracketFor(uint32_t cp)
{
    switch (cp)
    {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        default:  return 0;
    }
}

bool isClosingBracket(uint32_t cp)
{
    return cp == ')' || cp == ']' || cp == '}';
}

/// @p cp as drawn right to left (L4), or @p cp itself.
uint32_t mirrored(uint32_t cp)
{
    static constexpr uint32_t kPairs[][2] = {
        {'(', ')'}, {'[', ']'}, {'{', '}'}, {'<', '>'},
        {0x00ABu, 0x00BBu},  // double angle quotation marks
        {0x2039u, 0x203Au},  // single angle quotation marks
        {0x2264u, 0x2265u},  // less-than or equal, greater-than or equal
    };
    for (const auto& pair : kPairs)
    {
        if (cp == pair[0])
        {
            return pair[1];
        }
        if (cp == pair[1])
        {
            return pair[0];
        }
    }
    return cp;
}

bool isRtlCodepoint(uint32_t cp)
{
    return utf8::isHebrew(cp) || cp == kRightToLeftMark;
}

/// One character that takes part in the rules; the BN ones do not.
struct Item
{
    std::size_t index;    // where it is in the line
    BidiClass   original; // its class before any rule ran
    BidiClass   type;     // its class as the rules have left it
};

/// P2-P3: the direction of the first letter, else left to right.
BidiClass baseDirection(const std::vector<Item>& items)
{
    for (const Item& item : items)
    {
        if (item.type == BidiClass::L || item.type == BidiClass::R)
        {
            return item.type;
        }
    }
    return BidiClass::L;
}

/// W1-W7: accents take the class of their letter, and the signs and
/// separators of a number become part of it.
void resolveWeakTypes(std::vector<Item>& items, BidiClass base)
{
    // W1. W2 and W3 are about Arabic only.
    BidiClass previous = base;
    for (Item& item : items)
    {
        if (item.type == BidiClass::NSM)
        {
            item.type = previous;
        }
        previous = item.type;
    }

    // W4: one sign or separator between two digits.
    for (std::size_t i = 1; i + 1 < items.size(); ++i)
    {
        const bool joins = items[i].type == BidiClass::ES || items[i].type == BidiClass::CS;
        if (joins && items[i - 1].type == BidiClass::EN && items[i + 1].type == BidiClass::EN)
        {
            items[i].type = BidiClass::EN;
        }
    }

    // W5 and W6: a run of ET touching a number joins it; what is left over is
    // an ordinary neutral.
    for (std::size_t i = 0; i < items.size();)
    {
        if (items[i].type == BidiClass::ET)
        {
            std::size_t end = i;
            while (end < items.size() && items[end].type == BidiClass::ET)
            {
                ++end;
            }
            const bool touchesNumber = (i > 0 && items[i - 1].type == BidiClass::EN)
                || (end < items.size() && items[end].type == BidiClass::EN);
            for (; i < end; ++i)
            {
                items[i].type = touchesNumber ? BidiClass::EN : BidiClass::ON;
            }
            continue;
        }
        if (items[i].type == BidiClass::ES || items[i].type == BidiClass::CS)
        {
            items[i].type = BidiClass::ON;
        }
        ++i;
    }

    // W7: a number after a Latin word belongs to it.
    BidiClass lastLetter = base;
    for (Item& item : items)
    {
        if (item.type == BidiClass::L || item.type == BidiClass::R)
        {
            lastLetter = item.type;
        }
        else if (item.type == BidiClass::EN && lastLetter == BidiClass::L)
        {
            item.type = BidiClass::L;
        }
    }
}

/// The direction a resolved character pulls neutrals beside it towards: L, R
/// (numbers count as R), or ON when it is a neutral itself.
BidiClass pullOf(BidiClass type)
{
    switch (type)
    {
        case BidiClass::L:  return BidiClass::L;
        case BidiClass::R:
        case BidiClass::EN: return BidiClass::R;
        default:            return BidiClass::ON;
    }
}

/// Gives the bracket at @p at, and any accents on it, @p direction.
void setBracket(std::vector<Item>& items, std::size_t at, BidiClass direction)
{
    items[at].type = direction;
    for (std::size_t i = at + 1; i < items.size() && items[i].original == BidiClass::NSM; ++i)
    {
        items[i].type = direction;
    }
}

/// N0: both brackets of a pair get one direction, from the text inside them
/// and, failing that, the text before them.
void resolveBrackets(const std::vector<uint32_t>& cps, std::vector<Item>& items,
                     std::vector<std::size_t>& closerOf, BidiClass base)
{
    // BD16: pair the brackets up. The rule itself sets the depth of 63 and
    // says to pair nothing more once it is passed.
    constexpr std::size_t kUnpaired = 0;  // no closer can be the first item
    constexpr std::size_t kMaxDepth = 63;
    std::array<std::size_t, kMaxDepth> open{};
    std::size_t depth = 0;
    closerOf.assign(items.size(), kUnpaired);
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        if (items[i].type != BidiClass::ON)
        {
            continue;
        }
        const uint32_t cp = cps[items[i].index];
        if (closingBracketFor(cp) != 0)
        {
            if (depth == kMaxDepth)
            {
                break;
            }
            open[depth++] = i;
        }
        else if (isClosingBracket(cp))
        {
            for (std::size_t d = depth; d > 0; --d)
            {
                if (closingBracketFor(cps[items[open[d - 1]].index]) == cp)
                {
                    closerOf[open[d - 1]] = i;
                    depth = d - 1;
                    break;
                }
            }
        }
    }

    BidiClass before = base;  // the last letter or number before the bracket
    for (std::size_t opener = 0; opener < items.size(); ++opener)
    {
        const std::size_t closer = closerOf[opener];
        if (closer != kUnpaired)
        {
            bool holdsBase = false;
            bool holdsOther = false;
            for (std::size_t i = opener + 1; i < closer && !holdsBase; ++i)
            {
                const BidiClass pull = pullOf(items[i].type);
                holdsBase = pull == base;
                holdsOther = holdsOther || (pull != base && pull != BidiClass::ON);
            }
            if (holdsBase || holdsOther)
            {
                // Text of the other direction only: that direction when the
                // text before the bracket has it too, else the base (N0 c).
                const BidiClass direction = holdsBase ? base : before;
                setBracket(items, opener, direction);
                setBracket(items, closer, direction);
            }
        }
        const BidiClass pull = pullOf(items[opener].type);
        if (pull != BidiClass::ON)
        {
            before = pull;
        }
    }
}

/// N1-N2: neutrals between two characters of one direction take it; any
/// others take the base direction.
void resolveNeutrals(std::vector<Item>& items, BidiClass base)
{
    BidiClass before = base;
    for (std::size_t i = 0; i < items.size();)
    {
        const BidiClass pull = pullOf(items[i].type);
        if (pull != BidiClass::ON)
        {
            before = pull;
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < items.size() && pullOf(items[end].type) == BidiClass::ON)
        {
            ++end;
        }
        const BidiClass after = end < items.size() ? pullOf(items[end].type) : base;
        for (; i < end; ++i)
        {
            items[i].type = before == after ? before : base;
        }
    }
}

/// I1-I2: odd levels are drawn right to left, even ones left to right.
uint8_t levelOf(BidiClass type, uint8_t baseLevel)
{
    if (type == BidiClass::R)
    {
        return 1;
    }
    return type == BidiClass::EN ? uint8_t{2} : static_cast<uint8_t>(baseLevel * 2);
}

/// L1: spaces at the end of the line, or before a tab, go to the side the
/// line ends on.
void resetTrailingSpaces(const std::vector<uint32_t>& cps, std::vector<uint8_t>& levels,
                         uint8_t baseLevel)
{
    bool trailing = true;
    for (std::size_t i = cps.size(); i-- > 0;)
    {
        const BidiClass type = classOf(cps[i]);
        if (type == BidiClass::S)
        {
            trailing = true;
        }
        else if (type != BidiClass::WS && type != BidiClass::BN)
        {
            trailing = false;
        }
        if (trailing)
        {
            levels[i] = baseLevel;
        }
    }
}

} // namespace

void toVisualOrderInPlace(std::vector<uint32_t>& cps)
{
    if (!containsRTL(cps))
    {
        return;
    }

    // Kept between calls, so a line drawn every frame allocates only once.
    thread_local std::vector<Item> items;
    thread_local std::vector<std::size_t> closerOf;
    thread_local std::vector<uint8_t> levels;

    items.clear();
    for (std::size_t i = 0; i < cps.size(); ++i)
    {
        const BidiClass type = classOf(cps[i]);
        if (type != BidiClass::BN)
        {
            items.push_back({i, type, type});
        }
    }

    const BidiClass base = baseDirection(items);
    const uint8_t baseLevel = base == BidiClass::R ? 1 : 0;
    resolveWeakTypes(items, base);
    resolveBrackets(cps, items, closerOf, base);
    resolveNeutrals(items, base);

    // An ignored character goes along with the one before it.
    levels.assign(cps.size(), baseLevel);
    std::size_t next = 0;
    for (std::size_t i = 0; i < cps.size(); ++i)
    {
        if (next < items.size() && items[next].index == i)
        {
            levels[i] = levelOf(items[next].type, baseLevel);
            ++next;
        }
        else if (i > 0)
        {
            levels[i] = levels[i - 1];
        }
    }
    resetTrailingSpaces(cps, levels, baseLevel);

    for (std::size_t i = 0; i < cps.size(); ++i)
    {
        if (levels[i] % 2 == 1)
        {
            cps[i] = mirrored(cps[i]);
        }
    }

    // L2: reverse each stretch of level 2, then each of level 1 and up. The
    // second pass turns the first one's stretches the right way round again.
    for (const uint8_t level : {uint8_t{2}, uint8_t{1}})
    {
        for (std::size_t i = 0; i < cps.size();)
        {
            std::size_t end = i;
            while (end < cps.size() && levels[end] >= level)
            {
                ++end;
            }
            std::reverse(cps.begin() + static_cast<std::ptrdiff_t>(i),
                         cps.begin() + static_cast<std::ptrdiff_t>(end));
            i = std::max(end, i + 1);
        }
    }
}

std::vector<uint32_t> toVisualOrder(const std::vector<uint32_t>& logical)
{
    std::vector<uint32_t> out = logical;
    toVisualOrderInPlace(out);
    return out;
}

bool containsRTL(const std::vector<uint32_t>& cps)
{
    return std::any_of(cps.begin(), cps.end(), isRtlCodepoint);
}

bool textContainsRTL(std::string_view text)
{
    for (std::size_t pos = 0; pos < text.size();)
    {
        const utf8::DecodeResult next = utf8::decodeAt(text, pos);
        if (isRtlCodepoint(next.codepoint))
        {
            return true;
        }
        pos += static_cast<std::size_t>(next.bytesRead);
    }
    return false;
}

bool isRightToLeft(std::string_view text)
{
    for (std::size_t pos = 0; pos < text.size();)
    {
        const utf8::DecodeResult next = utf8::decodeAt(text, pos);
        const BidiClass type = classOf(next.codepoint);
        if (type == BidiClass::L || type == BidiClass::R)
        {
            return type == BidiClass::R;
        }
        pos += static_cast<std::size_t>(next.bytesRead);
    }
    return false;
}

} // namespace Vestige::rtl
