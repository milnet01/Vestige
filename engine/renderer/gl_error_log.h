// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gl_error_log.h
/// @brief Drains pending GL errors and logs each code, so a release build
///        does not lose them (the debug-output callback is debug-only).
#pragma once

#include "core/logger.h"

#include <cstdio>
#include <string>

namespace Vestige
{

/// @brief Calls @a getError until it returns 0 (GL_NO_ERROR), logging each code.
/// @param where Short description of the step that was running.
/// @param getError Callable returning the next pending error code (glGetError).
/// @return How many errors were drained.
template <typename GetError>
int logAndDrainGlErrors(const char* where, GetError getError)
{
    int drained = 0;
    for (unsigned code = getError(); code != 0; code = getError())
    {
        ++drained;
        char hex[16];
        std::snprintf(hex, sizeof(hex), "0x%04X", code);
        Logger::warning(std::string("GL error ") + hex + " during " + where);
    }
    return drained;
}

} // namespace Vestige
