// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cascaded_shadow_map.h
/// @brief Cascaded shadow maps for directional lights with frustum-fitted cascades.
#pragma once

#include "renderer/light.h"
#include "renderer/camera.h"
#include "utils/aabb.h"

#include <glm/glm.hpp>
#include <glad/gl.h>

#include <array>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Configuration for cascaded shadow mapping.
struct CascadedShadowConfig
{
    int resolution = 2048;          // Shadow map texture size per cascade (square)
    int cascadeCount = 4;           // Number of cascades (1-4)
    float shadowDistance = 150.0f;   // Maximum shadow distance from camera
    float splitLambda = 0.5f;       // Blend between logarithmic (1.0) and linear (0.0) splits
    /// Allocate and write the RSM flux colour target. Off while no pass reads
    /// it (the world-space GI consumer is parked); the map is then depth-only.
    bool writeFlux = false;
};

/// @brief Manages cascaded shadow maps for a directional light using a 2D texture array.
class CascadedShadowMap
{
public:
    /// @brief Creates a cascaded shadow map with the given configuration.
    explicit CascadedShadowMap(const CascadedShadowConfig& config = CascadedShadowConfig());
    ~CascadedShadowMap();

    // Non-copyable
    CascadedShadowMap(const CascadedShadowMap&) = delete;
    CascadedShadowMap& operator=(const CascadedShadowMap&) = delete;

    CascadedShadowMap(CascadedShadowMap&& other) noexcept;
    CascadedShadowMap& operator=(CascadedShadowMap&& other) noexcept;

    /// @brief Bit for cascade @p c in @ref update's cascadeMask.
    static constexpr uint32_t cascadeBit(int c) { return 1u << c; }

    /// @brief Every cascade refreshes — @ref update's default.
    static constexpr uint32_t ALL_CASCADES = ~0u;

    /// @brief Updates cascade light-space matrices from the camera frustum.
    /// @param light The directional light source.
    /// @param camera The main camera (defines the view frustum).
    /// @param aspectRatio Window aspect ratio for projection.
    /// @param cascadeMask Bitmask of cascades to recompute (see @ref cascadeBit);
    ///        a cascade whose bit is clear keeps its current matrix and texel size.
    /// @details A throttled cascade is re-rasterised only every N frames, so its
    /// depth layer holds geometry from an earlier frame. Recomputing its matrix on
    /// the frames in between would leave the sampling matrix describing a different
    /// volume than the depth it samples, which reads as shadows swimming against
    /// the geometry. Callers that stagger cascades must therefore clear the bit for
    /// every cascade they skip, so matrix and depth stay in lockstep (3D_E-0029).
    /// The splits are held to the same lockstep: the view-depth range a skipped
    /// cascade is picked for never leaves the range its matrix was built for.
    /// Split i moves to its new value only when cascades i and i + 1 both rebuild;
    /// when only one side rebuilds it moves only to grow that side. A rebuilt
    /// cascade's range is therefore never empty, though in a fast SDSM change a
    /// skipped cascade's range can shrink to nothing until it rebuilds.
    void update(const DirectionalLight& light, const Camera& camera, float aspectRatio,
                uint32_t cascadeMask = ALL_CASCADES);

    /// @brief Points every cascade at one light-space volume covering
    ///        `worldBounds`, for a probe bake (3D_E-0731).
    ///
    /// A bake renders from hundreds of probe positions, so cascades fitted to
    /// the main camera's frustum are the wrong shadow for almost all of them.
    /// After this call every cascade carries @ref computeBoundsMatrix and every
    /// split is @ref BAKE_SPLIT_DISTANCE, so a receiver at any view depth
    /// samples cascade 0 and no distance fade applies. The caller rasterises
    /// cascade 0 and must force the next @ref update to rebuild all cascades.
    void fitAllCascadesToBounds(const DirectionalLight& light, const AABB& worldBounds);

    /// @brief Far split written by @ref fitAllCascadesToBounds: beyond any view depth.
    static constexpr float BAKE_SPLIT_DISTANCE = 1.0e9f;

    /// @brief Sets tight depth bounds from SDSM analysis to optimize cascade distribution.
    /// When set, cascade splits are computed within [near, far] instead of
    /// [cameraNear, shadowDistance], giving better shadow resolution.
    /// @param near Nearest geometry distance (view-space).
    /// @param far Farthest geometry distance (view-space).
    void setDepthBounds(float near, float far);

    /// @brief Clears SDSM depth bounds, reverting to default cascade distribution.
    void clearDepthBounds();

    /// @brief Returns true if SDSM depth bounds are currently active.
    bool hasDepthBounds() const;

    /// @brief Begins rendering to a specific cascade layer.
    /// @param cascade Cascade index (0 = nearest).
    void beginCascade(int cascade);

    /// @brief Ends the current cascade render pass.
    void endCascade();

    /// @brief Binds the shadow depth texture array for sampling.
    /// @param textureUnit The texture unit to bind to.
    void bindShadowTexture(int textureUnit);

    /// @brief Gets the light-space matrix for a specific cascade.
    const glm::mat4& getLightSpaceMatrix(int cascade) const;

    /// @brief Gets the view-space split distance for a cascade's far boundary.
    float getCascadeSplit(int cascade) const;

    /// @brief Gets the number of cascades.
    int getCascadeCount() const;

    /// @brief Raw depth `sampler2DArray` handle, for passes that bind the
    ///        shadow map to a texture unit themselves (e.g. the volumetric
    ///        fog scatter pass) rather than via @ref bindShadowTexture. 0
    ///        until the first @ref update.
    GLuint depthTextureArray() const { return m_depthTextureArray; }

    /// @brief Raw RSM flux `sampler2DArray` handle (RGBA16F, one layer per
    ///        cascade). Each texel holds `albedo · light-radiance · max(0,N·L)`
    ///        for the surface closest to the light — the reflective-shadow-map
    ///        term, written for the planned world-space GI inject pass
    ///        (3D_E-0021 G2); nothing reads it at runtime yet. RGB = flux,
    ///        A = 1 where geometry wrote flux, 0
    ///        elsewhere. Co-sized with @ref depthTextureArray. 0 unless
    ///        CascadedShadowConfig::writeFlux is set.
    GLuint fluxTextureArray() const { return m_fluxTextureArray; }

    /// @brief Gets the world-space texel size for a cascade (for normal offset bias).
    float getTexelWorldSize(int cascade) const;

    /// @brief Gets the configuration (read-only).
    const CascadedShadowConfig& getConfig() const;

    /// @brief Whether cascade @p c re-rasterises on shadow frame @p frame
    ///        (counted from 1; a bake restarts the count at 0). The renderer's
    ///        shadow pass follows this schedule (3D_E-0029).
    static bool rebuildsOnFrame(int c, int cascadeCount, uint32_t frame, bool isBake);

    /// @brief Shadow casters drawn per cascade on @p frame: @p totalCasters
    ///        (summed over the cascades drawn) over the cascades that rebuilt.
    static int castersPerRebuiltCascade(int totalCasters, int cascadeCount,
                                        uint32_t frame, bool isBake);

    /// @brief Whether @p bounds can rasterise into a cascade drawn with the
    ///        orthographic @p lightSpaceMatrix. Tests the light-space X and Y
    ///        slabs only: the shadow pass clamps depth, so a caster in front of
    ///        the near plane still lands in the map.
    static bool boundsOverlapCascadeXY(const glm::mat4& lightSpaceMatrix, const AABB& bounds);

    // --- Static helpers ---

    /// @brief Computes split distances using a logarithmic-linear blend.
    ///        Called only by tests: update() computes the same formula inline,
    ///        so change both together.
    /// @param nearPlane Camera near plane distance.
    /// @param farPlane Shadow far distance.
    /// @param cascadeCount Number of cascades.
    /// @param lambda Blend factor: 0.0 = linear, 1.0 = logarithmic.
    /// @return View-space distances for each cascade's far boundary.
    static std::vector<float> computeSplitDistances(
        float nearPlane, float farPlane, int cascadeCount, float lambda);

    /// @brief Computes the 8 corners of a frustum in world space from a view-projection matrix.
    /// @param viewProjection Combined view-projection matrix for the sub-frustum.
    /// @return 8 world-space corner positions (stack-allocated, no heap).
    static std::array<glm::vec3, 8> computeFrustumCorners(
        const glm::mat4& viewProjection);

    /// @brief Computes a tight orthographic light-space matrix from frustum corners.
    /// @param light The directional light defining shadow direction.
    /// @param frustumCorners 8 world-space frustum corners.
    /// @param resolution Texture resolution for texel snapping.
    /// @return Orthographic light-space matrix (projection * view).
    static glm::mat4 computeCascadeMatrix(
        const DirectionalLight& light,
        const std::array<glm::vec3, 8>& frustumCorners,
        int resolution);

    /// @brief Light-space matrix whose volume contains all of `worldBounds`.
    static glm::mat4 computeBoundsMatrix(const DirectionalLight& light,
                                         const AABB& worldBounds, int resolution);

private:
    CascadedShadowConfig m_config;
    GLuint m_fbo = 0;
    GLuint m_depthTextureArray = 0;
    GLuint m_fluxTextureArray = 0;   ///< RSM flux colour attachment (RGBA16F, Phase 13 G1)
    std::vector<glm::mat4> m_lightSpaceMatrices;
    std::vector<float> m_cascadeSplits;
    std::vector<float> m_texelWorldSizes;

    // SDSM tight depth bounds (set externally from depth buffer analysis)
    bool m_hasDepthBounds = false;
    float m_depthBoundsNear = 0.0f;
    float m_depthBoundsFar = 0.0f;
};

} // namespace Vestige
