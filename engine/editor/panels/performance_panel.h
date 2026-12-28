// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file performance_panel.h
/// @brief ImGui panel for real-time performance profiling dashboard.
#pragma once

#include "editor/panels/i_panel.h"

#include <string>

namespace Vestige
{

class MemoryTracker;
class PerformanceProfiler;
class Renderer;
class Timer;
class Window;

/// @brief Real-time performance dashboard with frame time graph, GPU/CPU timing, memory, draw calls.
class PerformancePanel : public IPanel
{
public:
    const char* displayName() const override { return "Performance"; }
    const char* shortcut() const override { return "F12"; }

    /// @brief Draws the performance panel.
    /// @param profiler The performance profiler to read data from.
    /// @param renderer The renderer (for CullingStats).
    /// @param timer Optional timer for frame cap controls.
    /// @param window Optional window for vsync controls.
    void draw(PerformanceProfiler& profiler, const Renderer* renderer,
              Timer* timer = nullptr, Window* window = nullptr);

    /// @brief Label for the frame-rate mode: "[VSync]" when vsync is on,
    ///        "[Uncapped]" for cap 0, otherwise "[N FPS cap]" from the real cap.
    static std::string frameCapLabel(int cap, bool vsync);

    /// @brief This process's video memory as text: used and total, used alone
    ///        when the card's size is unknown (Intel's Linux drivers publish
    ///        none), or that there is no reading.
    static std::string videoMemoryLabel(const MemoryTracker& memory);

    bool isOpen() const override { return m_open; }
    void setOpen(bool open) override { m_open = open; }
    void toggleOpen() { m_open = !m_open; }

private:
    void drawOverviewTab(PerformanceProfiler& profiler,
                         Timer* timer, Window* window);
    void drawGpuTab(PerformanceProfiler& profiler);
    void drawCpuTab(PerformanceProfiler& profiler);
    void drawMemoryTab(PerformanceProfiler& profiler);
    void drawDrawCallsTab(const Renderer* renderer);

    bool m_open = false;
};

} // namespace Vestige
