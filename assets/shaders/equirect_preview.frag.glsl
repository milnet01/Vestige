// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file equirect_preview.frag.glsl
/// @brief Equirectangular HDRI preview with rotation and exposure control.
#version 450 core

in vec2 v_texCoord;

out vec4 fragColor;

uniform sampler2D u_equirectMap;
uniform float u_exposure;    // EV stops
uniform float u_yaw;         // Horizontal rotation in radians
uniform float u_pitch;       // Vertical rotation in radians

const float PI = 3.14159265359;

void main()
{
    // Convert UV to spherical direction
    // UV (0,0) = bottom-left, (1,1) = top-right
    float theta = (v_texCoord.x - 0.5) * 2.0 * PI;  // [-PI, PI] longitude
    float phi = (v_texCoord.y - 0.5) * PI;            // [-PI/2, PI/2] latitude

    // Spherical to Cartesian
    vec3 dir;
    dir.x = cos(phi) * sin(theta);
    dir.y = sin(phi);
    dir.z = cos(phi) * cos(theta);

    // Pitch: rotate the view direction about the X axis (positive looks up),
    // so tilting turns the view over a pole instead of clamping at it.
    float cp = cos(u_pitch);
    float sp = sin(u_pitch);
    dir = vec3(dir.x, dir.y * cp + dir.z * sp, dir.z * cp - dir.y * sp);

    // Yaw: rotate about the vertical axis, after the pitch.
    float cy = cos(u_yaw);
    float sy = sin(u_yaw);
    dir = vec3(dir.x * cy + dir.z * sy, dir.y, dir.z * cy - dir.x * sy);

    // Convert direction back to equirectangular UV for sampling
    float sampleTheta = atan(dir.x, dir.z);
    float samplePhi = asin(clamp(dir.y, -1.0, 1.0));
    vec2 sampleUV = vec2(sampleTheta / (2.0 * PI) + 0.5,
                         samplePhi / PI + 0.5);

    vec3 color = texture(u_equirectMap, sampleUV).rgb;

    // Apply exposure
    color *= pow(2.0, u_exposure);

    // Reinhard tonemapping + gamma
    color = color / (color + vec3(1.0));
    color = pow(color, vec3(1.0 / 2.2));

    fragColor = vec4(color, 1.0);
}
