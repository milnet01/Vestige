// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_shadow.frag.glsl
/// @brief Terrain shadow fragment shader: depth, and no bounced light.
#version 450 core

// The shadow map's bounced-light layer (see shadow_depth.frag.glsl). Alpha 0
// marks a texel the light-bounce pass skips: the ground does not bounce light
// into the scene yet (docs/phases/phase_13_worldspace_gi_design.md, slice G1t).
layout(location = 0) out vec4 fluxOut;

void main()
{
    fluxOut = vec4(0.0);
    // Depth is written automatically by the fixed-function depth test.
}
