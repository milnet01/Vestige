// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_renderer.h
/// @brief CDLOD terrain renderer with instanced grid mesh and splatmap texturing.
#pragma once

#include "environment/terrain.h"
#include "environment/terrain_material_set.h"
#include "renderer/caustics_params.h"
#include "renderer/shader.h"
#include "renderer/camera.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

class CascadedShadowMap;

/// @brief Ground-texture quality tier for the PBR terrain path (3D_E-0031 A5).
///
/// Driven by the global graphics-quality `Setting` (design §6), mapped from
/// the saved `DetailTier` in `applyGraphics`. Each tier drops shader features:
///  - **High**   — all layers, distance-tiling break-up, detail normals,
///                 depth-aware height blend, triplanar textures on slopes.
///  - **Medium** — drops the distance-tiling far albedo sample; keeps detail
///                 normals + height blend + triplanar.
///  - **Low**    — albedo + AO only (no detail-normal taps), linear weight
///                 blend, flat colour on slopes (no triplanar taps). Roughly
///                 the pre-texturing flat-colour cost.
///
/// The integer values are the wire contract with `terrain.frag.glsl`'s
/// `u_groundQuality` uniform (0 = Low, 1 = Medium, 2 = High) — the shader
/// gates on `>= 1` (detail) and `>= 2` (distance-tiling), so the ordering
/// must not change.
enum class TerrainGroundQuality
{
    Low    = 0,
    Medium = 1,
    High   = 2,
};

/// @brief Configuration for a single terrain texture layer.
struct TerrainTextureLayer
{
    std::string name = "Untitled";
    float tiling = 10.0f;         ///< UV tiling scale for this layer.
};

/// @brief Renders terrain using CDLOD with a single reusable grid mesh.
class TerrainRenderer
{
public:
    TerrainRenderer() = default;
    ~TerrainRenderer();

    // Non-copyable
    TerrainRenderer(const TerrainRenderer&) = delete;
    TerrainRenderer& operator=(const TerrainRenderer&) = delete;

    /// @brief Loads the shaders and default textures. The grid mesh is built
    ///        by the first render() or renderShadow().
    /// @param assetPath Path to the assets directory.
    /// @return True if initialization succeeded.
    bool init(const std::string& assetPath);

    /// @brief Releases all GPU resources.
    void shutdown();

    /// @brief Renders the terrain with lighting and shadows.
    /// @param terrain The terrain data source.
    /// @param camera Current camera.
    /// @param aspectRatio Viewport aspect ratio (for node selection).
    /// @param projection The scene's projection (Renderer::getSceneProjection), with the
    ///        TAA shift.
    /// @param sceneData Scene data for lighting information.
    /// @param csm Cascaded shadow map for shadow receiving (nullptr = no shadows).
    void render(const Terrain& terrain,
                const Camera& camera,
                float aspectRatio,
                const glm::mat4& projection,
                const SceneRenderData& sceneData,
                CascadedShadowMap* csm = nullptr,
                const glm::vec4& clipPlane = glm::vec4(0.0f));

    /// @brief Renders the terrain into a shadow map.
    /// @param terrain The terrain data source.
    /// @param camera Current camera (for node selection).
    /// @param aspectRatio Viewport aspect ratio.
    /// @param lightSpaceMatrix Light's view-projection matrix.
    void renderShadow(const Terrain& terrain,
                      const Camera& camera,
                      float aspectRatio,
                      const glm::mat4& lightSpaceMatrix);

    /// @brief Sets this frame's caustics for underwater terrain: the
    ///        Renderer's parameters and its caustics texture (not owned).
    void setCaustics(const CausticsParams& params, GLuint texture)
    {
        m_caustics = params;
        m_causticsTexture = texture;
    }

    /// @brief The terrain shader, for reading back its uniforms.
    const Shader& getTerrainShader() const { return m_terrainShader; }

    /// @brief Assigns the PBR ground-material set (grass/rock/dirt/sand layers).
    /// An invalid/empty set makes the shader fall back to the flat-colour path.
    /// Takes ownership (moves the GL arrays in).
    void setGroundMaterials(TerrainMaterialSet&& materials)
    {
        m_groundMaterials = std::move(materials);
    }

    /// @brief True when a valid ground-material set is bound (textured path active).
    bool hasGroundMaterials() const { return m_groundMaterials.isValid(); }

    /// @brief Sets the ground-texture quality tier (3D_E-0031 A5). Fed by the
    /// graphics-quality `Setting` through `applyGraphics`. Default High.
    void setGroundQuality(TerrainGroundQuality quality) { m_groundQuality = quality; }

    /// @brief Reduced-detail mode for the water refraction/reflection passes:
    /// LOD ranges scaled by kReducedDetailLodScale and Low ground quality.
    /// Set before the water passes, cleared after.
    void setReducedDetail(bool on) { m_reducedDetail = on; }

    /// LOD range multiplier used in reduced-detail mode.
    static constexpr float kReducedDetailLodScale = 0.5f;

    /// @brief Gets the number of draw calls from the last frame.
    int getLastDrawCallCount() const { return m_lastDrawCallCount; }

    /// @brief Gets the number of triangles from the last frame.
    int getLastTriangleCount() const { return m_lastTriangleCount; }

    /// @brief Builds the grid every terrain node is drawn with: resolution x
    ///        resolution vertices over the unit square, then a skirt round its
    ///        edge. Static, with no OpenGL calls, so a test can read it.
    /// @param vertices Receives (u, v, skirt flag) per vertex.
    /// @param indices  Receives the triangles, front faces up or outward.
    static void buildGridMesh(int resolution, std::vector<glm::vec3>& vertices,
                              std::vector<uint32_t>& indices);

private:
    /// @brief Creates the shared grid mesh (gridResolution x gridResolution vertices).
    void createGridMesh(int resolution);

    /// @brief Generates a simple green default texture.
    void generateDefaultTextures();

    Shader m_terrainShader;
    Shader m_shadowShader;

    // Shared grid mesh (reused for every CDLOD node)
    GLuint m_gridVao = 0;
    GLuint m_gridVbo = 0;
    GLuint m_gridEbo = 0;
    int m_gridIndexCount = 0;
    int m_gridResolution = 0;

    // Default textures (flat green terrain)
    GLuint m_defaultAlbedo = 0;
    GLuint m_defaultNormal = 0;

    // PBR ground layers (grass/rock/dirt/sand). Invalid → flat-colour fallback path.
    TerrainMaterialSet m_groundMaterials;

    // Ground-texture quality tier (A5). Default High; lowered by the graphics
    // quality preset. Pushed to the shader as u_groundQuality each frame.
    TerrainGroundQuality m_groundQuality = TerrainGroundQuality::High;
    bool m_reducedDetail = false;  ///< Water-pass detail reduction (see setReducedDetail).

    // Per-frame staging
    std::vector<TerrainDrawNode> m_drawNodes;

    // Water caustics, copied from the Renderer each frame
    CausticsParams m_caustics;
    GLuint m_causticsTexture = 0;  // Not owned — borrowed from Renderer

    // Stats
    int m_lastDrawCallCount = 0;
    int m_lastTriangleCount = 0;

    bool m_initialized = false;
};

} // namespace Vestige
