// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file load_guard.h
/// @brief Keeps what a file library throws inside the loader that called it.
#pragma once

#include "core/logger.h"

#include <exception>
#include <functional>
#include <string>

namespace Vestige
{

/// @brief For tests: called with the file's path at the start of every guarded
///        load, so a test can throw there and see that the loader is guarded.
///        Empty in the engine. Set it only while no load runs.
inline std::function<void(const std::string&)> g_guardedLoadProbe;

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
        if (g_guardedLoadProbe)
        {
            g_guardedLoadProbe(path);
        }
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
