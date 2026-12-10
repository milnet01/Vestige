// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file instance_buffer.cpp
/// @brief GPU buffer for per-instance model matrices.
#include "renderer/instance_buffer.h"

#include <algorithm>

namespace Vestige
{

InstanceBuffer::InstanceBuffer()
{
    glCreateBuffers(1, &m_vbo);
}

InstanceBuffer::~InstanceBuffer()
{
    if (m_vbo != 0)
    {
        glDeleteBuffers(1, &m_vbo);
    }
}

InstanceBuffer::InstanceBuffer(InstanceBuffer&& other) noexcept
    : m_vbo(other.m_vbo)
    , m_instanceCount(other.m_instanceCount)
    , m_capacity(other.m_capacity)
    , m_cursor(other.m_cursor)
{
    other.m_vbo = 0;
    other.m_instanceCount = 0;
    other.m_capacity = 0;
    other.m_cursor = 0;
}

InstanceBuffer& InstanceBuffer::operator=(InstanceBuffer&& other) noexcept
{
    if (this != &other)
    {
        if (m_vbo != 0)
        {
            glDeleteBuffers(1, &m_vbo);
        }

        m_vbo = other.m_vbo;
        m_instanceCount = other.m_instanceCount;
        m_capacity = other.m_capacity;
        m_cursor = other.m_cursor;

        other.m_vbo = 0;
        other.m_instanceCount = 0;
        other.m_capacity = 0;
        other.m_cursor = 0;
    }
    return *this;
}

GLintptr InstanceBuffer::upload(const std::vector<glm::mat4>& matrices)
{
    m_instanceCount = matrices.size();
    if (m_instanceCount == 0)
    {
        return 0;
    }
    reserve(m_instanceCount);  // wraps or grows first where the range would not fit

    const auto offset = static_cast<GLintptr>(m_cursor * sizeof(glm::mat4));
    m_cursor += m_instanceCount;
    glNamedBufferSubData(m_vbo, offset,
                         static_cast<GLsizeiptr>(m_instanceCount * sizeof(glm::mat4)),
                         matrices.data());
    return offset;
}

void InstanceBuffer::reserve(size_t count)
{
    if (count > m_capacity)
    {
        // Reallocate — delete old immutable buffer and create larger one,
        // with room to spare so the next few growths need no new buffer.
        glDeleteBuffers(1, &m_vbo);
        m_capacity = grownCapacity(count, m_capacity);
        glCreateBuffers(1, &m_vbo);
        glNamedBufferStorage(m_vbo, static_cast<GLsizeiptr>(m_capacity * sizeof(glm::mat4)),
                             nullptr, GL_DYNAMIC_STORAGE_BIT);
        m_cursor = 0;
    }
    else if (m_cursor + count > m_capacity)
    {
        // Back at the start, where an earlier draw may still be reading:
        // declare the old contents dead so the driver hands out fresh
        // storage instead of waiting for that draw.
        glInvalidateBufferData(m_vbo);
        m_cursor = 0;
    }
}

size_t InstanceBuffer::getCursor() const
{
    return m_cursor;
}

size_t InstanceBuffer::grownCapacity(size_t needed, size_t current)
{
    return std::max({needed, current * 2, MIN_CAPACITY});
}

GLuint InstanceBuffer::getHandle() const
{
    return m_vbo;
}

size_t InstanceBuffer::getInstanceCount() const
{
    return m_instanceCount;
}

} // namespace Vestige
