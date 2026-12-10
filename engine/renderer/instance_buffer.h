// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file instance_buffer.h
/// @brief GPU buffer for per-instance model matrices used in instanced rendering.
#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <vector>

namespace Vestige
{

/// @brief Manages a dynamic VBO for per-instance mat4 model matrices.
///
/// Each upload claims the next unused range rather than rewriting the start,
/// so a draw still reading an earlier range is never overwritten: rewriting a
/// range in use makes radeonsi flush and wait (3D_E-1157). Back at the start,
/// the old contents are declared dead first, so the driver hands out fresh
/// storage instead.
class InstanceBuffer
{
public:
    InstanceBuffer();
    ~InstanceBuffer();

    InstanceBuffer(const InstanceBuffer&) = delete;
    InstanceBuffer& operator=(const InstanceBuffer&) = delete;

    InstanceBuffer(InstanceBuffer&& other) noexcept;
    InstanceBuffer& operator=(InstanceBuffer&& other) noexcept;

    /// @brief Copies @p matrices into the next unused range of the buffer.
    /// @return Byte offset of that range, for Mesh::setupInstanceAttributes.
    ///         The handle may change too: read getHandle() after the upload.
    GLintptr upload(const std::vector<glm::mat4>& matrices);

    /// @brief Makes room for @p count more instances in one run, so that
    ///        uploads totalling at most @p count neither wrap nor grow the
    ///        buffer, and every range they return stays valid together.
    ///        A pass that uploads first and draws later calls this first.
    void reserve(size_t count);

    /// @brief Instances claimed since the buffer last wrapped or grew.
    size_t getCursor() const;

    /// @brief Fewest instances a buffer is ever allocated for.
    static constexpr size_t MIN_CAPACITY = 256;

    /// @brief How many instances to allocate for when @p needed no longer
    ///        fit in @p current: at least double, and at least MIN_CAPACITY.
    ///        Recreating the buffer costs a slow frame (measured on the
    ///        meadow flythrough, 3D_E-0795), and an exact fit recreated it
    ///        each time one more object of a kind came into view.
    static size_t grownCapacity(size_t needed, size_t current);

    /// @brief Gets the GL buffer handle.
    GLuint getHandle() const;

    /// @brief Gets the number of instances from the last upload.
    size_t getInstanceCount() const;

private:
    GLuint m_vbo = 0;
    size_t m_instanceCount = 0;
    size_t m_capacity = 0;
    size_t m_cursor = 0;  ///< First unclaimed instance.
};

} // namespace Vestige
