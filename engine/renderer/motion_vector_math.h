// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_vector_math.h
/// @brief CPU spec for the motion-vector math (Slice R1), pinned against the GLSL.
///
/// The geometry-pass motion output (scene.vert.glsl / scene.frag.glsl) and the
/// motion-combine pass (motion_vectors.frag.glsl) are mirrored here as pure
/// functions so a GL-free parity test can pin the math (project Rule 7: dual
/// CPU-spec / GPU-runtime impl with a parity test). Design:
/// docs/phases/phase_10_rendering_design.md §4 (R1) and §9 (R2).
#pragma once

#include <glm/glm.hpp>

#include <vector>

namespace Vestige
{

/// @brief Perspective divide with the conventional 1e-6 |w| guard.
/// Mirrors `safeClipDivide` in the motion fragment shaders: a vertex on or behind
/// the camera plane (w ~= 0) would divide-by-zero to NaN/Inf, which bleeds into
/// neighbours via bilinear sampling — so it clamps to (0,0) instead.
/// TODO: revisit clip-divide epsilon via Formula Workbench once reference data exists.
inline glm::vec2 safeClipDivide(const glm::vec4& clip)
{
    return (glm::abs(clip.w) > 1e-6f) ? glm::vec2(clip.x / clip.w, clip.y / clip.w)
                                      : glm::vec2(0.0f);
}

/// @brief The motion of a point that had no place on the previous screen, being
///        beside or behind that camera. It points off the screen, where the TAA
///        resolve takes no history. Mirrored in the motion fragment shaders.
inline constexpr glm::vec2 OFF_SCREEN_MOTION{2.0f, 2.0f};

/// @brief Screen-space motion between two clip positions of one point. Mirrors the
///        motion block of scene.frag.glsl.
inline glm::vec2 clipMotionUV(const glm::vec4& currentClip, const glm::vec4& prevClip)
{
    if (prevClip.w <= 1e-6f)
    {
        return OFF_SCREEN_MOTION;
    }
    const glm::vec2 currUV = safeClipDivide(currentClip) * 0.5f + 0.5f;
    const glm::vec2 prevUV = safeClipDivide(prevClip) * 0.5f + 0.5f;
    return currUV - prevUV;
}

/// @brief How far the camera moves (metres) or turns in one frame before it counts
///        as a cut. Above any walk, sprint or mouse turn: a sprint covers 3 m in
///        half a second. Below it the motion vectors follow the camera.
inline constexpr float CAMERA_CUT_DISTANCE = 3.0f;
inline constexpr float CAMERA_CUT_DEGREES = 45.0f;

/// @brief True when the camera jumped between two frames, as in a teleport or a
///        change of view, so the previous picture says nothing about the new one.
/// @param prevView The previous frame's view matrix (rotation and translation only).
/// @param view     This frame's.
inline bool isCameraCut(const glm::mat4& prevView, const glm::mat4& view)
{
    const glm::mat3 prevAxes(prevView);
    const glm::mat3 axes(view);
    const glm::vec3 prevPosition = -(glm::transpose(prevAxes) * glm::vec3(prevView[3]));
    const glm::vec3 position = -(glm::transpose(axes) * glm::vec3(view[3]));
    if (glm::distance(prevPosition, position) > CAMERA_CUT_DISTANCE)
    {
        return true;
    }
    // The turn that takes one set of axes to the other has a trace of 1 + 2 cos(angle).
    const glm::mat3 turn = axes * glm::transpose(prevAxes);
    const float cosAngle = (turn[0][0] + turn[1][1] + turn[2][2] - 1.0f) * 0.5f;
    return cosAngle < glm::cos(glm::radians(CAMERA_CUT_DEGREES));
}

/// @brief Screen-space motion vector (currentUV - previousUV) for a single
///        object-space point, the value the geometry pass writes to the motion
///        attachment's `.rg`.
///
/// @param model              Current-frame model matrix.
/// @param prevModel          Previous-frame model matrix (== model for static /
///                           first-frame / missing-from-cache objects → zero object motion).
/// @param viewProjection     Current-frame view-projection, without the TAA jitter.
/// @param prevViewProjection Previous-frame view-projection, without the TAA jitter.
/// @param objSpacePos        The **base** (pre-skin / pre-morph) object-space position —
///                           skinned/morph meshes deliberately get rigid-body motion in R1,
///                           matching the overlay (R2 adds animated-pose motion).
/// @return UV-space motion, or OFF_SCREEN_MOTION when the point was behind the previous camera.
inline glm::vec2 computeMotionVectorUV(const glm::mat4& model,
                                       const glm::mat4& prevModel,
                                       const glm::mat4& viewProjection,
                                       const glm::mat4& prevViewProjection,
                                       const glm::vec3& objSpacePos)
{
    const glm::vec4 basePos(objSpacePos, 1.0f);
    const glm::vec4 currentClip = viewProjection * (model * basePos);
    const glm::vec4 prevClip = prevViewProjection * (prevModel * basePos);
    return clipMotionUV(currentClip, prevClip);
}

/// @brief Morph + skin a single base object-space position, mirroring the GLSL
///        morph block + bone-blend in scene.vert.glsl (Slice R2 CPU parity,
///        phase_10_rendering_design.md §9.8).
///
/// Positions only — the prev/current motion terms need no normals, matching the
/// prev block in the shader. `morphPosDeltas[i]` is this vertex's position delta for
/// morph target `i` (same vec4.xyz the SSBO holds), gated by `morphWeights[i] != 0`.
///
/// @param basePos       Raw (pre-morph, pre-skin) object-space position.
/// @param morphWeights  Per-target blend weights (empty ⇒ no morph).
/// @param morphPosDeltas Per-target position delta for THIS vertex (size == morphWeights).
/// @param bonePalette   Bone matrix palette (may be null when hasBones is false).
/// @param boneIds       Four joint indices for this vertex.
/// @param boneWeights   Four joint blend weights.
/// @param hasBones      Whether to apply the bone blend.
inline glm::vec3 morphAndSkinPosition(const glm::vec3& basePos,
                                      const std::vector<float>& morphWeights,
                                      const std::vector<glm::vec3>& morphPosDeltas,
                                      const glm::mat4* bonePalette,
                                      const glm::ivec4& boneIds,
                                      const glm::vec4& boneWeights,
                                      bool hasBones)
{
    glm::vec3 morphed = basePos;
    for (size_t i = 0; i < morphWeights.size() && i < morphPosDeltas.size(); ++i)
    {
        if (morphWeights[i] != 0.0f)
        {
            morphed += morphWeights[i] * morphPosDeltas[i];
        }
    }

    if (hasBones && bonePalette)
    {
        const glm::mat4 bt = boneWeights.x * bonePalette[boneIds.x]
                           + boneWeights.y * bonePalette[boneIds.y]
                           + boneWeights.z * bonePalette[boneIds.z]
                           + boneWeights.w * bonePalette[boneIds.w];
        return glm::vec3(bt * glm::vec4(morphed, 1.0f));
    }
    return morphed;
}

/// @brief Screen-space motion (currentUV - previousUV) from already-posed object-space
///        positions — the Slice R2 animated-pose form. The current term uses this
///        frame's skinned/morphed position (== gl_Position's object source) and the
///        previous term uses last frame's skinned/morphed position; identical structure
///        to computeMotionVectorUV but with per-frame posed positions instead of the
///        single raw base. When the two posed positions are equal (static pose) this
///        reduces EXACTLY to computeMotionVectorUV evaluated at that posed position.
inline glm::vec2 computeAnimatedMotionVectorUV(const glm::mat4& model,
                                               const glm::mat4& prevModel,
                                               const glm::mat4& viewProjection,
                                               const glm::mat4& prevViewProjection,
                                               const glm::vec3& currentPosedPos,
                                               const glm::vec3& prevPosedPos)
{
    const glm::vec4 currentClip = viewProjection * (model * glm::vec4(currentPosedPos, 1.0f));
    const glm::vec4 prevClip = prevViewProjection * (prevModel * glm::vec4(prevPosedPos, 1.0f));
    return clipMotionUV(currentClip, prevClip);
}

/// @brief Normal-divergence disocclusion confidence, V_mask = α(1 − n_cur·n_prev).
///        The rule for one pair of normals, as taa_resolve.frag.glsl applies it: a
///        zero-length normal on either side (the cleared sentinel for
///        cloth/terrain/sky/transparent) yields 0 (history untouched);
///        otherwise α scales (1 − clamped normalized dot), itself clamped to [0,1].
///        The shader's nCur is not always the pixel's own: where that one disagrees
///        with nPrev it takes the best match among the pixels around it that move
///        alike. test_taa_resolve.cpp covers that search on the shader itself.
///        feedback is multiplied by (1 − V_mask), so larger V_mask ⇒ more history rejection.
inline float computeDisocclusionVMask(float alpha,
                                      const glm::vec3& nCur,
                                      const glm::vec3& nPrev)
{
    if (glm::dot(nCur, nCur) <= 0.01f || glm::dot(nPrev, nPrev) <= 0.01f)
    {
        return 0.0f;   // zero-length sentinel ⇒ disabled (R1 behaviour preserved)
    }
    const float ndot = glm::clamp(glm::dot(glm::normalize(nCur), glm::normalize(nPrev)), 0.0f, 1.0f);
    return glm::clamp(alpha * (1.0f - ndot), 0.0f, 1.0f);
}

/// @brief How much nearer than the object that wrote motion the visible surface may be
///        and still count as that object, as a share of its distance. Only has to exceed
///        the motion attachment's half-float rounding of the depth.
///        motionDepthTolerance() picks the one the shader gets.
inline constexpr float MOTION_DEPTH_TOLERANCE = 0.005f;

/// @brief The same for an orthographic view. Its depth falls evenly from the near to
///        the far plane, so a share of it is that share of the whole range (0.6 m of
///        1000 m); this is just above the rounding.
inline constexpr float MOTION_DEPTH_TOLERANCE_ORTHOGRAPHIC = 0.0006f;

/// @brief The tolerance for a depth that @a projection drew.
inline float motionDepthTolerance(const glm::mat4& projection)
{
    return projection[2][3] == 0.0f ? MOTION_DEPTH_TOLERANCE_ORTHOGRAPHIC
                                    : MOTION_DEPTH_TOLERANCE;
}

/// @brief The projection the sky is drawn with. An orthographic view shows the sky as a
///        45-degree perspective camera sees it (skybox.vert.glsl), so its motion when the
///        camera turns is that camera's.
/// @param projection The view's own projection, returned as it is for a perspective one.
inline glm::mat4 skyProjection(const glm::mat4& projection)
{
    if (projection[2][3] != 0.0f)
    {
        return projection;
    }
    constexpr float FOCAL = 2.41421356f;  // mirrors the constant in skybox.vert.glsl
    glm::mat4 sky(0.0f);
    sky[0][0] = FOCAL * projection[0][0] / projection[1][1];
    sky[1][1] = FOCAL;
    sky[2][3] = -1.0f;
    sky[3][2] = 1.0f;  // reversed depth: the sky, infinitely far away, is at 0
    return sky;
}

/// @brief The motion-combine selector (mirrors phase_10_rendering_design.md §4.4
///        and motion_vectors.frag.glsl).
///
/// Chooses the final motion value per pixel: opaque renderItems that wrote object
/// motion (coverage flag set) win while they are still the visible surface;
/// everything else (sky / cloth / terrain / foliage / water /
/// particles, and behind depth-write-off transparent geometry) falls back to the
/// camera-reprojection motion.
///
/// @param coverageFlag  The motion attachment's `.b` — 1.0 where the opaque pass wrote.
/// @param sceneMotion   The motion attachment's `.rg` (object motion).
/// @param writtenDepth  The motion attachment's `.a`: the depth of the object that wrote it.
/// @param depth         Resolved scene depth (reverse-Z: sky == far == 0).
/// @param cameraMotion  Camera-reprojection motion for this pixel (from depth).
/// @param depthTolerance motionDepthTolerance() of the view's projection.
inline glm::vec2 combineMotion(float coverageFlag,
                               const glm::vec2& sceneMotion,
                               float writtenDepth,
                               float depth,
                               const glm::vec2& cameraMotion,
                               float depthTolerance = MOTION_DEPTH_TOLERANCE)
{
    // Reversed depth: a surface drawn in front has the larger value.
    if (coverageFlag > 0.5f && depth <= writtenDepth * (1.0f + depthTolerance))
    {
        return sceneMotion;          // opaque renderItem wrote object motion
    }
    return cameraMotion;             // sky / cloth / terrain / etc. + behind transparent
}

} // namespace Vestige
