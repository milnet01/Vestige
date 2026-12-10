// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file equirect_to_cubemap.comp.glsl
/// @brief Converts an equirectangular sky into the six faces of a cubemap
///        (3D_E-1190). One invocation per face texel; z is the face.
///
/// Mirrors the CPU reference in skybox.cpp (buildCubemapOnCpu), which a
/// parity test compares it against: the same face directions, the same
/// mapping to the source image, bilinear sampling that wraps across the
/// image's left and right edges and clamps at its top and bottom (the
/// sampler's REPEAT and CLAMP_TO_EDGE), and the same clamp to the largest
/// finite half float.
#version 450 core

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(binding = 0) uniform sampler2D u_equirect;
layout(binding = 0, rgba16f) uniform writeonly imageCube u_cubemap;

uniform int u_faceSize;

const float PI = 3.14159265358979323846;
const float HALF_FLOAT_MAX = 65504.0;  // largest finite half float

void main()
{
    ivec3 texel = ivec3(gl_GlobalInvocationID);
    if (texel.x >= u_faceSize || texel.y >= u_faceSize)
    {
        return;
    }

    // The numerator is a whole number, so a face of odd size gives its
    // centre texel exactly 0 on any GPU, whose division may be inexact.
    float size = float(u_faceSize);
    float u = (2.0 * float(texel.x) + 1.0 - size) / size;
    float v = (2.0 * float(texel.y) + 1.0 - size) / size;

    // OpenGL cubemap face order and orientation (spec table 8.19).
    vec3 dir;
    switch (texel.z)
    {
        case 0:  dir = vec3( 1.0,   -v,   -u); break;  // +X
        case 1:  dir = vec3(-1.0,   -v,    u); break;  // -X
        case 2:  dir = vec3(    u,  1.0,   v); break;  // +Y
        case 3:  dir = vec3(    u, -1.0,  -v); break;  // -Y
        case 4:  dir = vec3(    u,   -v, 1.0); break;  // +Z
        default: dir = vec3(   -u,   -v, -1.0); break; // -Z
    }
    dir = normalize(dir);

    // Row 0 of the source is the top of the image, the sky's zenith.
    // atan(0, 0) is undefined in GLSL; std::atan2 gives 0 there. A face
    // of odd size has a texel looking straight up or down.
    float phi = (dir.x == 0.0 && dir.z == 0.0) ? 0.0 : atan(dir.z, dir.x);
    float theta = asin(clamp(dir.y, -1.0, 1.0));
    vec2 uv = vec2(phi / (2.0 * PI) + 0.5, 0.5 - theta / PI);

    vec3 color = textureLod(u_equirect, uv, 0.0).rgb;
    color = clamp(color, vec3(0.0), vec3(HALF_FLOAT_MAX));
    imageStore(u_cubemap, texel, vec4(color, 1.0));
}
