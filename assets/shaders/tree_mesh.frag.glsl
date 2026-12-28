// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tree_mesh.frag.glsl
/// @brief Tree mesh LOD fragment shader — albedo texture (or flat colour),
///        half-Lambert directional light, CSM shadow receive, alpha-cutout
///        leaves, and crossfade alpha. (phase_10_meadow_realism_c_trees_plants_design.md
///        §4.4/§4.6, 3D_E-0033)
#version 450 core

in vec3 v_normal;
in vec3 v_tangent;
in vec3 v_bitangent;
in vec3 v_worldPos;
in vec2 v_texCoord;
in float v_alpha;
in float v_viewDepth;

// Material
uniform sampler2D u_texture;
uniform bool u_hasTexture;
uniform vec3 u_albedo;        // fallback flat colour when no texture
uniform bool u_useAlphaTest;  // leaf cutout
uniform float u_alphaCutoff;
uniform vec3 u_cameraPos;

// Normal map (unit 1) — per-pixel surface relief on the flat leaf/bark cards
// so light plays across the canopy instead of sliding over a flat sheet (T8).
uniform sampler2D u_normalMap;
uniform bool u_hasNormalMap;

// T10: alpha-to-coverage soft leaf edges — active only in MSAA_4X (the only AA mode
// with a multisample scene FBO). In the other modes the leaf is a crisp opaque cutout.
uniform bool u_msaaActive;

// Directional light
uniform bool u_hasDirectionalLight;
uniform vec3 u_lightDirection;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;

const float PI = 3.14159265359;

// Cascaded shadow mapping (unit 3)
uniform bool u_hasShadows;
uniform sampler2DArray u_cascadeShadowMap;
uniform int u_cascadeCount;
uniform float u_cascadeSplits[4];
uniform mat4 u_cascadeLightSpaceMatrices[4];

out vec4 fragColor;

float interleavedGradientNoise(vec2 screenPos)
{
    return fract(52.9829189 * fract(dot(screenPos, vec2(0.06711056, 0.00583715))));
}

// T10 coverage-preservation (Ben Golus): the mip level at this fragment, so the
// leaf alpha can be rescaled to counter the mask thinning that mipping causes.
float calcMipLevel(vec2 texelCoord)
{
    vec2 dx = dFdx(texelCoord);
    vec2 dy = dFdy(texelCoord);
    float deltaMaxSq = max(dot(dx, dx), dot(dy, dy));
    return max(0.0, 0.5 * log2(deltaMaxSq));
}

int getCascadeIndex()
{
    float depth = abs(v_viewDepth);
    for (int i = 0; i < u_cascadeCount; i++)
    {
        if (depth < u_cascadeSplits[i])
            return i;
    }
    return u_cascadeCount - 1;
}

// 4-sample rotated-Poisson PCF, matching the foliage pass (plants design §4.6).
float calcTreeShadow()
{
    int cascade = getCascadeIndex();
    vec4 lightSpacePos = u_cascadeLightSpaceMatrices[cascade] * vec4(v_worldPos, 1.0);
    vec3 proj = lightSpacePos.xyz / lightSpacePos.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0)
        return 0.0;

    float bias = 0.003;
    vec2 texelSize = 1.0 / vec2(textureSize(u_cascadeShadowMap, 0).xy);

    float angle = interleavedGradientNoise(gl_FragCoord.xy) * 6.28318;
    float cosA = cos(angle);
    float sinA = sin(angle);
    mat2 rot = mat2(cosA, sinA, -sinA, cosA);

    const vec2 samples[4] = vec2[4](
        vec2(-0.94201624, -0.39906216),
        vec2( 0.94558609, -0.76890725),
        vec2(-0.09418410, -0.92938870),
        vec2( 0.34495938,  0.29387760));

    float shadow = 0.0;
    for (int i = 0; i < 4; i++)
    {
        vec2 offset = rot * samples[i] * 1.5 * texelSize;
        // The shadow map has one level; textureLod because main() discards first.
        float d = textureLod(u_cascadeShadowMap, vec3(proj.xy + offset, float(cascade)), 0.0).r;
        shadow += (proj.z - bias > d) ? 1.0 : 0.0;
    }

    float maxShadowDist = u_cascadeSplits[u_cascadeCount - 1];
    float fadeStart = maxShadowDist * 0.8;
    float shadowFade = 1.0 - smoothstep(fadeStart, maxShadowDist, abs(v_viewDepth));
    return shadow * 0.25 * shadowFade;
}

// Backlit glow factor for grass blades and leaf cards (3D_E-0874). viewDir
// points from the fragment to the camera, lightDir from the fragment toward the
// sun. Copied in grass.frag.glsl, foliage.frag.glsl and tree_mesh.frag.glsl;
// tests/test_shader_copies_registry.cpp keeps the copies equal and
// tests/test_foliage_translucency.cpp pins the behaviour. The glow fades in as
// the sun clears the horizon; below it no sunlight reaches the blades.
// TODO: revisit via Formula Workbench (fade width 0.1, power 3, 0.4).
float grassTranslucency(vec3 viewDir, vec3 lightDir)
{
    float viewLightAlign = pow(max(dot(viewDir, -lightDir), 0.0), 3.0);
    float sunAboveHorizon = smoothstep(0.0, 0.1, lightDir.y);
    return sunAboveHorizon * viewLightAlign * 0.4;
}

void main()
{
    // Everything that needs the neighbouring pixels (mip-mapped samples,
    // dFdx, fwidth) comes before the first discard: once a pixel is discarded,
    // its neighbours' derivatives are undefined.
    vec3 base;
    float texAlpha = 1.0;
    float cov = 1.0;   // T10 alpha-to-coverage edge coverage (leaf cards)
    if (u_hasTexture)
    {
        vec4 texel = texture(u_texture, v_texCoord);
        base = texel.rgb;
        texAlpha = texel.a;
        if (u_useAlphaTest)
        {
            // T10 coverage-preservation: mips wash out the leaf mask with distance,
            // thinning the canopy. Rescale by the mip level to hold density
            // (Ben Golus, _MipScale = 0.25).
            vec2 texSize = vec2(textureSize(u_texture, 0));
            texAlpha *= 1.0 + calcMipLevel(v_texCoord * texSize) * 0.25;
            // One-pixel-wide soft coverage for alpha-to-coverage (used only in MSAA_4X;
            // in the other AA modes fragColor.a stays 1.0 → crisp opaque cutout).
            cov = clamp((texAlpha - u_alphaCutoff) / max(fwidth(texAlpha), 1e-4) + 0.5, 0.0, 1.0);
        }
    }
    else
    {
        base = u_albedo;
    }
    vec3 normalTexel = vec3(0.0);
    if (u_hasDirectionalLight && u_hasNormalMap)
    {
        // Leaf cards fetch one mip coarser (+1 bias) to curb high-frequency
        // shimmer; bark 0.
        normalTexel = texture(u_normalMap, v_texCoord, u_useAlphaTest ? 1.0 : 0.0).xyz;
    }

    // T9 — screen-door LOD crossfade
    // (phase_10_meadow_realism_c_trees_closeup_design.md §4.2). v_alpha is a
    // SIGNED dissolve: +1 = solid (never discards). During a crossfade band the two
    // tiers form a COMPLEMENTARY partition of the dither so exactly one draws per
    // pixel (no holes, no double-draw): the OUTGOING tier carries +(1-t) and keeps
    // noise < v_alpha; the INCOMING tier carries -(1-t) and keeps noise >= |v_alpha|.
    // Two unsigned alphas (1-t and t) would both keep the low-noise band and leave
    // about half the pixels empty at t = 0.5.
    float dither = interleavedGradientNoise(gl_FragCoord.xy);
    if (v_alpha >= 0.0)
    {
        if (dither >= v_alpha) discard;   // outgoing / solid: keep noise < v_alpha
    }
    else
    {
        if (dither < -v_alpha) discard;   // incoming: keep noise >= |v_alpha|
    }
    if (u_hasTexture && u_useAlphaTest && texAlpha < u_alphaCutoff)
        discard;

    vec3 finalColor;
    if (u_hasDirectionalLight)
    {
        vec3 Ng = normalize(v_normal);
        // Per-pixel normal from the tangent-space map (T8). No viewer flip: the
        // leaf term below is abs()-based (two-sided) so a per-pixel N inherits the
        // "backlit underside never black" guarantee by construction.
        vec3 N;
        if (u_hasNormalMap)
        {
            mat3 TBN = mat3(normalize(v_tangent), normalize(v_bitangent), Ng);
            vec3 nts = normalTexel * 2.0 - 1.0;
            N = normalize(TBN * nts);
        }
        else
        {
            N = Ng;
        }
        vec3 L = normalize(-u_lightDirection);

        // Leaf cards (u_useAlphaTest) are two-sided stand-ins for a rounded leaf
        // cluster: light whichever side faces the sun so a backlit underside
        // never collapses to black (a signed N·L drops to ~0 there, leaving only
        // ambient). Opaque bark is one-sided — keep the signed half-Lambert so
        // its shaded side stays dark.
        float NdotL = u_useAlphaTest
            ? abs(dot(N, L)) * 0.5 + 0.5
            : dot(N, L) * 0.5 + 0.5;

        // Backlit translucency: thin leaves glow when the sun sits behind them
        // and above the horizon. Bark is opaque — no transmission.
        vec3 V = normalize(u_cameraPos - v_worldPos);
        float trans = u_useAlphaTest ? grassTranslucency(V, L) : 0.0;

        float shadow = u_hasShadows ? calcTreeShadow() : 0.0;

        vec3 ambient = base * u_ambientColor;
        vec3 direct = base / PI * NdotL * u_lightColor;
        vec3 transmission = base / PI * trans * u_lightColor;
        // TODO: revisit via Formula Workbench (shadow strength 0.65, hand-picked;
        // the same value is in foliage.frag, grass.frag and tree_mesh.frag).
        finalColor = ambient + (direct + transmission) * (1.0 - shadow * 0.65);
    }
    else
    {
        finalColor = base;
    }

    // Single mode-selected alpha write (T10): A2C edge coverage for leaf cards in
    // MSAA_4X, else opaque. The T9 dissolve is a discard (above), so it composes with
    // this without a second alpha write — the dissolve picks which fragments survive,
    // this sets the surviving leaf's edge coverage.
    fragColor = vec4(finalColor, (u_msaaActive && u_useAlphaTest) ? cov : 1.0);
}
