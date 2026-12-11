// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file caustics_params.h
/// @brief Water caustics settings shared by the scene and terrain shaders.
#pragma once

#include <glad/gl.h>
#include <glm/vec2.hpp>

namespace Vestige
{

class Shader;

/// @brief One frame's water caustics: where the water is and how its light
///        pattern looks. Renderer holds the frame's values; TerrainRenderer
///        is given a copy of them.
struct CausticsParams
{
    bool enabled = false;                    ///< Off until a water surface turns it on.
    float waterY = 0.0f;                     ///< World-space Y of the water surface.
    float time = 0.0f;                       ///< Seconds; animates the pattern.
    glm::vec2 center = glm::vec2(0.0f);      ///< XZ centre of the water surface.
    glm::vec2 halfExtent = glm::vec2(0.0f);  ///< Half width and half depth of the surface.
    float intensity = 0.15f;                 ///< Additive brightness of the pattern.
    float scale = 0.1f;                      ///< World-space tiling frequency.
    int quality = 0;                         ///< 0 = Full, 1 = Approximate, 2 = Simple.
};

/// @brief Sets the caustics uniforms of @p shader, which must be in use.
///
/// With caustics on and @p texture non-zero, binds @p texture to @p unit and
/// sets every caustics uniform. Otherwise sets u_causticsEnabled false, binds
/// @p offTexture to @p unit and sets u_causticsTex, so the declared sampler
/// stays valid.
void applyCausticsUniforms(const Shader& shader, const CausticsParams& params, int unit,
                           GLuint texture, GLuint offTexture);

} // namespace Vestige
