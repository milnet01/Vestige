// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file particle.frag.glsl
/// @brief Particle fragment shader with texture support and soft particles.
#version 450 core

in vec2 v_texCoord;
in vec4 v_color;
in float v_normalizedAge;  // Not read yet: reserved for the age-driven effects in phase_06_design.md.

out vec4 fragColor;

uniform sampler2D u_texture;
uniform bool u_hasTexture;

// Soft particles (depth-based fade at geometry intersections)
uniform bool u_softParticles;
uniform sampler2D u_depthTexture;
uniform vec2 u_screenSize;
uniform vec4 u_depthTerms;  // depthTerms() of the scene's projection
uniform float u_softDistance;

/// Distance in front of the camera of a stored depth (viewDepth in camera.h).
float viewDepthOf(float depth)
{
    return (u_depthTerms.z - depth * u_depthTerms.w) / (u_depthTerms.x - depth * u_depthTerms.y);
}

void main()
{
    vec4 color = v_color;

    if (u_hasTexture)
    {
        color *= texture(u_texture, v_texCoord);
    }
    else
    {
        // Default circular soft particle (no texture)
        float dist = length(v_texCoord - vec2(0.5));
        float alpha = 1.0 - smoothstep(0.3, 0.5, dist);
        color.a *= alpha;
    }

    // Soft particles: fade when close to scene geometry
    if (u_softParticles)
    {
        vec2 screenUV = gl_FragCoord.xy / u_screenSize;
        float sceneDepth = texture(u_depthTexture, screenUV).r;
        float particleDepth = gl_FragCoord.z;

        // Particle is in front when particleDepth > sceneDepth (reverse-Z)
        float linearScene = viewDepthOf(max(sceneDepth, 0.00001));
        float linearParticle = viewDepthOf(max(particleDepth, 0.00001));
        float depthDiff = linearScene - linearParticle;

        float softFactor = smoothstep(0.0, u_softDistance, depthDiff);
        color.a *= softFactor;
    }

    // Discard fully transparent fragments
    if (color.a < 0.001)
    {
        discard;
    }

    fragColor = color;
}
