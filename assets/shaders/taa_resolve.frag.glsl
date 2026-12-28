// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file taa_resolve.frag.glsl
/// @brief Temporal anti-aliasing resolve — blends the current frame with history held
///        inside the range of colours around the pixel.
#version 450 core

in vec2 v_texCoord;

uniform sampler2D u_currentTexture;       // Current frame HDR
uniform sampler2D u_historyTexture;       // Previous frame TAA output
uniform sampler2D u_motionVectorTexture;  // Per-pixel motion in UV space
uniform float u_feedbackFactor;           // History blend weight (e.g. 0.95)
uniform vec2 u_texelSize;                 // 1.0 / resolution

// Slice R2: normal-based disocclusion (V_mask = α(1 − n_cur·n_prev)).
uniform sampler2D u_currentNormal;        // This frame's geometric world normal (scene att2)
uniform sampler2D u_prevNormal;           // Last frame's normal (blitted), sampled at historyUV
uniform float u_disocclusionAlpha;        // α — disocclusion strength (Formula Workbench, phase_10_rendering_design.md §9.5)

out vec4 fragColor;

// --- Color space conversions (YCoCg gives a tighter colour range than RGB) ---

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

// `peakLuma` gets the brightest luma among the five taps: the sampled place and the
// pixels beside it.
vec3 sampleCatmullRom(sampler2D tex, vec2 uv, vec2 texSize, out float peakLuma)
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
    vec3 up     = texture(tex, vec2(texPos12.x, texPos0.y)).rgb;
    vec3 left   = texture(tex, vec2(texPos0.x,  texPos12.y)).rgb;
    vec3 centre = texture(tex, vec2(texPos12.x, texPos12.y)).rgb;
    vec3 right  = texture(tex, vec2(texPos3.x,  texPos12.y)).rgb;
    vec3 down   = texture(tex, vec2(texPos12.x, texPos3.y)).rgb;
    vec3 result = up     * w12.x * w0.y
                + left   * w0.x  * w12.y
                + centre * w12.x * w12.y
                + right  * w3.x  * w12.y
                + down   * w12.x * w3.y;

    const vec3 TO_LUMA = vec3(0.25, 0.5, 0.25);  // the Y of rgbToYCoCg
    peakLuma = max(max(max(dot(up, TO_LUMA), dot(left, TO_LUMA)),
                       max(dot(right, TO_LUMA), dot(down, TO_LUMA))),
                   dot(centre, TO_LUMA));

    // Clamp to prevent negative values from the cubic filter
    return max(result, vec3(0.0));
}

// When light counts as new, in the 0..1 brightness of shownShare(), and the history
// weight it gets.
// TODO: revisit via Formula Workbench. Set from the shimmer of leaves and the
// brightness of a moving one-pixel spot; no reference data exists.
const float NEW_LIGHT_FROM = 0.1;
const float NEW_LIGHT_FULL = 0.3;
const float NEW_LIGHT_FEEDBACK = 0.9;

/// Roughly how bright a luminance is once tone-mapped (Reinhard).
float shownShare(float luma)
{
    return luma / (1.0 + luma);
}

/// This frame's colour, an overflow to Inf held to the half-float maximum: the
/// luminance weights below would turn it into NaN.
vec3 sampleCurrent(vec2 uv)
{
    return min(texture(u_currentTexture, uv).rgb, vec3(65504.0));
}

void main()
{
    // Sample current frame
    vec3 currentColor = sampleCurrent(v_texCoord);

    // --- Range of the 3x3 neighborhood in YCoCg ---
    // The full range, not mean +- standard deviation: a leaf or a blade thinner
    // than a pixel is in one of the nine samples but outside the deviation, and
    // clipping its history away makes it blink as the sub-pixel shift moves.
    vec3 currentYCoCg = rgbToYCoCg(currentColor);
    vec3 clipMin = currentYCoCg;
    vec3 clipMax = currentYCoCg;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            vec2 offset = vec2(float(x), float(y)) * u_texelSize;
            vec3 neighbour = rgbToYCoCg(sampleCurrent(v_texCoord + offset));
            clipMin = min(clipMin, neighbour);
            clipMax = max(clipMax, neighbour);
        }
    }

    // --- Reproject and sample history ---
    vec2 motion = texture(u_motionVectorTexture, v_texCoord).rg;
    vec2 historyUV = v_texCoord - motion;

    // Catmull-Rom bicubic sampling of history (sharper than bilinear)
    vec2 texSize = 1.0 / u_texelSize;
    float historyPeak;
    vec3 historyColor = sampleCatmullRom(u_historyTexture, historyUV, texSize, historyPeak);

    // Clip history to neighborhood bounds in YCoCg
    vec3 historyYCoCg = clamp(rgbToYCoCg(historyColor), clipMin, clipMax);
    historyColor = yCoCgToRgb(historyYCoCg);

    // --- Feedback weight with confidence adjustments ---
    // Neither motion nor a clipped history lowers it. The motion vectors say where
    // the history came from and the clip above bounds it where they cannot, while a
    // low weight shows the raw, shifted frame: the picture shimmers as it moves.
    float feedback = u_feedbackFactor;

    // Reduce feedback when reprojected UV is outside the screen
    if (historyUV.x < 0.0 || historyUV.x > 1.0 || historyUV.y < 0.0 || historyUV.y > 1.0)
    {
        feedback = 0.0;
    }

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
        nPrev = normalize(nPrev);
        float ndot = dot(normalize(nCur), nPrev);
        // On a silhouette the sub-pixel shift alone swaps which surface the pixel
        // sees, so history is kept if its surface is still next to the pixel. One
        // that moves differently (by half a pixel) has left it, and would trail.
        if (ndot < 0.99)
        {
            for (int y = -1; y <= 1; y++)
            {
                for (int x = -1; x <= 1; x++)
                {
                    vec2 offset = vec2(float(x), float(y)) * u_texelSize;
                    vec3 n = texture(u_currentNormal, v_texCoord + offset).xyz;
                    vec2 apart = texture(u_motionVectorTexture, v_texCoord + offset).rg - motion;
                    if (dot(n, n) > 0.01 && length(apart * texSize) < 0.5)
                    {
                        ndot = max(ndot, dot(normalize(n), nPrev));
                    }
                }
            }
        }
        ndot = clamp(ndot, 0.0, 1.0);
        vMask = clamp(u_disocclusionAlpha * (1.0 - ndot), 0.0, 1.0);
    }
    feedback *= (1.0 - vMask);

    // Light the history knows nothing of, here or beside: a spark, a raindrop or a
    // glint that has just arrived. Such things carry no motion of their own and are
    // gone by the next frame, so one frame has to show them.
    float currentLuma = max(currentYCoCg.x, 0.0);
    float newLight = smoothstep(NEW_LIGHT_FROM, NEW_LIGHT_FULL,
                                shownShare(currentLuma) - shownShare(max(historyPeak, 0.0)));
    feedback = min(feedback, mix(1.0, NEW_LIGHT_FEEDBACK, newLight));

    // Blend, each side weighted by 1 / (1 + luminance): the picture is tone-mapped
    // later, and without this one bright sample outweighs all the dark ones. For new
    // light that is the aim, so the weighting fades out.
    float currentWeight = (1.0 - feedback) * mix(1.0 / (1.0 + currentLuma), 1.0, newLight);
    float historyWeight = feedback * mix(1.0 / (1.0 + max(historyYCoCg.x, 0.0)), 1.0, newLight);
    vec3 result = (currentColor * currentWeight + historyColor * historyWeight)
                  / (currentWeight + historyWeight);

    // NaN and Inf safety on the final result: one accumulated into history
    // would poison neighbouring samples forever under the reprojection loop.
    // isnan() replaces NaN explicitly, because GLSL leaves max() and clamp()
    // of a NaN undefined; the clamp then takes Inf to the half-float maximum
    // and negatives to 0, leaving valid HDR highlights alone.
    result = mix(result, vec3(0.0), isnan(result));
    result = clamp(result, vec3(0.0), vec3(65504.0));
    fragColor = vec4(result, 1.0);
}
