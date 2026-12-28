// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file load_notice.h
/// @brief What the editor shows when a prefab or material preset loaded with
///        values it could not use.
#pragma once

#include <string>

namespace Vestige
{

/// @brief Seconds a load notice stays up: long enough to read two sentences.
constexpr float LOAD_NOTICE_SECONDS = 8.0f;

/// @brief The notice for @a what, such as "Prefab 'lamp'"; empty when
///        @a replacedValues is 0.
inline std::string loadNotice(const std::string& what, int replacedValues)
{
    if (replacedValues <= 0)
    {
        return {};
    }
    return what + " loaded, but " + std::to_string(replacedValues)
         + (replacedValues == 1 ? " value" : " values")
         + " could not be used.\nThe Console names "
         + (replacedValues == 1 ? "it" : "them") + " and what was used instead.";
}

} // namespace Vestige
