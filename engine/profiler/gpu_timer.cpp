// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gpu_timer.cpp
/// @brief GpuTimer implementation — triple-buffered GL_TIMESTAMP queries.
#include "profiler/gpu_timer.h"

#include "core/logger.h"

namespace Vestige
{

GpuTimer::~GpuTimer()
{
    shutdown();
}

void GpuTimer::init()
{
    if (m_initialized) return;

    for (int buf = 0; buf < BUFFER_COUNT; ++buf)
    {
        glGenQueries(MAX_PASSES * 2, m_queries[buf]);
        glGenQueries(2, m_spanQueries[buf]);
    }

    m_initialized = true;
    m_depth = 0;
    m_openPassDropped = false;
    m_nestingViolations = 0;
    m_droppedPasses = 0;
    m_loggedNesting = false;
    m_loggedDropped = false;
    m_frameCount = 0;
    m_writeBuffer = 0;
}

void GpuTimer::shutdown()
{
    if (!m_initialized) return;
    closeOpenDebugGroups();

    for (int buf = 0; buf < BUFFER_COUNT; ++buf)
    {
        glDeleteQueries(MAX_PASSES * 2, m_queries[buf]);
        glDeleteQueries(2, m_spanQueries[buf]);
        m_spanQueries[buf][0] = 0;
        m_spanQueries[buf][1] = 0;
        m_spanEnded[buf] = false;
        for (int i = 0; i < MAX_PASSES * 2; ++i)
        {
            m_queries[buf][i] = 0;
        }
    }

    m_initialized = false;
}

void GpuTimer::closeOpenDebugGroups()
{
    // A pass still open here pushed a debug group that endPass never popped;
    // left alone, one per frame overflows GL_MAX_DEBUG_GROUP_STACK_DEPTH.
    if (m_initialized && m_depth > 0)
    {
        if (!m_loggedNesting)
        {
            m_loggedNesting = true;
            Logger::warning("GpuTimer: a pass was still open at the frame's start; closed it.");
        }
        for (int i = 0; i < m_depth; ++i)
        {
            glPopDebugGroup();
        }
    }
    m_depth = 0;
}

void GpuTimer::beginFrame()
{
    m_passCount = 0;
    closeOpenDebugGroups();
    m_openPassDropped = false;
    if (!m_initialized) return;

    m_spanEnded[m_writeBuffer] = false;
    glQueryCounter(m_spanQueries[m_writeBuffer][0], GL_TIMESTAMP);
}

void GpuTimer::markFrameEnd()
{
    if (!m_initialized) return;

    glQueryCounter(m_spanQueries[m_writeBuffer][1], GL_TIMESTAMP);
    m_spanEnded[m_writeBuffer] = true;
}

void GpuTimer::beginPass(const char* name)
{
    if (!m_initialized) return;

    // Every pass is also a GL debug group, so a RenderDoc or apitrace capture
    // reads as named passes (CODING_STANDARDS section 29). Pushed even for a
    // refused pass, so endPass's pop always has a matching push.
    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name ? name : "pass");
    ++m_depth;
    if (m_depth > 1)
    {
        // Nested: recording it would overwrite the outer pass's slot.
        ++m_nestingViolations;
        if (!m_loggedNesting)
        {
            m_loggedNesting = true;
            Logger::warning(std::string("GpuTimer: pass \"") + (name ? name : "?")
                            + "\" begun inside another pass; the nested pass is not timed.");
        }
        return;
    }
    if (m_passCount >= MAX_PASSES)
    {
        ++m_droppedPasses;
        m_openPassDropped = true;
        if (!m_loggedDropped)
        {
            m_loggedDropped = true;
            Logger::warning(std::string("GpuTimer: more than ") + std::to_string(MAX_PASSES)
                            + " passes in one frame; the extra passes are not timed.");
        }
        return;
    }

    m_passNames[m_writeBuffer][m_passCount] = name;
    glQueryCounter(m_queries[m_writeBuffer][m_passCount * 2], GL_TIMESTAMP);
}

void GpuTimer::endPass()
{
    if (!m_initialized) return;

    if (m_depth == 0)
    {
        // endPass with no open pass.
        ++m_nestingViolations;
        if (!m_loggedNesting)
        {
            m_loggedNesting = true;
            Logger::warning("GpuTimer: endPass with no open pass; ignored.");
        }
        return;
    }
    --m_depth;
    glPopDebugGroup();
    if (m_depth > 0) return;  // closes a nested pass that was refused

    if (m_openPassDropped)
    {
        m_openPassDropped = false;
        return;
    }
    glQueryCounter(m_queries[m_writeBuffer][m_passCount * 2 + 1], GL_TIMESTAMP);
    ++m_passCount;
}

void GpuTimer::endFrame()
{
    if (!m_initialized) return;

    ++m_frameCount;

    // Read results from the oldest buffer (RESULT_LATENCY_FRAMES ago)
    m_readBuffer = (m_writeBuffer + 1) % BUFFER_COUNT;

    // Store the pass count for the buffer we just wrote
    m_bufferPassCount[m_writeBuffer] = m_passCount;

    m_resultsFresh = false;
    if (m_frameCount >= BUFFER_COUNT && buffersReady(m_readBuffer))
    {
        m_resultsFresh = true;
        m_results.clear();
        // Read the exact pass count that was recorded in the read buffer
        int readPassCount = m_bufferPassCount[m_readBuffer];

        for (int i = 0; i < readPassCount; ++i)
        {
            GLuint64 startTime = 0;
            GLuint64 endTime = 0;

            glGetQueryObjectui64v(m_queries[m_readBuffer][i * 2],
                                  GL_QUERY_RESULT, &startTime);
            glGetQueryObjectui64v(m_queries[m_readBuffer][i * 2 + 1],
                                  GL_QUERY_RESULT, &endTime);

            GpuPassTiming timing;
            timing.name = m_passNames[m_readBuffer][i] ? m_passNames[m_readBuffer][i] : "Unknown";
            timing.timeMs = static_cast<float>(endTime - startTime) / 1e6f;
            m_results.push_back(timing);
        }

        m_hasFrameSpan = m_spanEnded[m_readBuffer];
        if (m_hasFrameSpan)
        {
            GLuint64 startTime = 0;
            GLuint64 endTime = 0;
            glGetQueryObjectui64v(m_spanQueries[m_readBuffer][0], GL_QUERY_RESULT, &startTime);
            glGetQueryObjectui64v(m_spanQueries[m_readBuffer][1], GL_QUERY_RESULT, &endTime);
            m_frameSpanMs = static_cast<double>(endTime - startTime) / 1e6;
        }
    }

    // Advance write buffer
    m_writeBuffer = (m_writeBuffer + 1) % BUFFER_COUNT;
}

bool GpuTimer::buffersReady(int buf) const
{
    // GL_QUERY_RESULT_AVAILABLE does not wait; GL_QUERY_RESULT does.
    // Timestamps complete in order, so the last one issued covers the rest.
    GLuint lastQuery = 0;
    if (m_spanEnded[buf])
    {
        lastQuery = m_spanQueries[buf][1];
    }
    else if (m_bufferPassCount[buf] > 0)
    {
        lastQuery = m_queries[buf][m_bufferPassCount[buf] * 2 - 1];
    }
    if (lastQuery == 0)
    {
        return true;
    }
    GLint available = GL_FALSE;
    glGetQueryObjectiv(lastQuery, GL_QUERY_RESULT_AVAILABLE, &available);
    return available == GL_TRUE;
}

double GpuTimer::getUnattributedMs() const
{
    return m_hasFrameSpan
        ? unattributedMs(m_frameSpanMs, static_cast<double>(getTotalGpuTimeMs()))
        : 0.0;
}

float GpuTimer::getTotalGpuTimeMs() const
{
    float total = 0.0f;
    for (const auto& r : m_results)
    {
        total += r.timeMs;
    }
    return total;
}

} // namespace Vestige
