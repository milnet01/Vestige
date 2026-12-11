// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file caustics_params.cpp
/// @brief Uploads the water caustics uniforms.
#include "renderer/caustics_params.h"
#include "renderer/shader.h"

namespace Vestige
{

void applyCausticsUniforms(const Shader& shader, const CausticsParams& params, int unit,
                           GLuint texture, GLuint offTexture)
{
    const bool on = params.enabled && texture != 0;
    shader.setBool("u_causticsEnabled", on);
    if (on)
    {
        glBindTextureUnit(static_cast<GLuint>(unit), texture);
        shader.setInt("u_causticsTex", unit);
        shader.setFloat("u_causticsScale", params.scale);
        shader.setFloat("u_causticsIntensity", params.intensity);
        shader.setFloat("u_causticsTime", params.time);
        shader.setFloat("u_waterY", params.waterY);
        shader.setVec2("u_waterCenter", params.center);
        shader.setVec2("u_waterHalfExtent", params.halfExtent);
        shader.setInt("u_causticsQuality", params.quality);
    }
    else
    {
        glBindTextureUnit(static_cast<GLuint>(unit), offTexture);
        shader.setInt("u_causticsTex", unit);
    }
}

} // namespace Vestige
