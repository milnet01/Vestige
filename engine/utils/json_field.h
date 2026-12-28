// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file json_field.h
/// @brief Reads the fields of a scene, prefab or material file. Every value it
///        replaces, by the default or the nearest limit, is named in a warning.
///
/// People edit these files by hand, so one wrong field must not cost the user
/// the rest of the file. JsonNumber::valueOr throws on a wrong type instead;
/// use it where the caller refuses the whole file.
#pragma once

#include "utils/json_number.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>

namespace Vestige::JsonField
{

/// @brief Says what is being read, for the warnings below, and counts them.
///
/// Belongs to the thread that made it and must live on the stack. Scopes nest:
/// a warning names the innermost, and each one's count includes those inside it.
class Scope
{
public:
    explicit Scope(std::string what);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    /// @brief Changes what the warnings from here on name.
    void rename(std::string what) { m_what = std::move(what); }

    /// @brief Warnings since this scope began, those of ended inner ones included.
    int warnings() const { return m_warnings; }

private:
    friend void warn(const std::string& problem);

    std::string m_what;
    int m_warnings = 0;
    Scope* m_outer;
};

/// @brief Logs @a problem with what the current Scope names, and counts it there.
void warn(const std::string& problem);

/// @brief Warns that the value at @a key cannot be used.
void warnUnusable(const char* key);

/// @brief Warns that the number at @a key is outside its limits.
void warnLimited(const char* key);

/// @brief Warns that @a key holds @a name, a name of no value there is, when
///        @a used, the name of the value taken for it, differs.
void checkName(const char* key, const std::string& name, const std::string& used);

/// @brief Reads `obj[key]` into @a out. False, with @a out unchanged, when it is
///        missing, or of the wrong type or a number T cannot hold, which warns.
template <typename T>
bool readInto(const nlohmann::json& obj, const char* key, T& out)
{
    const auto it = obj.find(key);
    if (it == obj.end())
    {
        return false;
    }
    bool usable = false;
    if constexpr (std::is_same_v<T, float>)
    {
        usable = JsonNumber::toFloat(*it, out);
    }
    else if constexpr (std::is_same_v<T, bool>)
    {
        if (it->is_boolean())
        {
            out = it->template get<bool>();
            usable = true;
        }
    }
    else if constexpr (std::is_integral_v<T>)
    {
        usable = JsonNumber::toInt(*it, out);
    }
    else
    {
        static_assert(std::is_same_v<T, std::string>, "JsonField::readInto: unsupported type");
        if (it->is_string())
        {
            out = it->template get<std::string>();
            usable = true;
        }
    }
    if (!usable)
    {
        warnUnusable(key);
    }
    return usable;
}

/// @brief `obj[key]` as a T; @a fallback when it is missing or, with a warning,
///        when readInto cannot use it.
template <typename T>
T readOr(const nlohmann::json& obj, const char* key, T fallback)
{
    readInto(obj, key, fallback);
    return fallback;
}

/// @brief As readOr, kept from @a low to @a high. A number in the file outside
///        them warns and becomes the nearest one.
template <typename T>
T readInRange(const nlohmann::json& obj, const char* key, T fallback, T low, T high)
{
    T value = fallback;
    if (readInto(obj, key, value) && (value < low || value > high))
    {
        warnLimited(key);
    }
    return std::clamp(value, low, high);
}

/// @brief An enum saved as its number, from 0 to @a last. Any other number warns
///        and gives @a fallback.
template <typename E>
E readEnumOr(const nlohmann::json& obj, const char* key, E fallback, int last)
{
    int value = 0;
    if (!readInto(obj, key, value))
    {
        return fallback;
    }
    if (value < 0 || value > last)
    {
        warnUnusable(key);
        return fallback;
    }
    return static_cast<E>(value);
}

/// @brief The vector at @a key; @a fallback when it is missing. Anything but an
///        array that starts with enough usable numbers warns and gives @a fallback.
template <typename Vec>
Vec readVecOr(const nlohmann::json& obj, const char* key, const Vec& fallback)
{
    const auto it = obj.find(key);
    if (it == obj.end())
    {
        return fallback;
    }
    Vec out = fallback;
    bool usable = it->is_array() && it->size() >= static_cast<size_t>(Vec::length());
    for (int i = 0; usable && i < Vec::length(); ++i)
    {
        usable = JsonNumber::toFloat((*it)[static_cast<size_t>(i)], out[i]);
    }
    if (!usable)
    {
        warnUnusable(key);
        return fallback;
    }
    return out;
}

/// @brief As readVecOr, each number kept from @a low to @a high. A vector with one
///        outside them warns.
template <typename Vec>
Vec readVecInRange(const nlohmann::json& obj, const char* key, const Vec& fallback,
                   float low, float high)
{
    Vec out = readVecOr(obj, key, fallback);
    bool limited = false;
    for (int i = 0; i < Vec::length(); ++i)
    {
        limited = limited || out[i] < low || out[i] > high;
        out[i] = std::clamp(out[i], low, high);
    }
    if (limited)
    {
        warnLimited(key);
    }
    return out;
}

/// @brief The array at @a key, or an empty one. A value that is no array warns.
const nlohmann::json& arrayAt(const nlohmann::json& obj, const char* key);

} // namespace Vestige::JsonField
