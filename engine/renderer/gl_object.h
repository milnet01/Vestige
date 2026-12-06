// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gl_object.h
/// @brief Move-only RAII owners for OpenGL buffer and vertex-array names.
#pragma once

#include <glad/gl.h>

#include <utility>

namespace Vestige
{

/// @brief Owns one OpenGL buffer name; deletes it on destruction or reset().
///
/// Needs a current GL context for create() and for the delete. Converts to
/// GLuint, so it passes straight to gl* calls.
class GlBuffer
{
public:
    GlBuffer() = default;
    ~GlBuffer() { reset(); }

    GlBuffer(const GlBuffer&) = delete;
    GlBuffer& operator=(const GlBuffer&) = delete;
    GlBuffer(GlBuffer&& other) noexcept : m_handle(std::exchange(other.m_handle, 0u)) {}
    GlBuffer& operator=(GlBuffer&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            m_handle = std::exchange(other.m_handle, 0u);
        }
        return *this;
    }

    /// @brief Creates a fresh buffer name, releasing any earlier one.
    void create()
    {
        reset();
        glCreateBuffers(1, &m_handle);
    }

    /// @brief Deletes the buffer name, if any.
    void reset()
    {
        if (m_handle != 0)
        {
            glDeleteBuffers(1, &m_handle);
            m_handle = 0;
        }
    }

    GLuint id() const { return m_handle; }
    operator GLuint() const { return m_handle; }

private:
    GLuint m_handle = 0;
};

/// @brief Owns one OpenGL vertex-array name; same rules as GlBuffer.
class GlVertexArray
{
public:
    GlVertexArray() = default;
    ~GlVertexArray() { reset(); }

    GlVertexArray(const GlVertexArray&) = delete;
    GlVertexArray& operator=(const GlVertexArray&) = delete;
    GlVertexArray(GlVertexArray&& other) noexcept : m_handle(std::exchange(other.m_handle, 0u)) {}
    GlVertexArray& operator=(GlVertexArray&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            m_handle = std::exchange(other.m_handle, 0u);
        }
        return *this;
    }

    /// @brief Creates a fresh vertex-array name, releasing any earlier one.
    void create()
    {
        reset();
        glCreateVertexArrays(1, &m_handle);
    }

    /// @brief Deletes the vertex-array name, if any.
    void reset()
    {
        if (m_handle != 0)
        {
            glDeleteVertexArrays(1, &m_handle);
            m_handle = 0;
        }
    }

    GLuint id() const { return m_handle; }
    operator GLuint() const { return m_handle; }

private:
    GLuint m_handle = 0;
};

} // namespace Vestige
