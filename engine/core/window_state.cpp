// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file window_state.cpp
/// @brief Saved window state parsing and position check (no GLFW).
#include "core/window_state.h"

#include "utils/config_path.h"
#include "utils/json_number.h"
#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>

namespace Vestige
{

std::optional<WindowState> loadWindowStateFile(const std::string& path)
{
    constexpr std::uintmax_t MAX_STATE_FILE_BYTES = 64ULL * 1024ULL;
    const std::optional<std::string> text =
        JsonSizeCap::loadTextFileWithSizeCap(path, "Window", MAX_STATE_FILE_BYTES);
    if (!text)
    {
        return std::nullopt;
    }
    return parseWindowState(*text);
}

std::optional<WindowState> parseWindowState(const std::string& text)
{
    // Every failure is a "no saved state": a malformed or hand-edited file
    // used to throw type_error out of Window's constructor and end start-up.
    const nlohmann::json state = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (!state.is_object())
    {
        return std::nullopt;
    }
    auto intField = [&state](const char* key) -> std::optional<int>
    {
        const auto it = state.find(key);
        int value = 0;
        // A value that does not fit an int is dropped, not narrowed (C-419).
        if (it == state.end() || !it->is_number_integer() || !JsonNumber::toInt(*it, value))
        {
            return std::nullopt;
        }
        return value;
    };

    const auto w = intField("width");
    const auto h = intField("height");
    if (!w || !h || *w < 200 || *h < 200 || *w > 8192 || *h > 8192)
    {
        return std::nullopt;
    }
    WindowState out;
    out.width = *w;
    out.height = *h;

    const auto x = intField("x");
    const auto y = intField("y");
    out.hasPosition = x && y;
    out.x = x.value_or(0);
    out.y = y.value_or(0);

    const auto maximized = state.find("maximized");
    out.maximized = maximized != state.end() && maximized->is_boolean() && maximized->get<bool>();

    out.settingsWidth = intField("settingsWidth").value_or(0);
    out.settingsHeight = intField("settingsHeight").value_or(0);
    return out;
}

bool titleBarOnAMonitor(const WindowState& state, const std::vector<MonitorRect>& monitors)
{
    // 64-bit sums: long is 32-bit on Windows, where x near INT_MAX plus half
    // the width overflowed (C-419).
    const std::int64_t cx = static_cast<std::int64_t>(state.x) + state.width / 2;
    const std::int64_t cy = static_cast<std::int64_t>(state.y) + 8;
    for (const MonitorRect& m : monitors)
    {
        if (cx >= m.x && cx < static_cast<std::int64_t>(m.x) + m.width
            && cy >= m.y && cy < static_cast<std::int64_t>(m.y) + m.height)
        {
            return true;
        }
    }
    return false;
}

static bool fitsAMonitor(const WindowState& state, const std::vector<MonitorRect>& monitors)
{
    return std::any_of(monitors.begin(), monitors.end(),
        [&state](const MonitorRect& m) { return state.width <= m.width && state.height <= m.height; });
}

bool keepsSavedSize(const WindowState& state, int settingsWidth, int settingsHeight,
                    const std::vector<MonitorRect>& monitors)
{
    const bool hasSettingsSize = state.settingsWidth > 0 && state.settingsHeight > 0;
    if (hasSettingsSize
        && (state.settingsWidth != settingsWidth || state.settingsHeight != settingsHeight))
    {
        return false;
    }
    if (state.maximized)
    {
        return true;
    }
    if (!fitsAMonitor(state, monitors))
    {
        return false;
    }
    const bool coversAMonitor = std::any_of(monitors.begin(), monitors.end(),
        [&state](const MonitorRect& m) { return state.width == m.width && state.height == m.height; });
    return hasSettingsSize || !coversAMonitor;
}

glm::ivec2 sizeToRestore(const WindowState& state, const std::vector<MonitorRect>& monitors)
{
    const bool takesSettingsSize = !fitsAMonitor(state, monitors)
        && state.settingsWidth > 0 && state.settingsHeight > 0;
    return takesSettingsSize ? glm::ivec2(state.settingsWidth, state.settingsHeight)
                             : glm::ivec2(state.width, state.height);
}

std::string windowStateText(const WindowState& state)
{
    nlohmann::json out;
    out["x"] = state.x;
    out["y"] = state.y;
    out["width"] = state.width;
    out["height"] = state.height;
    out["maximized"] = state.maximized;
    out["settingsWidth"] = state.settingsWidth;
    out["settingsHeight"] = state.settingsHeight;
    return out.dump(2);
}

std::filesystem::path windowStatePath()
{
    return ConfigPath::getConfigFile("window.json");
}

} // namespace Vestige
