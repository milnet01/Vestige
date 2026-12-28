// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file parse_number.h
/// @brief Reads one number from the text of a data file or a formula.
#pragma once

#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>
#include <system_error>

namespace Vestige
{

/// @brief Reads @a text, the whole of it, as a decimal number.
///
/// Refuses trailing text ("1.5abc"), nan, inf and a number too large for a
/// float. A number too small for a float, such as 1e-46, reads as the nearest
/// float, which may be 0. The decimal separator is a point in every locale.
/// @return False, with @a out untouched, when @a text is refused.
inline bool parseFiniteFloat(const std::string& text, float& out)
{
    const char* first = text.data();
    const char* const last = text.data() + text.size();
    if (last - first > 1 && first[0] == '+' && first[1] != '-')
    {
        ++first;  // from_chars takes no plus sign
    }
    double value = 0.0;
    const auto [end, error] = std::from_chars(first, last, value);
    if (first == last || end != last)
    {
        return false;
    }
    if (error == std::errc::result_out_of_range)
    {
        // from_chars does not say on which side. A stream reads a number too
        // small for a double as 0, and fails on one too large.
        std::istringstream stream{std::string(first, last)};
        stream.imbue(std::locale::classic());
        if (!(stream >> value))
        {
            return false;
        }
    }
    else if (error != std::errc{})
    {
        return false;
    }
    // Checked as a float: the largest one, written with nine digits, reads as
    // a little more than itself.
    const float nearest = static_cast<float>(value);
    if (!std::isfinite(nearest))
    {
        return false;
    }
    out = nearest;
    return true;
}

} // namespace Vestige
