// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file load_guard.h
/// @brief Keeps what a file library throws inside the loader that called it.
#pragma once

#include "core/logger.h"

#include <exception>
#include <string>

namespace Vestige
{

/// @brief Runs @a load, which reads the file @a path. When it throws, the file
///        is refused: an error in the log, and an empty result (false or null).
///
/// The model and picture libraries throw on some damaged files, and any loader
/// can run out of memory. Uncaught, that would end the engine, and with it
/// whatever the user has not saved.
/// @param what What the file is, for the log: "Model" or "Texture".
template <typename Load>
auto loadOrRefuse(const char* what, const std::string& path, Load load) -> decltype(load())
{
    try
    {
        return load();
    }
    catch (const std::exception& error)
    {
        Logger::error(std::string(what) + " file refused, reading it failed ("
            + error.what() + "): " + Logger::fileNameForLog(path));
        return {};
    }
}

} // namespace Vestige
