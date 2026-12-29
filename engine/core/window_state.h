// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file window_state.h
/// @brief The saved window size and position, read without GLFW so it can be
///        tested: parsing never throws, and position checks take the monitors
///        as plain rectangles.
#pragma once

#include <glm/vec2.hpp>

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

    /// The size settings.json held when this was written; 0 in a file written
    /// before the engine recorded it.
    int settingsWidth = 0;
    int settingsHeight = 0;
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

/// @brief True when the window opens at the size in @p state, false when it
///        takes the settings' size, @p settingsWidth by @p settingsHeight.
///
/// The saved size does not count when the settings hold another size than they
/// did when it was written: somebody changed them while the engine was closed.
/// Nor does it when it fits none of @p monitors (saved on a screen that is
/// gone), unless the window was maximised: it is again, whatever the screen
/// (see sizeToRestore() for the size underneath). A
/// file without the settings' size counts as unchanged, except that a size
/// covering a whole monitor and not marked maximised is ignored: older
/// versions wrote that when they were closed in fullscreen.
bool keepsSavedSize(const WindowState& state, int settingsWidth, int settingsHeight,
                    const std::vector<MonitorRect>& monitors);

/// @brief The size to give the window at start: the one in @p state, or the
///        settings' size saved with it when that fits none of @p monitors.
glm::ivec2 sizeToRestore(const WindowState& state, const std::vector<MonitorRect>& monitors);

/// @brief @p state as the text of window.json.
std::string windowStateText(const WindowState& state);

/// @brief Where the window state is saved: window.json in the engine's config
///        folder (ConfigPath::getConfigDir), on every platform.
std::filesystem::path windowStatePath();

} // namespace Vestige
