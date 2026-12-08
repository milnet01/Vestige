// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file depth_reduce.comp.glsl
/// @brief Parallel min/max depth reduction for SDSM (Sample Distribution Shadow Maps).
///
/// Reads the resolved depth buffer and finds the tightest depth range containing
/// actual geometry. Results are stored in an SSBO for CPU readback (one-frame delay).
/// Uses floatBitsToUint for atomic float operations on positive depth values.
/// Each 16x16 group reduces in shared memory first, so only one thread per group
/// touches the global buffer (3D_E-1146).
///
/// Reverse-Z convention: depth 1.0 = near plane, depth 0.0 = far/sky.
#version 450 core

layout(local_size_x = 16, local_size_y = 16) in;

layout(binding = 0) uniform sampler2D u_depthTexture;

layout(std430, binding = 0) buffer DepthBounds
{
    uint minDepthBits;  // floatBitsToUint of min depth (farthest geometry)
    uint maxDepthBits;  // floatBitsToUint of max depth (nearest geometry)
};

shared uint s_minBits;
shared uint s_maxBits;

void main()
{
    if (gl_LocalInvocationIndex == 0u)
    {
        s_minBits = 0xFFFFFFFFu;
        s_maxBits = 0u;
    }
    memoryBarrierShared();
    barrier();

    // No early return: every thread must reach both barriers.
    ivec2 texSize = textureSize(u_depthTexture, 0);
    ivec2 coord = ivec2(gl_GlobalInvocationID.xy);
    if (coord.x < texSize.x && coord.y < texSize.y)
    {
        float depth = texelFetch(u_depthTexture, coord, 0).r;

        // Skip sky/cleared pixels (reverse-Z: depth 0.0 = infinity/sky).
        // For positive IEEE 754 floats, bit ordering matches float ordering,
        // so atomicMin/Max on uint equivalents finds the float min/max.
        if (depth > 0.0001)
        {
            uint depthBits = floatBitsToUint(depth);
            atomicMin(s_minBits, depthBits);
            atomicMax(s_maxBits, depthBits);
        }
    }
    memoryBarrierShared();
    barrier();

    // A group that saw only sky leaves the sentinels and writes nothing.
    if (gl_LocalInvocationIndex == 0u && s_maxBits != 0u)
    {
        atomicMin(minDepthBits, s_minBits);
        atomicMax(maxDepthBits, s_maxBits);
    }
}
