// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain.h
/// @brief Heightmap-based terrain with CDLOD quadtree LOD system.
#pragma once

#include "editor/tools/brush_tool.h"
#include "renderer/camera.h"
#include "utils/frustum.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Configuration for a terrain instance.
struct TerrainConfig
{
    int width = 257;              ///< Heightmap width (ideally power-of-two + 1).
    int depth = 257;              ///< Heightmap depth (ideally power-of-two + 1).
    float spacingX = 1.0f;        ///< World units per texel (X axis).
    float spacingZ = 1.0f;        ///< World units per texel (Z axis).
    float heightScale = 50.0f;    ///< Maximum height in world units.
    glm::vec3 origin{0.0f};      ///< World position of heightmap corner (0,0).
    int gridResolution = 33;      ///< CDLOD grid mesh vertices per side (must be odd).
    int maxLodLevels = 6;         ///< Quadtree depth.
    float baseLodDistance = 20.0f; ///< Finest LOD range in meters.
};

/// @brief A CDLOD quadtree node for terrain LOD selection.
struct CDLODNode
{
    glm::vec2 center;             ///< World XZ center of this node.
    float size;                   ///< Half-extent in world units.
    float minHeight;              ///< Minimum height in this node's region.
    float maxHeight;              ///< Maximum height in this node's region.
    float maxSlope;               ///< Steepest rise over run in this node's region (at most).
    int lodLevel;                 ///< LOD level (0 = finest).
    int children[4] = {-1, -1, -1, -1}; ///< Child node indices (-1 = none).
};

/// @brief Data for a single terrain draw call (one CDLOD node).
struct TerrainDrawNode
{
    glm::vec2 worldOffset;        ///< Node world XZ origin (top-left corner).
    float scale;                  ///< Node world size (full extent).
    int lodLevel;                 ///< LOD level for morph factor calculation.
    float morphFactor;            ///< Vertex morphing blend (0 = fine, 1 = coarse).
};

/// @brief Sums splatmap weights per channel. In double: a float total stops
///        counting small weights once it reaches millions of texels.
glm::dvec4 sumSplatWeights(const std::vector<glm::vec4>& texels);

/// @brief Heightmap-based terrain with CDLOD quadtree LOD.
///
/// Owns the CPU-side heightmap, splatmap, and normal data.
/// Creates GPU textures for rendering. Provides height/normal queries
/// for object placement and editor picking.
class Terrain
{
public:
    Terrain();
    ~Terrain();

    // Non-copyable
    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    /// @brief The most LOD levels a terrain may have. The terrain shaders'
    ///        u_lodRanges arrays hold this many.
    static constexpr int MAX_LOD_LEVELS = 10;

    /// @brief What makes initialize() refuse a configuration, in words a user
    ///        can act on; empty when it is accepted. Sizes that are not a
    ///        power of two plus one are accepted.
    static std::string configProblem(const TerrainConfig& config);

    /// @brief Initializes the terrain with the given configuration.
    /// Creates a flat heightmap and all GPU textures.
    /// @param config Terrain configuration.
    /// @return True if initialization succeeded. False, leaving the terrain as
    ///         it was, when configProblem() finds something wrong.
    bool initialize(const TerrainConfig& config);

    /// @brief Releases all GPU resources and data.
    void shutdown();

    /// @brief Returns true if the terrain has been initialized.
    bool isInitialized() const { return m_initialized; }

    // --- Height queries ---

    /// @brief Gets the interpolated height at a world position.
    /// Uses bilinear interpolation between heightmap texels. Off the map the
    /// height at the nearest edge point is returned.
    /// @param worldX World X coordinate.
    /// @param worldZ World Z coordinate.
    /// @return Interpolated height in world units.
    float getHeight(float worldX, float worldZ) const;

    /// @brief Gets the interpolated normal at a world position; off the map,
    ///        the one at the nearest edge point.
    /// @param worldX World X coordinate.
    /// @param worldZ World Z coordinate.
    /// @return Normalized surface normal.
    glm::vec3 getNormal(float worldX, float worldZ) const;

    /// @brief Gets the raw height value at a heightmap texel.
    /// @param x Texel X (0 to width-1); outside that, the edge texel is read.
    /// @param z Texel Z (0 to depth-1); outside that, the edge texel is read.
    /// @return Normalized height (0..1); 0 before initialize().
    float getRawHeight(int x, int z) const;

    /// @brief Sets the raw height value at a heightmap texel.
    /// @param x Texel X (0 to width-1).
    /// @param z Texel Z (0 to depth-1).
    /// @param height Normalized height (0..1).
    void setRawHeight(int x, int z, float height);

    // --- CDLOD quadtree ---

    /// @brief Rebuilds the CDLOD quadtree from current heightmap data.
    void buildQuadtree();

    /// @brief Selects visible CDLOD nodes for rendering.
    /// Performs frustum culling and distance-based LOD selection.
    /// @param camera Current camera for position and frustum.
    /// @param aspectRatio Viewport aspect ratio.
    /// @param outNodes Output draw node list.
    /// @param lodRangeScale Multiplies every LOD range; below 1 selects coarser nodes.
    void selectNodes(const Camera& camera, float aspectRatio,
                     std::vector<TerrainDrawNode>& outNodes,
                     float lodRangeScale = 1.0f) const;

    // --- GPU textures ---

    /// @brief Gets the heightmap texture (R32F).
    GLuint getHeightmapTexture() const { return m_heightmapTex; }

    /// @brief Gets the normal map texture (RGB16).
    GLuint getNormalMapTexture() const { return m_normalMapTex; }

    /// @brief Gets the splatmap texture (RGBA8).
    GLuint getSplatmapTexture() const { return m_splatmapTex; }

    // --- Partial GPU updates (for sculpting) ---

    /// @brief Uploads a rectangular region of the heightmap to GPU. Every
    ///        height edit ends here, so it also bumps the height revision.
    void updateHeightmapRegion(int x, int z, int w, int h);

    /// @brief Rises whenever the heights change (initialize or
    ///        updateHeightmapRegion). The physics collider rebuilds on it
    ///        (ColliderSync, 3D_E-0780).
    std::uint64_t getHeightRevision() const { return m_heightRevision; }

    /// @brief A rectangle of the world, in metres.
    struct WorldArea
    {
        float minX = 0.0f;
        float minZ = 0.0f;
        float maxX = 0.0f;
        float maxZ = 0.0f;
    };

    /// @brief The rectangle around every height change since the last call, or
    ///        nothing. TerrainSystem takes it once a frame and announces it.
    std::optional<WorldArea> takeChangedHeightArea();

    /// @brief Changes whenever the splatmap's CPU weights change (painting,
    ///        undo, auto-texture, bank blend, a loaded splatmap).
    std::uint64_t getSplatRevision() const { return m_splatRevision; }

    /// @brief The splatmap weights summed over every texel, per channel.
    glm::dvec4 getSplatTotals() const;

    /// @brief Recomputes normals for a region and uploads to GPU.
    void updateNormalMapRegion(int x, int z, int w, int h);

    /// @brief Uploads a rectangular region of the splatmap to GPU.
    void updateSplatmapRegion(int x, int z, int w, int h);

    // --- Splatmap access ---

    /// @brief Sets the splatmap weight for a channel at a texel.
    void setSplatWeight(int x, int z, int channel, float weight);

    /// @brief Gets the splatmap weights at a texel (RGBA).
    glm::vec4 getSplatWeight(int x, int z) const;

    // --- Raycast ---

    /// @brief Finds where a ray coming from above first meets the terrain, for
    ///        editor picking. The ground stops at the map's edge.
    /// @param ray Camera ray.
    /// @param outHit Output hit position; unchanged on a miss.
    /// @return True if the ray hits the terrain.
    bool raycast(const Ray& ray, glm::vec3& outHit) const;

    /// @brief True when the world position is on the map, edges included.
    bool contains(float worldX, float worldZ) const;

    // --- Config ---

    /// @brief Gets the terrain configuration.
    const TerrainConfig& getConfig() const { return m_config; }

    /// @brief Gets the heightmap width.
    int getWidth() const { return m_config.width; }

    /// @brief Gets the heightmap depth.
    int getDepth() const { return m_config.depth; }

    /// @brief Gets the total world-space terrain size (X extent).
    float getWorldWidth() const { return static_cast<float>(m_config.width - 1) * m_config.spacingX; }

    /// @brief Gets the total world-space terrain size (Z extent).
    float getWorldDepth() const { return static_cast<float>(m_config.depth - 1) * m_config.spacingZ; }

    /// @brief Selects the nodes that can cast into one shadow cascade, at the
    ///        detail the camera draws them with. Hills behind the camera, or
    ///        between the sun and the cascade, are among them. Nodes nowhere
    ///        as steep as the sunlight are left out: the sun's rays climb away
    ///        from them faster than their ground does, so they cannot shade
    ///        anything on or above the ground. Kept all the same is ground near
    ///        the map's edge that is high enough to shade the lower ground
    ///        beyond, which lies at y = 0 as in groundHeightAt().
    /// @param lightSpaceMatrix The cascade's light-space view-projection.
    /// @param lightDirection The way the sunlight travels.
    void selectShadowNodes(const glm::vec3& cameraPos, const glm::mat4& lightSpaceMatrix,
                           const glm::vec3& lightDirection,
                           std::vector<TerrainDrawNode>& outNodes) const;

    /// @brief Gets the LOD distance ranges for per-vertex morphing.
    const std::vector<float>& getLodRanges() const { return m_lodRanges; }

    // --- Serialization ---

    /// @brief Serializes terrain settings to JSON (config, not data).
    nlohmann::json serializeSettings() const;

    /// @brief Loads terrain settings from JSON and reinitializes.
    /// @return True if deserialization and reinitialization succeeded.
    bool deserializeSettings(const nlohmann::json& j);

    /// @brief Validates a deserialized JSON config: every value is a usable
    ///        number and configProblem() accepts the result; logs what is
    ///        wrong when not. Pure validator — no GL state required;
    ///        used by `deserializeSettings` before calling `initialize`,
    ///        and exposed for unit testing the acceptance branch without
    ///        a GL context.
    static bool validateJsonConfig(const nlohmann::json& j);

    /// @brief Saves the heightmap to a raw R32F binary file.
    /// @param path Output file path (typically .r32 extension).
    /// @return True if the save succeeded.
    bool saveHeightmap(const std::filesystem::path& path) const;

    /// @brief Writes the files saveHeightmap() and saveSplatmap() write, from a
    ///        copy of the data (getHeights(), getSplats()). Safe on any thread.
    static bool writeHeightmapFile(const std::filesystem::path& path,
                                   const std::vector<float>& heights);
    static bool writeSplatmapFile(const std::filesystem::path& path,
                                  const std::vector<glm::vec4>& splats);

    /// @brief Every texel's normalized height, row-major.
    const std::vector<float>& getHeights() const { return m_heightData; }

    /// @brief Every texel's splat weights, row-major.
    const std::vector<glm::vec4>& getSplats() const { return m_splatData; }

    /// @brief The LOD quadtree's nodes, children after their parent. One may
    ///        reach past the map; the shaders stop drawing at the map's edge.
    const std::vector<CDLODNode>& getNodes() const { return m_nodes; }

    /// @brief Loads a heightmap from a raw R32F binary file. A height that is
    ///        not a finite number becomes 0 (flat), with one warning per file.
    /// @param path Input file path.
    /// @param replacedValues Receives how many heights were replaced.
    /// @return True if the load succeeded (file size must match dimensions).
    bool loadHeightmap(const std::filesystem::path& path,
                       std::size_t* replacedValues = nullptr);

    /// @brief Saves the splatmap to a raw RGBA32F binary file.
    /// @param path Output file path (typically .splat extension).
    /// @return True if the save succeeded.
    bool saveSplatmap(const std::filesystem::path& path) const;

    /// @brief Loads a splatmap from a raw RGBA32F binary file. A texel holding
    ///        a weight that is not a finite number becomes grass, with one
    ///        warning per file.
    /// @param path Input file path.
    /// @param replacedValues Receives how many texels were replaced.
    /// @return True if the load succeeded.
    bool loadSplatmap(const std::filesystem::path& path,
                      std::size_t* replacedValues = nullptr);

    /// @brief Configuration for bank blending near water edges.
    struct BankBlendConfig
    {
        float blendWidth = 3.0f;       ///< Distance from water edge to blend over (meters).
        int bankChannel = 3;           ///< Splatmap channel for the bank material (default: A=sand).
        float bankStrength = 0.8f;     ///< Maximum blend strength at the water edge (0..1).
    };

    /// @brief Applies bank blending to the splatmap near a water body.
    /// Blends the bank material (e.g. sand) into the terrain near the water edge.
    /// @param waterCenter World XZ center of the water body.
    /// @param waterHalfExtent World XZ half-extent of the water body.
    /// @param config Bank blending parameters.
    void applyBankBlend(const glm::vec2& waterCenter,
                        const glm::vec2& waterHalfExtent,
                        const BankBlendConfig& config);

    /// @brief Applies bank blending along a height CONTOUR instead of an AABB.
    /// Blends the bank material into every texel whose terrain height is within
    /// `config.blendWidth` of `waterLevelY`, so a level pond gets a damp edge that
    /// follows its natural (curved) shoreline rather than a straight-edged square
    /// (design phase_10_meadow_pond_physical_correctness §3.4). Scoped to a disc of
    /// `regionRadius` about `regionCenter` for cost.
    void applyContourBankBlend(float waterLevelY,
                               const glm::vec2& regionCenter,
                               float regionRadius,
                               const BankBlendConfig& config);

    /// @brief Configuration for automatic slope/altitude-based splatmap generation.
    struct AutoTextureConfig
    {
        float slopeGrassEnd = 0.3f;    ///< Slope below this is fully grass (0=flat, 1=vertical).
        float slopeRockStart = 0.6f;   ///< Slope above this is fully rock.
        float altitudeSandEnd = 0.08f;  ///< Normalized height below this is sand.
        float altitudeSandStart = 0.02f; ///< Blend start for sand.
        float altitudeDirtStart = 0.25f; ///< Normalized height above this starts dirt.
        float altitudeDirtEnd = 0.45f;  ///< Fully dirt above this.
        float noiseScale = 0.05f;       ///< Noise frequency for breaking up transition lines.
        float noiseAmplitude = 0.12f;   ///< How much noise perturbs the thresholds.
        // Meadow realism C1 (3D_E-0038 follow-on): noise-driven grass→dirt patches
        // so flat bare ground reads as soil, not a mowed lawn. Opt-in — the
        // default 0 leaves every existing scene's splatmap byte-unchanged.
        float dirtPatchAmount = 0.0f;    ///< Max fraction of grass a patch converts to dirt (0 = off).
        float dirtPatchScale = 0.15f;    ///< Patch noise frequency (world-space); smaller = larger patches.
        float dirtPatchThreshold = 0.55f;///< Patch noise above this starts dirt (higher = fewer/smaller patches).
    };

    /// @brief Generates splatmap weights automatically from slope and altitude.
    /// Layers: R=grass, G=rock, B=dirt, A=sand.
    /// @param config Auto-texture parameters.
    void generateAutoTexture(const AutoTextureConfig& config);

private:
    /// The four texels around a position (indices into the texel arrays) and
    /// how far it lies between them, 0..1 on each axis.
    struct TexelCell
    {
        size_t i00, i10, i01, i11;  ///< Texel (x, z), (x+1, z), (x, z+1), (x+1, z+1).
        float fx, fz;
    };

    /// Finds the texel cell a world position falls in, clamped to the map.
    TexelCell texelCellAt(float worldX, float worldZ) const;

    /// Allocates the three textures and fills them from the CPU data.
    void createGpuTextures();

    /// Copies a rectangle of the CPU heights to the GPU; does not count as an edit.
    void uploadHeightRegion(int x, int z, int w, int h);

    /// Encodes a rectangle of the CPU normals and copies it to the GPU. The
    /// rectangle must lie on the map.
    void uploadNormalRegion(int x, int z, int w, int h);

    void computeAllNormals();
    void computeNormalAt(int x, int z);

    /// @brief Blends a bank channel into texel (x,z) by `blendFactor`, rescaling
    /// the other channels so the splat weights still sum to 1. Shared by the AABB
    /// and contour bank-blend paths.
    void blendBankChannel(int x, int z, int channel, float blendFactor);

    /// @brief Recursive CDLOD quadtree builder.
    /// @return The node's index, or -1 when it lies wholly outside the map: the
    ///         root is square, so a map that is not leaves part of it empty.
    int buildNode(float cx, float cz, float halfSize, int lodLevel);

    /// Sets a leaf node's height range and steepest slope by reading every texel it covers.
    void scanNodeHeights(CDLODNode& node) const;

    /// The sun's rays, for telling which ground can cast a shadow.
    struct SunRays
    {
        float climb;       ///< Rise over run towards the sun; negative below the horizon.
        glm::vec2 travel;  ///< The way the light travels over x and z, length 1 or 0.
    };

    /// @brief Whether @a node can shade anything on or above the ground, on the
    ///        map or beyond its edge.
    bool canCastShadow(const CDLODNode& node, const SunRays& sun) const;

    /// @brief Recursive CDLOD node selection.
    /// @param sun Given for a shadow map: nodes that cannot cast are left out.
    void selectNode(int nodeIdx, const glm::vec3& cameraPos,
                    const FrustumPlanes& frustum,
                    std::vector<TerrainDrawNode>& outNodes,
                    float lodRangeScale,
                    const SunRays* sun) const;

    /// @brief Converts world XZ to heightmap texel coordinates (fractional).
    void worldToTexel(float worldX, float worldZ, float& tx, float& tz) const;

    TerrainConfig m_config;

    // CPU data
    std::vector<float> m_heightData;          ///< Normalized heights (0..1).
    std::uint64_t m_heightRevision = 0;       ///< See getHeightRevision().
    glm::ivec4 m_changedHeights{0, 0, -1, -1}; ///< First and last changed texel (x, z, x, z); empty when last < first.
    std::uint64_t m_splatRevision = 0;        ///< See getSplatRevision().
    std::vector<glm::vec3> m_normalData;      ///< Pre-computed normals.
    std::vector<glm::vec4> m_splatData;       ///< Splatmap weights (RGBA).

    // GPU textures
    GLuint m_heightmapTex = 0;
    GLuint m_normalMapTex = 0;
    GLuint m_splatmapTex = 0;

    // CDLOD quadtree
    std::vector<CDLODNode> m_nodes;
    std::vector<float> m_lodRanges;           ///< Distance ranges per LOD level.
    int m_rootNode = -1;

    bool m_initialized = false;
};

} // namespace Vestige
