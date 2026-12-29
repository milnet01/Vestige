// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_vectors.frag.glsl
/// @brief Motion-vector COMBINE pass (Slice R1).
///
/// Produces the final motion buffer TAA resolve samples: object motion where the
/// opaque scene pass wrote it (coverage flag set in the MRT attachment) and nothing
/// nearer was drawn over it since, and camera-reprojection motion everywhere
/// else (sky / cloth / terrain / foliage / water / particles, and behind
/// depth-write-off transparent geometry). This replaces the
/// old per-object overlay re-draw — the geometry pass now emits object motion via
/// MRT, and this pass just selects between that and the camera fallback.
#version 450 core

in vec2 v_texCoord;

uniform sampler2D u_depthTexture;         // Current frame depth (resolved)
uniform sampler2D u_sceneMotion;          // Scene-pass motion MRT (.rg motion, .b coverage, .a depth)
// Both without the TAA jitter, so a still camera gives zero motion.
uniform mat4 u_currentInvViewProjection;  // Inverse VP for this frame
uniform mat4 u_prevViewProjection;        // VP matrix from previous frame
// The same two for the sky (depth 0), which an orthographic view draws as a
// perspective camera sees it. The same matrices as above for a perspective view.
uniform mat4 u_currentInvSkyViewProjection;
uniform mat4 u_prevSkyViewProjection;

out vec4 fragColor;

// How much nearer than the object that wrote motion the visible surface may be and
// still count as that object, as a share of the depth: motionDepthTolerance() in
// motion_vector_math.h.
uniform float u_depthTolerance;

// Points off the screen, where the TAA resolve takes no history. Mirrors
// OFF_SCREEN_MOTION in motion_vector_math.h.
const vec2 OFF_SCREEN_MOTION = vec2(2.0);

void main()
{
    float depth = texture(u_depthTexture, v_texCoord).r;

    // Object motion from the opaque scene pass wins where its coverage flag is set,
    // unless terrain, grass or foliage was drawn in front of the object afterwards.
    vec4 sceneMotion = texture(u_sceneMotion, v_texCoord);
    if (sceneMotion.b > 0.5 && depth <= sceneMotion.a * (1.0 + u_depthTolerance))
    {
        fragColor = vec4(sceneMotion.rg, 0.0, 1.0);
        return;
    }

    // NDC position (current frame). With glClipControl [0,1], depth IS the NDC z.
    vec2 ndc = v_texCoord * 2.0 - 1.0;
    vec4 clipPos = vec4(ndc, depth, 1.0);

    // World position, not divided by w: the sky is at depth 0, where w is 0 and
    // xyz is the view direction, so it turns with the camera but does not shift
    // when the camera walks.
    bool isSky = depth == 0.0;
    vec4 worldPos = (isSky ? u_currentInvSkyViewProjection : u_currentInvViewProjection) * clipPos;

    // Project to previous frame's clip space
    vec4 prevClip = (isSky ? u_prevSkyViewProjection : u_prevViewProjection) * worldPos;
    if (prevClip.w <= 1e-6)
    {
        // Beside or behind the previous camera: no place on its screen.
        fragColor = vec4(OFF_SCREEN_MOTION, 0.0, 1.0);
        return;
    }
    prevClip /= prevClip.w;

    // Previous UV
    vec2 prevUV = prevClip.xy * 0.5 + 0.5;

    // Motion vector = current UV - previous UV
    vec2 motion = v_texCoord - prevUV;

    fragColor = vec4(motion, 0.0, 1.0);
}
