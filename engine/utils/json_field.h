// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file json_field.h
/// @brief Reads the fields of a scene, prefab or material file. A field with an
///        unusable value keeps its default and is named in a warning.
///
/// People edit these files by hand, so one wrong field must not cost the user
/// the rest of the file. JsonNumber::valueOr throws on a wrong type instead;
/// use it where the caller refuses the whole file.
#pragma once

#include "utils/json_number.h"

#include <nlohmann/json.hpp>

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

/// @brief `obj[key]` as a T; @a fallback when it is missing. A value of the
///        wrong type, or a number T cannot hold, warns and gives @a fallback.
template <typename T>
T readOr(const nlohmann::json& obj, const char* key, T fallback)
{
    const auto it = obj.find(key);
    if (it == obj.end())
    {
        return fallback;
    }
    T out = fallback;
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
        static_assert(std::is_same_v<T, std::string>, "JsonField::readOr: unsupported type");
        if (it->is_string())
        {
            out = it->template get<std::string>();
            usable = true;
        }
    }
    if (!usable)
    {
        warnUnusable(key);
        return fallback;
    }
    return out;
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

/// @brief The array at @a key, or an empty one. A value that is no array warns.
const nlohmann::json& arrayAt(const nlohmann::json& obj, const char* key);

} // namespace Vestige::JsonField
