// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "utils/json_size_cap.h"
#include "profiler/run_inputs.h"

#include <exception>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "core/logger.h"

namespace Vestige::JsonSizeCap
{
    namespace
    {
        struct TooDeep : std::exception
        {
        };

        /// Stops the parse at the first value nested past MAX_NESTING_DEPTH.
        bool refuseDeepNesting(int depth, nlohmann::json::parse_event_t /*event*/,
                               nlohmann::json& /*parsed*/)
        {
            if (depth > MAX_NESTING_DEPTH)
            {
                throw TooDeep{};
            }
            return true;
        }
    }  // namespace

    std::optional<nlohmann::json> loadJsonWithSizeCap(
        const std::string& path,
        const char* context,
        std::uintmax_t maxBytes,
        bool strict)
    {
        namespace fs = std::filesystem;

        std::error_code ec;
        const std::uintmax_t sz = fs::file_size(path, ec);
        if (ec)
        {
            Logger::warning(std::string(context) + ": cannot stat: " + Logger::fileNameForLog(path)
                + " (" + ec.message() + ")");
            return std::nullopt;
        }
        if (sz > maxBytes)
        {
            Logger::error(std::string(context) + ": file exceeds "
                + std::to_string(maxBytes) + "-byte cap: " + Logger::fileNameForLog(path)
                + " (" + std::to_string(sz) + " bytes)");
            return std::nullopt;
        }

        noteRunInput(path);
        std::ifstream file(path);
        if (!file.is_open())
        {
            Logger::warning(std::string(context) + ": cannot open: " + Logger::fileNameForLog(path));
            return std::nullopt;
        }

        try
        {
            if (strict)
            {
                try
                {
                    return nlohmann::json::parse(file, refuseDeepNesting);
                }
                catch (const nlohmann::json::exception& e)
                {
                    // Not only parse_error: a number too large for a double is out_of_range.
                    Logger::error(std::string(context) + ": JSON parse error in "
                        + Logger::fileNameForLog(path) + ": " + e.what());
                    return std::nullopt;
                }
            }

            nlohmann::json j = nlohmann::json::parse(file, refuseDeepNesting, false);
            if (j.is_discarded())
            {
                Logger::warning(std::string(context) + ": invalid JSON: " + Logger::fileNameForLog(path));
                return std::nullopt;
            }
            return j;
        }
        catch (const TooDeep&)
        {
            Logger::error(std::string(context) + ": JSON nested deeper than "
                + std::to_string(MAX_NESTING_DEPTH) + " levels: " + Logger::fileNameForLog(path));
            return std::nullopt;
        }
    }

    std::optional<std::string> loadTextFileWithSizeCap(
        const std::string& path,
        const char* context,
        std::uintmax_t maxBytes)
    {
        namespace fs = std::filesystem;

        std::error_code ec;
        const std::uintmax_t sz = fs::file_size(path, ec);
        if (ec)
        {
            Logger::warning(std::string(context) + ": cannot stat: " + Logger::fileNameForLog(path)
                + " (" + ec.message() + ")");
            return std::nullopt;
        }
        if (sz > maxBytes)
        {
            Logger::error(std::string(context) + ": file exceeds "
                + std::to_string(maxBytes) + "-byte cap: " + Logger::fileNameForLog(path)
                + " (" + std::to_string(sz) + " bytes)");
            return std::nullopt;
        }

        noteRunInput(path);
        std::ifstream file(path);
        if (!file.is_open())
        {
            Logger::warning(std::string(context) + ": cannot open: " + Logger::fileNameForLog(path));
            return std::nullopt;
        }

        std::string content;
        content.reserve(static_cast<size_t>(sz));
        content.assign((std::istreambuf_iterator<char>(file)),
                       std::istreambuf_iterator<char>());
        return content;
    }
}
