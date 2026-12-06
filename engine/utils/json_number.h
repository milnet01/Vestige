// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file json_number.h
/// @brief Range-checked reads of JSON numbers.
///
/// A JSON number is stored as a double. Narrowing one that is out of range to
/// float or int is undefined behaviour, so every read from a file goes
/// through these helpers: they check the double first and report a bad value
/// instead of converting it.
#pragma once

#include <nlohmann/json.hpp>

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace Vestige::JsonNumber
{

/// @brief Reads @a v as a float. False when it is not a number, or is not
///        finite, or does not fit a float.
inline bool toFloat(const nlohmann::json& v, float& out)
{
    if (!v.is_number())
    {
        return false;
    }
    const double d = v.get<double>();
    if (!std::isfinite(d) || std::fabs(d) > static_cast<double>(FLT_MAX))
    {
        return false;
    }
    out = static_cast<float>(d);
    return true;
}

/// @brief Reads @a v as an integer type T (a fractional part is dropped).
///        False when it is not a number or does not fit T.
template <typename T>
bool toInt(const nlohmann::json& v, T& out)
{
    static_assert(std::is_integral_v<T> && !std::is_same_v<T, bool>);
    if (!v.is_number())
    {
        return false;
    }
    if (v.is_number_integer())
    {
        if (v.is_number_unsigned())
        {
            const std::uint64_t u = v.get<std::uint64_t>();
            if (u > static_cast<std::uint64_t>(std::numeric_limits<T>::max()))
            {
                return false;
            }
            out = static_cast<T>(u);
            return true;
        }
        const std::int64_t i = v.get<std::int64_t>();
        if (i < static_cast<std::int64_t>(std::numeric_limits<T>::min())
            || (i > 0 && static_cast<std::uint64_t>(i)
                             > static_cast<std::uint64_t>(std::numeric_limits<T>::max())))
        {
            return false;
        }
        out = static_cast<T>(i);
        return true;
    }
    const double d = v.get<double>();
    // The bounds are powers of two (or their negatives), exact in a double.
    constexpr double kLow = static_cast<double>(std::numeric_limits<T>::min());
    constexpr double kHighExclusive = static_cast<double>(std::numeric_limits<T>::max()) + 1.0;
    if (!std::isfinite(d) || d < kLow || d >= kHighExclusive)
    {
        return false;
    }
    out = static_cast<T>(d);
    return true;
}

/// @brief `obj[key]` as a T, or @a fallback when @a obj is not an object, the
///        key is missing, or a number is out of range. A value of the wrong
///        type throws, as `value()` does. Float and
///        integer T are range-checked; any other T is read as nlohmann's
///        `value()` does.
template <typename T>
T valueOr(const nlohmann::json& obj, const char* key, T fallback)
{
    if (!obj.is_object())
    {
        return fallback;
    }
    const auto it = obj.find(key);
    if (it == obj.end())
    {
        return fallback;
    }
    if constexpr (std::is_same_v<T, float> || (std::is_integral_v<T> && !std::is_same_v<T, bool>))
    {
        if (!it->is_number())
        {
            // A wrong type throws, as `value()` does; callers rely on it.
            return obj.value(key, fallback);
        }
        T out = fallback;
        bool ok = false;
        if constexpr (std::is_same_v<T, float>)
        {
            ok = toFloat(*it, out);
        }
        else
        {
            ok = toInt(*it, out);
        }
        return ok ? out : fallback;
    }
    else
    {
        return obj.value(key, fallback);
    }
}

} // namespace Vestige::JsonNumber
