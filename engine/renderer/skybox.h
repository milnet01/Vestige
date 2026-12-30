// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skybox.h
/// @brief Skybox rendering with cubemap or procedural gradient.
#pragma once

#include <glad/gl.h>

#include <string>
#include <vector>

namespace Vestige
{

class EquirectToCubemap;

/// @brief Renders a skybox using either a cubemap texture or a procedural gradient.
class Skybox
{
public:
    Skybox();
    ~Skybox();

    // Non-copyable (owns GPU resources)
    Skybox(const Skybox&) = delete;
    Skybox& operator=(const Skybox&) = delete;

    /// @brief Loads a cubemap texture from 6 face images.
    /// @param faces File paths in order: +X, -X, +Y, -Y, +Z, -Z.
    /// @return True if all faces loaded successfully.
    bool loadCubemap(const std::vector<std::string>& faces);

    /// @brief Loads an equirectangular HDR/LDR image and converts it to a cubemap.
    /// @param path File path to equirectangular image (.hdr, .exr, .jpg, .png, etc.).
    /// @param converter Converts on the GPU when given and ready; otherwise a
    ///        CPU loop converts.
    /// @return True if loaded and converted successfully.
    bool loadEquirectangular(const std::string& path,
                             const EquirectToCubemap* converter = nullptr);

    /// @brief True when an equirect of this size can be converted: at least 1x2,
    ///        each side at most 16384, and at most 8192x4096 pixels in all.
    static bool equirectSizeAcceptable(int width, int height);

    /// @brief True when a cubemap face of this size can be loaded: square, at
    ///        least 1x1, and within the equirect path's side and pixel caps.
    static bool cubemapFaceSizeAcceptable(int width, int height);

    /// @brief Draws the skybox. Uses reverse-Z with GL_GEQUAL depth func.
    void draw() const;

    /// @brief Checks if a cubemap texture is loaded.
    bool hasTexture() const;

    /// @brief Gets the cubemap texture ID.
    GLuint getTextureId() const;

    /// @brief Brightest radiance the IBL capture keeps (3D_E-0772). The sun
    ///        lights the scene through its directional light, so letting the
    ///        HDRI's sun into the IBL as well would count it twice and seed
    ///        fireflies in the prefilter. The visible sky is not capped.
    static constexpr float IBL_MAX_RADIANCE = 50.0f;

private:
    void createCubeVAO();

    /// @brief loadCubemap() and loadEquirectangular(), but they may throw.
    bool readCubemap(const std::vector<std::string>& faces);
    bool readEquirectangular(const std::string& path, const EquirectToCubemap* converter);

    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_cubemapTexture = 0;
    bool m_hasTexture = false;
};

} // namespace Vestige
