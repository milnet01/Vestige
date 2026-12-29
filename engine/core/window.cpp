// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file window.cpp
/// @brief Window implementation using GLFW and OpenGL 4.5.
#include "core/window.h"
#include "core/window_state.h"
#include "core/logger.h"
#include "utils/atomic_write.h"

#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <vector>

namespace Vestige
{

Window* Window::s_instance = nullptr;

namespace
{

/// Writes a GLFW error to the log as it happens. The same error again is not
/// written: code that runs every frame would fill the log with it.
void logGlfwError(int code, const char* description)
{
    const std::string text = std::string("GLFW: ") + (description ? description : "unknown error");
    {
        static std::mutex mutex;  // GLFW calls back on the thread that made the error
        static std::set<std::string> written;
        const std::lock_guard<std::mutex> lock(mutex);
        if (!written.insert(text).second)
        {
            return;
        }
    }
    // Some displays lack a feature by design (Wayland tells no window its
    // position), so asking for one there is no fault.
    if (code == GLFW_FEATURE_UNAVAILABLE)
    {
        Logger::debug(text);
        return;
    }
    Logger::warning(text);
}

/// @a what, followed by the reason GLFW gave for its last failure.
std::runtime_error glfwFailure(const std::string& what)
{
    const char* description = nullptr;
    glfwGetError(&description);
    return std::runtime_error(description ? what + ": " + description : what);
}

} // namespace

Window::Window(const WindowConfig& config, EventBus& eventBus)
    : m_handle(nullptr)
    , m_width(config.width)
    , m_height(config.height)
    , m_eventBus(eventBus)
{
    Logger::info("Initializing GLFW...");
    glfwSetErrorCallback(logGlfwError);
    if (!glfwInit())
    {
        throw glfwFailure("Failed to initialize GLFW");
    }

    // Request OpenGL 4.5 Core Profile
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);

#ifdef VESTIGE_DEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

    // Stable window class (X11) / app_id (Wayland) so desktop-menu launchers and
    // the task manager can associate the running window with the .desktop entry
    // (StartupWMClass=Vestige, see packaging/*.desktop). Without these hints GLFW
    // derives WM_CLASS from the window title, which carries the version string and
    // so never matches a fixed StartupWMClass — breaking taskbar pinning.
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "Vestige");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "Vestige");
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "Vestige");

    Logger::info("Creating window: " + config.title + " ("
        + std::to_string(m_width) + "x" + std::to_string(m_height) + ")");

    m_handle = glfwCreateWindow(m_width, m_height, config.title.c_str(), nullptr, nullptr);
    if (!m_handle)
    {
        const std::runtime_error failure = glfwFailure("Failed to create GLFW window");
        glfwTerminate();
        throw failure;
    }

    glfwMakeContextCurrent(m_handle);

    // Load OpenGL functions via glad
    int version = gladLoadGL(glfwGetProcAddress);
    if (!version)
    {
        glfwDestroyWindow(m_handle);
        glfwTerminate();
        throw std::runtime_error("Failed to initialize OpenGL via glad");
    }

    // glGetString may return null; a null char* into std::string is undefined (C-418).
    auto glText = [](GLenum name) -> std::string
    {
        const GLubyte* text = glGetString(name);
        return text ? std::string(reinterpret_cast<const char*>(text)) : std::string("unknown");
    };
    Logger::info("OpenGL loaded: " + glText(GL_VERSION));
    Logger::info("GPU: " + glText(GL_RENDERER));

    // VSync
    m_vsyncEnabled = config.isVsyncEnabled;
    glfwSwapInterval(m_vsyncEnabled ? 1 : 0);

    // Store static instance for framebuffer resize callback.
    // The user pointer is reserved for InputManager (set later).
    s_instance = this;

    // Register callbacks
    glfwSetFramebufferSizeCallback(m_handle, framebufferSizeCallback);

    // Restore saved window position and size from previous session
    restoreWindowState();

    // Set initial viewport (after restore, so framebuffer size matches)
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(m_handle, &framebufferWidth, &framebufferHeight);
    m_width = framebufferWidth;
    m_height = framebufferHeight;
    glViewport(0, 0, framebufferWidth, framebufferHeight);
}

Window::~Window()
{
    s_instance = nullptr;
    if (m_handle)
    {
        glfwDestroyWindow(m_handle);
        Logger::debug("Window destroyed");
    }
    glfwTerminate();
    Logger::debug("GLFW terminated");
}

/*static*/ void Window::waitEvents(double timeoutSeconds)
{
    glfwWaitEventsTimeout(timeoutSeconds);
}

/*static*/ void Window::pollEvents()
{
    glfwPollEvents();
}

void Window::swapBuffers()
{
    glfwSwapBuffers(m_handle);
}

bool Window::shouldClose() const
{
    return glfwWindowShouldClose(m_handle);
}

int Window::getWidth() const
{
    return m_width;
}

int Window::getHeight() const
{
    return m_height;
}

GLFWwindow* Window::getHandle() const
{
    return m_handle;
}

void Window::setCursorEnabled(bool isEnabled)
{
    glfwSetInputMode(m_handle, GLFW_CURSOR,
        isEnabled ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);
}

void Window::framebufferSizeCallback(GLFWwindow* /*window*/, int width, int height)
{
    if (s_instance)
    {
        s_instance->m_width = width;
        s_instance->m_height = height;
        glViewport(0, 0, width, height);
        s_instance->m_eventBus.publish(WindowResizeEvent(width, height));
        Logger::debug("Window resized to " + std::to_string(width) + "x" + std::to_string(height));
    }
}

// ---------------------------------------------------------------------------
// Window state persistence
// ---------------------------------------------------------------------------

WindowState Window::currentState() const
{
    WindowState state;
    glfwGetWindowPos(m_handle, &state.x, &state.y);
    glfwGetWindowSize(m_handle, &state.width, &state.height);
    state.maximized = glfwGetWindowAttrib(m_handle, GLFW_MAXIMIZED) != 0;
    return state;
}

std::vector<MonitorRect> Window::monitorRects()
{
    std::vector<MonitorRect> rects;
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
    {
        const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
        if (mode == nullptr)
        {
            continue;
        }
        MonitorRect r;
        glfwGetMonitorPos(monitors[i], &r.x, &r.y);
        r.width = mode->width;
        r.height = mode->height;
        rects.push_back(r);
    }
    return rects;
}

glm::ivec2 Window::getWindowSize() const
{
    glm::ivec2 size(0);
    glfwGetWindowSize(m_handle, &size.x, &size.y);
    return size;
}

void Window::saveWindowState(int settingsWidth, int settingsHeight) const
{
    namespace fs = std::filesystem;

    if (!m_handle)
    {
        return;
    }

    // Don't save if the window is minimized (iconified) — the size would be 0x0
    if (glfwGetWindowAttrib(m_handle, GLFW_ICONIFIED))
    {
        return;
    }

    // In fullscreen the window covers the monitor; what comes back next time is
    // the window it was before.
    WindowState windowed = isFullscreen() ? m_windowedState : currentState();
    windowed.settingsWidth = settingsWidth;
    windowed.settingsHeight = settingsHeight;

    const fs::path statePath = windowStatePath();

    // Durable write via the canonical helper. Window state is UX
    // convenience — log at warning but don't propagate (no return path).
    AtomicWrite::Status s = AtomicWrite::writeFile(statePath, windowStateText(windowed));
    if (!AtomicWrite::wasWritten(s))
    {
        Logger::warning(std::string("Window: save state ")
                        + AtomicWrite::describe(s) + " for " + Logger::fileNameForLog(statePath.string()));
    }
}

void Window::restoreWindowState()
{
    namespace fs = std::filesystem;

    const fs::path statePath = windowStatePath();
    // The error_code overload: this runs from the constructor, so a throw on
    // an unreadable config folder would skip the destructor (C-213).
    std::error_code ec;
    if (!fs::exists(statePath, ec) || ec)
    {
        return;
    }

    // Never throws: a wrong-typed or non-object file used to end start-up with
    // exit 1 (lane-02 lead window.cpp:258). A file over the size cap is ignored.
    const std::optional<WindowState> state = loadWindowStateFile(statePath.string());
    if (!state)
    {
        return;
    }

    // Apply size first
    const glm::ivec2 size = sizeToRestore(*state, monitorRects());
    glfwSetWindowSize(m_handle, size.x, size.y);
    m_restoredState = state;

    // Restore the position when the title bar would land on a connected
    // monitor. Negative coordinates are normal for a monitor left of or above
    // the primary one; the old "x >= 0 && y >= 0" test dropped them.
    if (state->hasPosition && titleBarOnAMonitor(*state, monitorRects()))
    {
        glfwSetWindowPos(m_handle, state->x, state->y);
    }

    // Maximize if it was maximized
    if (state->maximized)
    {
        glfwMaximizeWindow(m_handle);
    }

    Logger::debug("Restored window state: " + std::to_string(state->width) + "x"
                  + std::to_string(state->height) + " at (" + std::to_string(state->x) + ", "
                  + std::to_string(state->y) + ")"
                  + (state->maximized ? " [maximized]" : ""));
}

bool Window::isKeepingSavedSize(int settingsWidth, int settingsHeight) const
{
    return m_restoredState
        && keepsSavedSize(*m_restoredState, settingsWidth, settingsHeight, monitorRects());
}

void Window::setVsync(bool enabled)
{
    m_vsyncEnabled = enabled;
    glfwSwapInterval(enabled ? 1 : 0);
}

bool Window::isVsyncEnabled() const
{
    return m_vsyncEnabled;
}

bool Window::isFullscreen() const
{
    if (!m_handle)
    {
        return false;
    }
    return glfwGetWindowMonitor(m_handle) != nullptr;
}

void Window::setVideoMode(int width, int height, bool fullscreen, bool vsync)
{
    if (!m_handle)
    {
        Logger::warning("Window::setVideoMode called without a live window");
        return;
    }
    if (width <= 0 || height <= 0)
    {
        Logger::warning("Window::setVideoMode: ignoring non-positive size "
                        + std::to_string(width) + "x" + std::to_string(height));
        return;
    }

    // Vsync is orthogonal to the monitor toggle — apply it first so a
    // failure in the monitor path still leaves swap-interval consistent
    // with the requested value.
    setVsync(vsync);

    const bool wasFullscreen = (glfwGetWindowMonitor(m_handle) != nullptr);
    GLFWmonitor* primary = glfwGetPrimaryMonitor();

    if (fullscreen && primary == nullptr)
    {
        // Headless / no connected monitor — fall back to windowed at the
        // requested size so the caller at least gets the resolution they
        // asked for.
        Logger::warning("Window::setVideoMode: no primary monitor; "
                        "falling back to windowed mode.");
        fullscreen = false;
    }

    if (fullscreen && !wasFullscreen)
    {
        // Remember the window so leaving fullscreen can restore it. Its
        // position and size are in screen units, as glfwSetWindowMonitor's are.
        m_windowedState = currentState();

        // Use the monitor's native refresh rate (GLFW_DONT_CARE lets GLFW
        // pick the closest match to the current mode).
        glfwSetWindowMonitor(m_handle, primary, 0, 0, width, height, GLFW_DONT_CARE);
    }
    else if (!fullscreen && wasFullscreen)
    {
        glfwSetWindowMonitor(
            m_handle,
            nullptr,
            m_windowedState.x,
            m_windowedState.y,
            width,
            height,
            // Refresh rate is ignored when monitor is null; GLFW requires
            // the arg anyway.
            0);
    }
    else if (fullscreen)
    {
        // Fullscreen → fullscreen resolution change.
        glfwSetWindowMonitor(m_handle, primary, 0, 0, width, height, GLFW_DONT_CARE);
    }
    else
    {
        // Windowed → windowed resolution change. A maximised window has no
        // size of its own to set.
        if (glfwGetWindowAttrib(m_handle, GLFW_MAXIMIZED))
        {
            glfwRestoreWindow(m_handle);
        }
        glfwSetWindowSize(m_handle, width, height);
    }

    // The framebuffer-size callback fires on any of the paths above and
    // publishes WindowResizeEvent; the engine resizes the render targets on
    // the next frame. Nothing more to do here.
}

void Window::leaveFullscreen()
{
    if (isFullscreen())
    {
        setVideoMode(m_windowedState.width, m_windowedState.height,
                     /*fullscreen=*/false, m_vsyncEnabled);
        if (m_windowedState.maximized)
        {
            glfwMaximizeWindow(m_handle);
        }
    }
}

void Window::setWindowedSize(int width, int height)
{
    m_windowedState.width = width;
    m_windowedState.height = height;
    m_windowedState.maximized = false;
}

} // namespace Vestige
