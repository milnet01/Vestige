// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file point_shadow_map.h
/// @brief Omnidirectional shadow mapping using a depth cubemap for point lights.
#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include "renderer/light.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Configuration for point light shadow mapping.
struct PointShadowConfig
{
    int resolution = 1024;         // Cubemap face size (square)
    float nearPlane = 0.1f;
    float farPlane = 25.0f;
    /// Allocate and write the RSM flux colour target. Off while no pass reads
    /// it (the world-space GI consumer is parked); the map is then depth-only.
    bool writeFlux = false;
};

/// @brief Maximum number of point lights that can cast shadows simultaneously.
///        scene.frag.glsl holds the same value, hand-kept; raising it there
///        also needs a new branch in its calcPointShadow.
constexpr int MAX_POINT_SHADOW_LIGHTS = 2;

/// @brief Selects the maxCasters shadow-casting lights nearest to @p eye,
///        returning their indices in list order. Of two equally near, the first
///        in the list wins. Pure function — no GL state, testable headlessly.
inline std::vector<int> selectShadowCastersFromLights(
    const std::vector<PointLight>& lights, int maxCasters, const glm::vec3& eye)
{
    std::vector<int> result;
    for (int i = 0; i < static_cast<int>(lights.size()); ++i)
    {
        if (lights[static_cast<size_t>(i)].castsShadow)
        {
            result.push_back(i);
        }
    }
    const size_t most = static_cast<size_t>(std::max(maxCasters, 0));
    if (result.size() > most)
    {
        const auto squaredDistance = [&](int index)
        {
            const glm::vec3 toLight = lights[static_cast<size_t>(index)].position - eye;
            return glm::dot(toLight, toLight);
        };
        std::stable_sort(result.begin(), result.end(), [&](int a, int b)
        {
            return squaredDistance(a) < squaredDistance(b);
        });
        result.resize(most);
        // List order, not distance: a light must keep its shadow map while the
        // camera walks between two lights, or both maps are drawn again.
        std::sort(result.begin(), result.end());
    }
    return result;
}

/// @brief Manages an omnidirectional shadow map (depth cubemap FBO) for a point light.
class PointShadowMap
{
public:
    /// @brief Creates a point shadow map with the given configuration.
    /// @param config Shadow map settings.
    explicit PointShadowMap(const PointShadowConfig& config = PointShadowConfig());
    ~PointShadowMap();

    // Non-copyable
    PointShadowMap(const PointShadowMap&) = delete;
    PointShadowMap& operator=(const PointShadowMap&) = delete;

    PointShadowMap(PointShadowMap&& other) noexcept;
    PointShadowMap& operator=(PointShadowMap&& other) noexcept;

    /// @brief Computes the 6 light-space matrices for a given light position.
    /// @param lightPos World-space position of the point light.
    void update(const glm::vec3& lightPos);

    /// @brief Begins rendering to a specific cubemap face.
    /// @param face Cubemap face index (0-5: +X, -X, +Y, -Y, +Z, -Z).
    void beginFace(int face);

    /// @brief Ends rendering to the current face.
    void endFace();

    /// @brief Binds the shadow cubemap texture for sampling.
    /// @param textureUnit The texture unit to bind to.
    void bindShadowTexture(int textureUnit) const;

    /// @brief Gets the light-space matrix for a specific face.
    /// @param face Cubemap face index (0-5).
    const glm::mat4& getLightSpaceMatrix(int face) const;

    /// @brief Gets the configuration.
    const PointShadowConfig& getConfig() const;

    /// @brief True when @p face holds a drawing whose inputs hash to
    ///        @p signature, so drawing it again would change nothing.
    bool isFaceCurrent(int face, uint64_t signature) const;

    /// @brief Records that @p face now holds a drawing of @p signature.
    void markFaceDrawn(int face, uint64_t signature);

    /// @brief Raw RSM flux cubemap handle (RGBA16F). Each texel holds
    ///        `albedo · light-radiance · max(0,N·L) · attenuation` for the
    ///        surface closest to the light — the reflective-shadow-map term,
    ///        written for the planned world-space GI inject pass (3D_E-0021 G2);
    ///        nothing reads it at runtime yet. RGB = flux, A = 1 where geometry
    ///        wrote flux.
    ///        0 unless PointShadowConfig::writeFlux is set.
    GLuint fluxCubemap() const { return m_fluxCubemap; }

    /// @brief Raw depth cubemap handle; a texel no caster covers holds 1.
    ///        Tests read which texels a face's casters cover.
    GLuint depthCubemap() const { return m_depthCubemap; }

private:
    PointShadowConfig m_config;
    GLuint m_fbo = 0;
    GLuint m_depthCubemap = 0;
    GLuint m_fluxCubemap = 0;   ///< RSM flux colour attachment (RGBA16F, Phase 13 G1)
    glm::mat4 m_lightSpaceMatrices[6];
    glm::mat4 m_shadowProjection;
    uint64_t m_faceSignatures[6] = {};
    bool m_faceDrawn[6] = {};  ///< False until the face's first drawing
};

} // namespace Vestige
