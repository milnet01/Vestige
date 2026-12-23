// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file json_string.h
/// @brief Reads of JSON strings that never throw.
#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace Vestige::JsonString
{

/// @brief `obj[key]` when it is a string, else @a fallback. nlohmann's
///        `value()` throws on another type, which a hand-edited or hostile
///        scene file can hold.
inline std::string valueOr(const nlohmann::json& obj, const char* key,
                           const std::string& fallback)
{
    const auto it = obj.find(key);
    return (it != obj.end() && it->is_string()) ? it->get<std::string>() : fallback;
}

} // namespace Vestige::JsonString
