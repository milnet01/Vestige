// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file performance_profiler.cpp
/// @brief PerformanceProfiler implementation — frame time tracking and subsystem coordination.
#include "profiler/performance_profiler.h"

#include <glad/gl.h>

#include <algorithm>
#include <limits>
#include <string>

namespace Vestige
{

void PerformanceProfiler::init()
{
    m_gpuTimer.init();

    const GLubyte* vendor = glGetString(GL_VENDOR);
    const GLubyte* renderer = glGetString(GL_RENDERER);
    if (vendor && renderer)
    {
        m_memoryTracker.setGlDriver(std::string(reinterpret_cast<const char*>(vendor)) + " "
                                    + reinterpret_cast<const char*>(renderer));
    }
}

void PerformanceProfiler::shutdown()
{
    m_gpuTimer.shutdown();
}

void PerformanceProfiler::beginFrame()
{
    // Always run GPU timer begin/end so the triple-buffered queries stay
    // in sync with the passes recorded every frame (beginPass/endPass are
    // called unconditionally in the render loop).
    m_gpuTimer.beginFrame();

    // Always run CPU profiler so VESTIGE_PROFILE_SCOPE data is captured
    // regardless of whether the performance panel is currently open.
    getCpuProfiler().beginFrame();
}

void PerformanceProfiler::endFrame(float deltaTime)
{
    m_currentFrameTimeMs = deltaTime * 1000.0f;

    m_gpuTimer.endFrame();
    getCpuProfiler().endFrame();

    if (isEnabled())
    {
        m_memoryTracker.update();
    }

    // Always update frame time history (even when profiler panel is hidden)
    m_frameTimeHistory[m_historyIndex] = m_currentFrameTimeMs;
    m_historyIndex = (m_historyIndex + 1) % HISTORY_SIZE;

    // Compute stats from history
    float sum = 0.0f;
    float minVal = std::numeric_limits<float>::max();
    float maxVal = 0.0f;
    int validCount = 0;
    for (int i = 0; i < HISTORY_SIZE; ++i)
    {
        float v = m_frameTimeHistory[i];
        if (v <= 0.0f) continue;  // Skip uninitialized slots
        sum += v;
        minVal = std::min(minVal, v);
        maxVal = std::max(maxVal, v);
        ++validCount;
    }

    m_avgFrameTime = (validCount > 0) ? (sum / static_cast<float>(validCount)) : 0.0f;
    m_minFrameTime = (validCount > 0) ? minVal : 0.0f;
    m_maxFrameTime = maxVal;
}

float PerformanceProfiler::getFps() const
{
    if (m_currentFrameTimeMs > 0.0f)
    {
        return 1000.0f / m_currentFrameTimeMs;
    }
    return 0.0f;
}

} // namespace Vestige
