// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file window_state.h
/// @brief The saved window size and position, read without GLFW so it can be
///        tested: parsing never throws, and position checks take the monitors
///        as plain rectangles.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief A window state read from window.json.
struct WindowState
{
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    bool hasPosition = false;  ///< Both x and y were present as integers that fit an int.
    bool maximized = false;
};

/// @brief A monitor's area in virtual-screen coordinates; may be negative.
struct MonitorRect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

/// @brief Parses @p text. Empty when it is not a JSON object, the width or
///        height is missing, of the wrong type, or outside 200..8192. A
///        position that is missing or does not fit an int is dropped
///        (hasPosition false). Never throws.
std::optional<WindowState> parseWindowState(const std::string& text);

/// @brief Reads and parses the window state file. Empty when the file is over
///        64 KB, unreadable, or fails parseWindowState. Never throws.
std::optional<WindowState> loadWindowStateFile(const std::string& path);

/// @brief True when the centre of the window's title bar (its top 16 pixels)
///        lies on one of @p monitors, so the user can grab it to move the
///        window. Negative coordinates are normal for a monitor to the left
///        of or above the primary one.
bool titleBarOnAMonitor(const WindowState& state, const std::vector<MonitorRect>& monitors);

/// @brief Where the window state is saved: window.json in the engine's config
///        folder (ConfigPath::getConfigDir), on every platform.
std::filesystem::path windowStatePath();

} // namespace Vestige
