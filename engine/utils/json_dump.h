// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file json_dump.h
/// @brief Turning JSON into text without throwing on a damaged name.
#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace Vestige::JsonDump
{

/// @brief @p json as text, @p indent spaces per level. JSON holds only UTF-8
///        and nlohmann's `dump()` throws on anything else, but a name can come
///        from a file system that allows any bytes: each bad byte is written
///        as U+FFFD, so the rest of the user's work still saves.
inline std::string toText(const nlohmann::json& json, int indent)
{
    return json.dump(indent, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace Vestige::JsonDump
