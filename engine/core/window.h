// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file window.h
/// @brief GLFW window management and OpenGL context.
#pragma once

#include "core/event_bus.h"
#include "core/window_state.h"

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

struct GLFWwindow;

namespace Vestige
{

/// @brief Configuration for creating a window.
struct WindowConfig
{
    std::string title = "Vestige";
    int width = 1280;
    int height = 720;
    bool isVsyncEnabled = true;
    /// The size came from `--window-size`: it holds for this run over the
    /// saved display settings, which are left as they were.
    bool isSizeFromCommandLine = false;
};

/// @brief Manages the GLFW window and OpenGL context.
class Window
{
public:
    /// @brief Creates a window with the given configuration.
    /// @param config Window settings (title, size, vsync).
    /// @param eventBus Event bus for publishing window events.
    explicit Window(const WindowConfig& config, EventBus& eventBus);
    ~Window();

    // Non-copyable, non-movable (RAII resource)
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    /// @brief Polls OS events (keyboard, mouse, window events).
    static void pollEvents();

    /// @brief Sleeps until an event arrives or @p timeoutSeconds pass, then
    ///        processes events. For a minimised window, which renders nothing.
    static void waitEvents(double timeoutSeconds);

    /// @brief Swaps the front and back framebuffers.
    void swapBuffers();

    /// @brief Checks if the window should close.
    /// @return True if the close button was pressed or close was requested.
    bool shouldClose() const;

    /// @brief Gets the current window width in pixels.
    int getWidth() const;

    /// @brief Gets the current window height in pixels.
    int getHeight() const;

    /// @brief Gets the raw GLFW window pointer (for subsystems that need it).
    GLFWwindow* getHandle() const;

    /// @brief Enables or disables the mouse cursor (for FPS-style controls).
    /// @param isEnabled True to show the cursor, false to capture it.
    void setCursorEnabled(bool isEnabled);

    /// @brief Saves the window's position and size to a config file; in
    ///        fullscreen, those it had before.
    /// Call on shutdown so the window restores its state next launch.
    /// @param settingsWidth  The size settings.json holds now, saved beside it:
    /// @param settingsHeight see keepsSavedSize().
    void saveWindowState(int settingsWidth, int settingsHeight) const;

    /// @brief True when this window opened at the size the last run saved and
    ///        keeps it over the settings' size (keepsSavedSize).
    bool isKeepingSavedSize(int settingsWidth, int settingsHeight) const;

    /// @brief The window's size now, in the units setVideoMode takes.
    glm::ivec2 getWindowSize() const;

    /// @brief Enables or disables vertical sync.
    void setVsync(bool enabled);

    /// @brief Returns whether vsync is currently enabled.
    bool isVsyncEnabled() const;

    /// @brief Applies a new video mode (resolution / fullscreen / vsync) at
    ///        runtime. The GL context survives the transition — GLFW's
    ///        `glfwSetWindowMonitor` preserves it across a windowed ↔
    ///        fullscreen toggle.
    ///
    /// The framebuffer-resize callback fires once the new mode is live, so
    /// any subsystem subscribed to `WindowResizeEvent` re-sizes its
    /// offscreen buffers automatically.
    ///
    /// @param width      New framebuffer width in pixels (must be > 0).
    /// @param height     New framebuffer height in pixels (must be > 0).
    /// @param fullscreen True = exclusive fullscreen on the primary monitor;
    ///                   false = windowed.
    /// @param vsync      True = wait for vblank on swap; false = unlimited.
    void setVideoMode(int width, int height, bool fullscreen, bool vsync);

    /// @brief Goes from fullscreen back to the window it was before, at its
    ///        position and size, maximised if it was. Does nothing in a window.
    void leaveFullscreen();

    /// @brief Sets the size the window takes when it leaves fullscreen, in
    ///        place of the one it had before.
    void setWindowedSize(int width, int height);

    /// @brief Returns whether the window is currently fullscreen.
    bool isFullscreen() const;

private:
    /// @brief Restores window position and size from the config file.
    /// Called during construction after the window is created.
    void restoreWindowState();

    /// @brief The window's position, size and maximised state as they are now.
    WindowState currentState() const;
    /// @brief The connected monitors' areas.
    static std::vector<MonitorRect> monitorRects();

    static void framebufferSizeCallback(GLFWwindow* window, int width, int height);

    /// @brief Static instance pointer for GLFW callbacks.
    /// Safe because only one Window exists (Engine owns a single Window).
    /// This avoids the glfwSetWindowUserPointer conflict with InputManager.
    static Window* s_instance;

    GLFWwindow* m_handle;
    int m_width;
    int m_height;
    bool m_vsyncEnabled = true;
    std::optional<WindowState> m_restoredState;  ///< What window.json held, when it could be read.
    WindowState m_windowedState;  ///< The window before it went fullscreen; unset until then.
    EventBus& m_eventBus;
};

} // namespace Vestige
