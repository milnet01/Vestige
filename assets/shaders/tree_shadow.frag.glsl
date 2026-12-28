// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tree_shadow.frag.glsl
/// @brief Tree shadow-caster fragment shader — alpha-tests leaf cutouts so only
///        leaf shapes cast, and writes RSM flux beside the hardware depth to
///        match the directional shadow map's MRT (shadow_depth.frag contract,
///        Phase 13 G1). phase_10_meadow_realism_c_trees_plants_design.md
///        §4.4/T4, 3D_E-0033.
#version 450 core

in vec2 v_texCoord;
in vec3 v_worldNormal;
in float v_alpha;   // signed crossfade dissolve (T9)

// Albedo (unit 0, like the scene/foliage caster): factor × optional texture.
uniform sampler2D u_texture;
uniform bool u_hasTexture;
uniform bool u_useAlphaTest;   // leaf materials (AlphaMode::MASK)
uniform float u_alphaCutoff;
uniform vec3 u_albedoFactor;

// Directional light: radiance (colour × intensity) + travel direction.
uniform vec3 u_lightRadiance;
uniform vec3 u_lightDir;

// RSM flux: albedo · radiance · max(0,N·L). RGB = flux, A = coverage marker.
layout(location = 0) out vec4 fluxOut;

// Copied from tree_mesh.frag (no shared GLSL #include) — the SAME dither the
// visible pass uses, so the shadow dissolves in lockstep with the canopy.
float interleavedGradientNoise(vec2 screenPos)
{
    return fract(52.9829189 * fract(dot(screenPos, vec2(0.06711056, 0.00583715))));
}

// Copied from tree_mesh.frag (no shared GLSL #include) — the mip level at this
// fragment, for the same coverage-preserving alpha rescale the visible pass
// applies. Here the derivatives are the shadow map's, so the rescale matches
// the mip this pass samples.
float calcMipLevel(vec2 texelCoord)
{
    vec2 dx = dFdx(texelCoord);
    vec2 dy = dFdy(texelCoord);
    float deltaMaxSq = max(dot(dx, dx), dot(dy, dy));
    return max(0.0, 0.5 * log2(deltaMaxSq));
}

// RSM flux for a directional light. Registered copy of shadow_depth.frag.glsl's
// giRsmFluxDirectional (tests/test_shader_copies_registry.cpp), whose CPU twin is
// pinned by test_gi_probe_gpu.cpp. @p lightDir is the direction the light travels.
vec4 giRsmFluxDirectional(vec3 albedo, vec3 radiance, vec3 normal, vec3 lightDir)
{
    vec3 N = normalize(normal);
    vec3 L = normalize(-lightDir);
    float nDotL = max(0.0, dot(N, L));
    return vec4(albedo * radiance * nDotL, 1.0);
}

void main()
{
    // The texture work comes before the first discard: once a pixel is
    // discarded, its neighbours' derivatives are undefined.
    vec3 albedo = u_albedoFactor;
    bool cutOut = false;
    if (u_hasTexture)
    {
        vec4 texel = texture(u_texture, v_texCoord);
        // Leaf cutout — drop transparent texels so only the leaf silhouette
        // casts (bark is opaque: u_useAlphaTest false → none dropped). Alpha is
        // rescaled by mip level as in tree_mesh.frag, so distant canopies cast
        // as densely as they draw (Ben Golus, _MipScale = 0.25).
        if (u_useAlphaTest)
        {
            vec2 texSize = vec2(textureSize(u_texture, 0));
            float texAlpha = texel.a * (1.0 + calcMipLevel(v_texCoord * texSize) * 0.25);
            cutOut = texAlpha < u_alphaCutoff;
        }
        albedo *= texel.rgb;
    }

    // T9 signed screen-door dissolve — matches tree_mesh.frag so the ground shadow
    // crossfades/fades with the drawn canopy instead of snapping at tier boundaries.
    float dither = interleavedGradientNoise(gl_FragCoord.xy);
    if (v_alpha >= 0.0)
    {
        if (dither >= v_alpha) discard;   // outgoing / solid: keep noise < v_alpha
    }
    else
    {
        if (dither < -v_alpha) discard;   // incoming: keep noise >= |v_alpha|
    }
    if (cutOut)
    {
        discard;
    }

    fluxOut = giRsmFluxDirectional(albedo, u_lightRadiance, v_worldNormal, u_lightDir);
    // Depth is written automatically by the fixed-function depth test.
}
