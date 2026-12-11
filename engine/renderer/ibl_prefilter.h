// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ibl_prefilter.h
/// @brief Shared cubemap-capture pieces for IBL environment maps and light probes.
///
/// EnvironmentMap and LightProbe both draw a unit cube around the origin once
/// per cubemap face: to capture the sky, to convolve irradiance, and to render
/// the GGX prefilter mip chain. The cube mesh, the six face views, the
/// projection and both draw loops live here so the two classes cannot drift.
#pragma once

#include "renderer/shader.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <functional>

namespace Vestige
{

/// @brief View matrix per cubemap face, in GL face order (+X, -X, +Y, -Y, +Z, -Z).
/// @return Six matrices.
const glm::mat4* iblCaptureViews();

/// @brief 90-degree square projection for cube captures.
glm::mat4 iblCaptureProjection();

/// @brief Creates the inward-facing capture cube (position only, attribute 0).
/// The caller owns and deletes @a vao and @a vbo.
void createIblCubeMesh(GLuint& vao, GLuint& vbo);

/// @brief Draws the capture cube created by createIblCubeMesh.
void drawIblCube(GLuint vao);

/// @brief Inputs for runIblFacePass.
struct IblFacePassParams
{
    const Shader* shader = nullptr;  ///< Already `use()`-d, with `u_projection` set.
    GLuint captureFbo = 0;
    GLuint captureRbo = 0;           ///< Resized to `resolution` and attached as depth.
    GLuint target = 0;               ///< Cubemap; mip 0 of each face is drawn.
    int resolution = 0;              ///< Edge length of mip 0.
    std::function<void()> drawCube;  ///< Per-face draw call.
};

/// @brief Draws `drawCube` once into mip 0 of each face of `target`.
///
/// Checks framebuffer completeness first and draws nothing when it fails.
/// Afterwards FBO 0 is bound and the viewport and `GL_CULL_FACE` are as the
/// caller had them.
/// @return False when the framebuffer is incomplete (logged).
bool runIblFacePass(const IblFacePassParams& params);

/// @brief Inputs for runIblPrefilterLoop.
struct IblPrefilterParams
{
    const Shader* shader = nullptr;         ///< Bound before the loop starts.
    GLuint captureFbo = 0;
    GLuint captureRbo = 0;                  ///< Attached as depth; resized per mip.
    GLuint prefilterMap = 0;                ///< The destination cubemap.
    int resolution = 0;                     ///< Mip 0 edge length.
    int mipLevels = 0;
    std::function<void()> drawCube;         ///< Per-face draw call.
};

/// @brief Renders the GGX prefilter mip chain: for each mip of
/// `prefilterMap`, sets `u_roughness` from the mip index and draws
/// `drawCube` once into each face.
///
/// Like runIblFacePass, it attaches its own depth buffer and checks framebuffer
/// completeness first, drawing nothing when that fails.
///
/// Preconditions:
///  - `params.shader` is already `use()`-d and has `u_projection`,
///    `u_envResolution`, `u_environmentMap` set.
///  - Caller has already bound the source cubemap to texture unit 0.
///
/// Postconditions:
///  - FBO 0 is bound, and the original viewport and `GL_CULL_FACE` state are
///    restored (the helper disables culling for the back-face cube draws).
/// @return False when the framebuffer is incomplete (logged).
bool runIblPrefilterLoop(const IblPrefilterParams& params);

} // namespace Vestige
