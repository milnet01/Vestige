// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file taa_resolve.frag.glsl
/// @brief Temporal anti-aliasing resolve — blends current frame with clamped history using YCoCg variance clipping.
#version 450 core

in vec2 v_texCoord;

uniform sampler2D u_currentTexture;       // Current frame HDR
uniform sampler2D u_historyTexture;       // Previous frame TAA output
uniform sampler2D u_motionVectorTexture;  // Per-pixel motion in UV space
uniform float u_feedbackFactor;           // History blend weight (e.g. 0.9)
uniform vec2 u_texelSize;                 // 1.0 / resolution

// Slice R2: normal-based disocclusion (V_mask = α(1 − n_cur·n_prev)).
uniform sampler2D u_currentNormal;        // This frame's geometric world normal (scene att2)
uniform sampler2D u_prevNormal;           // Last frame's normal (blitted), sampled at historyUV
uniform float u_disocclusionAlpha;        // α — disocclusion strength (Formula Workbench, phase_10_rendering_design.md §9.5)

out vec4 fragColor;

// --- Color space conversions (YCoCg gives tighter variance bounds than RGB) ---

vec3 rgbToYCoCg(vec3 rgb)
{
    return vec3(
         0.25 * rgb.r + 0.5 * rgb.g + 0.25 * rgb.b,
         0.5  * rgb.r                - 0.5  * rgb.b,
        -0.25 * rgb.r + 0.5 * rgb.g - 0.25 * rgb.b
    );
}

vec3 yCoCgToRgb(vec3 ycocg)
{
    float y  = ycocg.x;
    float co = ycocg.y;
    float cg = ycocg.z;
    return vec3(y + co - cg, y + cg, y - co - cg);
}

// --- Catmull-Rom bicubic sampling (5 bilinear taps, sharper than bilinear) ---
// Based on Matt Pettineo's optimized 5-tap Catmull-Rom using hardware bilinear.

vec3 sampleCatmullRom(sampler2D tex, vec2 uv, vec2 texSize)
{
    vec2 samplePos = uv * texSize;
    vec2 texPos1 = floor(samplePos - 0.5) + 0.5;
    vec2 f = samplePos - texPos1;

    // Catmull-Rom weights
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);

    // Combine pairs of taps using bilinear filtering
    vec2 w12 = w1 + w2;
    vec2 offset12 = w2 / w12;

    vec2 texPos0 = (texPos1 - 1.0) / texSize;
    vec2 texPos3 = (texPos1 + 2.0) / texSize;
    vec2 texPos12 = (texPos1 + offset12) / texSize;

    // 5-tap pattern (center + 4 cardinal)
    vec3 result = vec3(0.0);
    result += texture(tex, vec2(texPos12.x, texPos0.y)).rgb  * w12.x * w0.y;
    result += texture(tex, vec2(texPos0.x,  texPos12.y)).rgb * w0.x  * w12.y;
    result += texture(tex, vec2(texPos12.x, texPos12.y)).rgb * w12.x * w12.y;
    result += texture(tex, vec2(texPos3.x,  texPos12.y)).rgb * w3.x  * w12.y;
    result += texture(tex, vec2(texPos12.x, texPos3.y)).rgb  * w12.x * w3.y;

    // Clamp to prevent negative values from the cubic filter
    return max(result, vec3(0.0));
}

void main()
{
    // Sample current frame
    vec3 currentColor = texture(u_currentTexture, v_texCoord).rgb;

    // --- 3x3 neighborhood sampling in YCoCg for variance clipping ---
    vec3 samples[9];
    int idx = 0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            vec2 offset = vec2(float(x), float(y)) * u_texelSize;
            samples[idx] = rgbToYCoCg(texture(u_currentTexture, v_texCoord + offset).rgb);
            idx++;
        }
    }

    // Compute mean and variance of the 3x3 neighborhood
    vec3 mean = vec3(0.0);
    vec3 sqMean = vec3(0.0);
    for (int i = 0; i < 9; i++)
    {
        mean += samples[i];
        sqMean += samples[i] * samples[i];
    }
    mean /= 9.0;
    sqMean /= 9.0;
    vec3 stddev = sqrt(max(sqMean - mean * mean, vec3(0.0)));

    // Variance clipping bounds (gamma=1.0 is tight, 1.25 is loose)
    float gamma = 1.0;
    vec3 clipMin = mean - gamma * stddev;
    vec3 clipMax = mean + gamma * stddev;

    // --- Reproject and sample history ---
    vec2 motion = texture(u_motionVectorTexture, v_texCoord).rg;
    vec2 historyUV = v_texCoord - motion;

    // Catmull-Rom bicubic sampling of history (sharper than bilinear)
    vec2 texSize = 1.0 / u_texelSize;
    vec3 historyColor = sampleCatmullRom(u_historyTexture, historyUV, texSize);

    // Clip history to neighborhood bounds in YCoCg
    vec3 historyYCoCg = rgbToYCoCg(historyColor);
    vec3 clippedHistory = clamp(historyYCoCg, clipMin, clipMax);
    historyColor = yCoCgToRgb(clippedHistory);

    // --- Feedback weight with confidence adjustments ---
    float feedback = u_feedbackFactor;

    // Reduce feedback when reprojected UV is outside the screen
    if (historyUV.x < 0.0 || historyUV.x > 1.0 || historyUV.y < 0.0 || historyUV.y > 1.0)
    {
        feedback = 0.0;
    }

    // Reduce feedback on fast motion (less reliable history).
    // TODO: revisit via Formula Workbench (motion falloff 0.5 per pixel and
    // clip-distance falloff 4.0 below, both hand-picked).
    float motionLength = length(motion * texSize);  // in pixels
    feedback *= 1.0 / (1.0 + motionLength * 0.5);

    // Reduce feedback when clipping moved the history color significantly
    float clipDist = length(historyYCoCg - clippedHistory);
    feedback *= 1.0 / (1.0 + clipDist * 4.0);

    // Slice R2: normal-divergence disocclusion. V_mask = α(1 − n_cur·n_prev) rejects
    // history where the surface normal changed (a swinging limb revealing background, or
    // a surface rotating in place — cases motion vectors alone can't flag). Only active
    // where opaque geometry wrote a real normal this frame; the cleared zero-length
    // sentinel (cloth/terrain/sky/transparent) leaves feedback untouched (R1 behaviour).
    vec3 nCur  = texture(u_currentNormal, v_texCoord).xyz;
    vec3 nPrev = texture(u_prevNormal,    historyUV).xyz;   // same reprojection as colour history
    float vMask = 0.0;
    // BOTH normals must be guarded. nPrev carries the same cleared zero-length
    // sentinel as nCur, and historyUV can also land off-screen -- normalize()
    // of a zero vector is NaN, and that NaN reaches feedback and then the
    // history texture, where the reprojection loop spreads it every frame. The
    // max() clamp below does NOT rescue it: max(NaN, 0.0) is not specified to
    // return 0.0 and does not on common drivers.
    if (dot(nCur, nCur) > 0.01 && dot(nPrev, nPrev) > 0.01)
    {
        float ndot = clamp(dot(normalize(nCur), normalize(nPrev)), 0.0, 1.0);
        vMask = clamp(u_disocclusionAlpha * (1.0 - ndot), 0.0, 1.0);
    }
    feedback *= (1.0 - vMask);

    // Blend
    vec3 result = mix(currentColor, historyColor, feedback);

    // NaN and Inf safety on the final result: one accumulated into history
    // would poison neighbouring samples forever under the reprojection loop.
    // isnan() replaces NaN explicitly, because GLSL leaves max() and clamp()
    // of a NaN undefined; the clamp then takes Inf to the half-float maximum
    // and negatives to 0, leaving valid HDR highlights alone.
    result = mix(result, vec3(0.0), isnan(result));
    result = clamp(result, vec3(0.0), vec3(65504.0));
    fragColor = vec4(result, 1.0);
}
