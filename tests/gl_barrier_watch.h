// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gl_barrier_watch.h
/// @brief Catches a buffer upload or read-back that a compute dispatch before
///        it has not been fenced off from (3D_E-1505). Software GL and lenient
///        drivers give the right data anyway, so the calls are watched, not
///        their results.
#pragma once

#include <glad/gl.h>

namespace Vestige::Test
{

/// While alive, counts buffer uploads and read-backs that follow a compute
/// dispatch with no GL_BUFFER_UPDATE_BARRIER_BIT in between.
class ScopedBufferUpdateBarrierWatch
{
public:
    ScopedBufferUpdateBarrierWatch()
    {
        s_dispatch = glad_glDispatchCompute;
        s_barrier = glad_glMemoryBarrier;
        s_upload = glad_glNamedBufferSubData;
        s_readBack = glad_glGetNamedBufferSubData;
        s_pending = false;
        s_unguarded = 0;
        glad_glDispatchCompute = &dispatch;
        glad_glMemoryBarrier = &barrier;
        glad_glNamedBufferSubData = &upload;
        glad_glGetNamedBufferSubData = &readBack;
    }
    ~ScopedBufferUpdateBarrierWatch()
    {
        glad_glDispatchCompute = s_dispatch;
        glad_glMemoryBarrier = s_barrier;
        glad_glNamedBufferSubData = s_upload;
        glad_glGetNamedBufferSubData = s_readBack;
    }
    ScopedBufferUpdateBarrierWatch(const ScopedBufferUpdateBarrierWatch&) = delete;
    ScopedBufferUpdateBarrierWatch& operator=(const ScopedBufferUpdateBarrierWatch&) = delete;

    static int unguarded() { return s_unguarded; }

private:
    static void GLAD_API_PTR dispatch(GLuint x, GLuint y, GLuint z)
    {
        s_dispatch(x, y, z);
        s_pending = true;
    }
    static void GLAD_API_PTR barrier(GLbitfield bits)
    {
        s_barrier(bits);
        s_pending = s_pending && (bits & GL_BUFFER_UPDATE_BARRIER_BIT) == 0;
    }
    static void GLAD_API_PTR upload(GLuint buffer, GLintptr offset, GLsizeiptr size,
                                    const void* data)
    {
        s_unguarded += s_pending ? 1 : 0;
        s_upload(buffer, offset, size, data);
    }
    static void GLAD_API_PTR readBack(GLuint buffer, GLintptr offset, GLsizeiptr size, void* data)
    {
        s_unguarded += s_pending ? 1 : 0;
        s_readBack(buffer, offset, size, data);
    }

    static inline PFNGLDISPATCHCOMPUTEPROC s_dispatch = nullptr;
    static inline PFNGLMEMORYBARRIERPROC s_barrier = nullptr;
    static inline PFNGLNAMEDBUFFERSUBDATAPROC s_upload = nullptr;
    static inline PFNGLGETNAMEDBUFFERSUBDATAPROC s_readBack = nullptr;
    static inline bool s_pending = false;
    static inline int s_unguarded = 0;
};

}  // namespace Vestige::Test
