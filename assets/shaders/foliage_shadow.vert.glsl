// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_shadow.vert.glsl
/// @brief Foliage shadow depth vertex shader — same wind animation as main pass.
#version 450 core

// Star mesh vertex attributes
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec2 a_texCoord;

// Per-instance attributes
layout(location = 3) in vec3 i_position;
layout(location = 4) in float i_rotation;
layout(location = 5) in float i_scale;

uniform mat4 u_lightSpaceMatrix;
uniform float u_time;
uniform vec3 u_windDirection;
uniform float u_windAmplitude;
uniform float u_windFrequency;

out vec2 v_texCoord;

// Wind-sway weight: 0 at the base, about 1 at the tip.
float foliageHeightFactor(float localY)
{
    return localY * 2.5;
}

// Instance Y rotation, scale and position, then wind sway on the upper part.
// foliage.vert.glsl and foliage_shadow.vert.glsl hold registered copies
// (tests/test_shader_copies_registry.cpp), so shadows follow the drawn blades.
vec3 foliageWorldPosition(vec3 localPos, vec3 instancePos, float rotation, float scale)
{
    float s = sin(rotation);
    float c = cos(rotation);
    vec3 rotated = vec3(
        localPos.x * c - localPos.z * s,
        localPos.y,
        localPos.x * s + localPos.z * c
    );
    vec3 worldPos = rotated * scale + instancePos;

    float windPhase = u_time * u_windFrequency
                    + instancePos.x * 0.5
                    + instancePos.z * 0.3;
    float windOffset = sin(windPhase) * u_windAmplitude * foliageHeightFactor(localPos.y);
    worldPos.xz += u_windDirection.xz * windOffset;
    return worldPos;
}

void main()
{
    vec3 worldPos = foliageWorldPosition(a_position, i_position, i_rotation, i_scale);
    gl_Position = u_lightSpaceMatrix * vec4(worldPos, 1.0);
    v_texCoord = a_texCoord;
}
