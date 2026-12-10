// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file equirect_to_cubemap.h
/// @brief GPU conversion of an equirectangular sky into a cubemap.
#pragma once

#include "renderer/shader.h"

#include <glad/gl.h>

#include <string>

namespace Vestige
{

/// @brief Runs equirect_to_cubemap.comp.glsl, which fills a cubemap from an
///        equirectangular texture (3D_E-1190). Skybox falls back to its CPU
///        loop, the reference a parity test holds this to, when none is ready.
class EquirectToCubemap
{
public:
    /// @brief Loads the compute shader.
    /// @param computePath Path to equirect_to_cubemap.comp.glsl.
    /// @return True when it compiled and linked.
    bool init(const std::string& computePath);

    bool isReady() const { return m_ready; }

    /// @brief Writes all six faces of @p cubemap from @p equirectTexture.
    /// @param equirectTexture 2D texture sampling with linear filtering,
    ///        REPEAT across and CLAMP_TO_EDGE down.
    /// @param cubemap Cubemap with RGBA16F storage, @p faceSize square.
    /// Restores the program and texture unit 0's 2D texture it found, and
    /// leaves image unit 0 bound to nothing.
    void convert(GLuint equirectTexture, GLuint cubemap, int faceSize) const;

private:
    Shader m_shader;
    bool m_ready = false;
};

} // namespace Vestige
