// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage.vert.glsl
/// @brief Foliage vertex shader — instanced grass/plants with wind animation, distance fade, and LOD crossfading.
#version 450 core

// Star mesh vertex attributes
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec2 a_texCoord;

// Per-instance attributes
layout(location = 3) in vec3 i_position;
layout(location = 4) in float i_rotation;
layout(location = 5) in float i_scale;
layout(location = 6) in vec3 i_colorTint;

uniform mat4 u_viewProjection;
uniform mat4 u_view;
uniform float u_time;
uniform vec3 u_windDirection;
uniform float u_windAmplitude;
uniform float u_windFrequency;
uniform float u_maxDistance;
uniform vec3 u_cameraPos;
uniform vec4 u_clipPlane;     // Water clip plane (0,0,0,0 = disabled)

out vec2 v_texCoord;
out vec3 v_colorTint;
out float v_alpha;
out vec3 v_fragPosition;
out float v_viewDepth;
out float v_heightAO;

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
    float heightFactor = foliageHeightFactor(a_position.y);

    // Distance-based alpha fade
    float dist = distance(u_cameraPos, i_position);
    v_alpha = 1.0 - smoothstep(u_maxDistance * 0.8, u_maxDistance, dist);

    vec4 worldPosition = vec4(worldPos, 1.0);
    gl_Position = u_viewProjection * worldPosition;

    // Water clip plane for reflection/refraction passes
    gl_ClipDistance[0] = dot(worldPosition, u_clipPlane);

    v_texCoord = a_texCoord;
    v_colorTint = i_colorTint;

    // Shadow + lighting data
    v_fragPosition = worldPos;
    v_viewDepth = -(u_view * vec4(worldPos, 1.0)).z;

    // Height-based ambient occlusion: dark at base, bright at tip
    v_heightAO = pow(clamp(heightFactor, 0.0, 1.0), 1.5);
}
