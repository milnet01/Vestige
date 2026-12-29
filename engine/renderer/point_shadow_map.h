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

/// @brief How much nearer to the camera a light must be before it takes a
///        shadow map from another: a tenth of the other's distance. Without it,
///        small steps halfway between two lights draw a map again and again.
constexpr float POINT_SHADOW_TAKEOVER_MARGIN = 0.1f;

/// @brief Selects the maxCasters shadow-casting lights nearest to @p eye. Of
///        two equally near, the first in the list wins. Pure function — no GL
///        state, testable headlessly.
/// @param heldPositions Where the light each shadow map was last given to
///        stands. A light still there and still selected keeps its map, so
///        only a newcomer's map is drawn. A moved light may change maps: its
///        faces are drawn again anyway.
/// @param takeoverMargin How much nearer than a held light another must be to
///        take its map, as a fraction of the held light's distance. With 0 the
///        lights selected do not depend on @p heldPositions.
/// @return The index of the light each shadow map serves.
inline std::vector<int> selectShadowCastersFromLights(
    const std::vector<PointLight>& lights, int maxCasters, const glm::vec3& eye,
    const std::vector<glm::vec3>& heldPositions = {}, float takeoverMargin = 0.0f)
{
    constexpr size_t noMap = static_cast<size_t>(-1);
    struct Caster
    {
        int light;
        float distance;
        size_t map;
    };
    std::vector<Caster> casters;
    for (size_t i = 0; i < lights.size(); ++i)
    {
        if (lights[i].castsShadow)
        {
            casters.push_back({static_cast<int>(i), glm::distance(lights[i].position, eye), noMap});
        }
    }
    for (size_t map = 0; map < heldPositions.size(); ++map)
    {
        const auto held = std::find_if(casters.begin(), casters.end(), [&](const Caster& caster)
        {
            return caster.map == noMap
                && lights[static_cast<size_t>(caster.light)].position == heldPositions[map];
        });
        if (held != casters.end())
        {
            held->map = map;
            held->distance *= 1.0f - takeoverMargin;
        }
    }

    const size_t most = static_cast<size_t>(std::max(maxCasters, 0));
    if (casters.size() > most)
    {
        std::stable_sort(casters.begin(), casters.end(), [](const Caster& a, const Caster& b)
        {
            return a.distance < b.distance;
        });
        casters.resize(most);
        std::sort(casters.begin(), casters.end(), [](const Caster& a, const Caster& b)
        {
            return a.light < b.light;
        });
    }

    constexpr int noLight = -1;
    std::vector<int> result(casters.size(), noLight);
    for (const Caster& caster : casters)
    {
        if (caster.map < result.size())
        {
            result[caster.map] = caster.light;
        }
    }
    // The rest take the free maps in list order.
    for (const Caster& caster : casters)
    {
        if (caster.map >= result.size())
        {
            *std::find(result.begin(), result.end(), noLight) = caster.light;
        }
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
