// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cloth_wind_turbulence.comp.glsl
/// @brief FULL wind tier — per-triangle turbulence factor from the frame-start
///        positions (3D_E-1229).
///
/// One thread per triangle, in ORIGINAL (pre-colour) order. The GPU twin of the
/// turbulence loop in `ClothWindModel::precompute` (cloth_wind_model.cpp):
///
///   s    = p[i0] + p[i1] + p[i2]          (the centroid times 3)
///   turb = 0.5 + hashNoise(fma(t, 1.1, s.x), fma(t, 0.8, s.y * 2/3))
///
/// Done here so the positions need not be read back to the CPU every frame.
/// hashNoise mixes the floats' bit patterns, so the twins must round every step
/// alike: there is no divide (GLSL's is not correctly rounded), every add,
/// multiply and fma is `precise` (no reordering or fusing), and 2/3 is the
/// CPU's float bit for bit. Equal positions then give equal factors.
///
/// SSBO bindings match `GpuClothSimulator::BufferBinding`:
///   binding  0 — Positions          (read-only; vec4, w = invMass)
///   binding  7 — Indices            (read-only; original triangle list)
///   binding 11 — TriangleTurbulence (write; float per triangle, original order)

#version 450 core

layout(local_size_x = 64) in;

layout(std430, binding = 0) readonly buffer Positions
{
    vec4 positions[];
};

layout(std430, binding = 7) readonly buffer Indices
{
    uint indices[];
};

layout(std430, binding = 11) writeonly buffer TriangleTurbulence
{
    float triangleTurbulence[];
};

uniform uint  u_triCount;
uniform float u_time;  ///< ClothWindModel::elapsed() for this frame.

/// The CPU's hashNoise (cloth_wind_model.cpp): integer bit-mixing, [0, 1).
float hashNoise(float x, float y)
{
    uint h = floatBitsToUint(x) * 0x45d9f3bu + floatBitsToUint(y) * 0x119de1f3u;
    h ^= h >> 16;
    h *= 0x45d9f3bu;
    h ^= h >> 16;
    return float(h & 0x00FFFFFFu) / 16777216.0;
}

void main()
{
    uint ti = gl_GlobalInvocationID.x;
    if (ti >= u_triCount) return;

    const float kTwoThirds = uintBitsToFloat(0x3F2AAAABu);  // The CPU's 2.0f / 3.0f.
    precise vec3 s = positions[indices[ti * 3u]].xyz
                   + positions[indices[ti * 3u + 1u]].xyz
                   + positions[indices[ti * 3u + 2u]].xyz;
    precise float noiseX = fma(u_time, 1.1, s.x);
    precise float noiseY = fma(u_time, 0.8, s.y * kTwoThirds);
    triangleTurbulence[ti] = 0.5 + hashNoise(noiseX, noiseY);
}
