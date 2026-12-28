// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tree_renderer.h
/// @brief Renders real artist trees with 3-bucket mesh LOD + billboard crossfade.
#pragma once

#include "renderer/shader.h"
#include "renderer/camera.h"
#include "renderer/light.h"
#include "environment/foliage_chunk.h"
#include "environment/foliage_instance.h"

#include <glm/glm.hpp>
#include <glad/gl.h>

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class CascadedShadowMap;
class ResourceManager;
class Model;
class Mesh;
class Material;

/// @brief Tree quality tier (3D_E-0033 T7 / design D7), driven by the graphics
///        `QualityPreset` via `RendererQualitySink` — the same path
///        `GrassQuality` / `FoliageQuality` / `TerrainGroundQuality` use.
///        Free-standing (not nested) so `settings_apply.h` can forward-declare it
///        without including this header. The tier only dials the CPU-side LOD
///        switch distances, so its integer values carry no wire contract.
enum class TreeQuality
{
    Low,     ///< Nearest switch distances — fewest heavy LOD0 meshes on screen.
    Medium,  ///< Mid switch distances.
    High     ///< Full switch distances (the TreeRenderer defaults below).
};

/// @brief Renders trees placed in FoliageManager chunks (design §4, 3D_E-0033).
///
/// Each species carries three artist LOD tiers loaded from glTF via
/// ResourceManager (shared, path-cached): a near mesh (LOD0), a mid mesh (LOD2),
/// and a far impostor (LOD3). Per frame, every tree is bucketed by camera
/// distance into one of the three tiers with a complementary-alpha crossfade in
/// the two transition bands. ALL THREE tiers are real meshes drawn through the
/// same instanced mesh path, per-material (bark opaque + leaf alpha-cutout),
/// with wind sway + directional light + CSM shadow receive. The far tier is the
/// artist's LOD3 billboard glTF — a small 3-D cloud of leaf cards with the atlas
/// UVs baked in (NOT a flat card), forced to alpha-cutout since its material is
/// BLEND. Rendering the impostor mesh directly is view-independent, so the same
/// code serves the pond-reflection pass too.
class TreeRenderer
{
public:
    TreeRenderer() = default;
    ~TreeRenderer();

    // Non-copyable
    TreeRenderer(const TreeRenderer&) = delete;
    TreeRenderer& operator=(const TreeRenderer&) = delete;

    /// @brief Loads the mesh and shadow shaders and creates the shared instance
    ///        and crossfade-alpha buffers. Species are loaded
    ///        separately via loadSpecies() once the meadow knows its tree set.
    /// @param assetPath Path to the assets directory.
    bool init(const std::string& assetPath);

    /// @brief Builds the runtime species table from authored configs (§4.1).
    ///        For each config: `meshPath` = LOD0 glTF; the mid tier is the same
    ///        path with the `_lod0` stem swapped for `_lod2` (nullptr if absent);
    ///        `billboardTexturePath` = the billboard glTF (nullptr if absent).
    ///        All three load through @a resources (path-cached, shared). Species
    ///        are appended in order — `TreeInstance::speciesIndex` indexes here.
    ///        Safe to call once after init(); replaces any prior table.
    void loadSpecies(const std::vector<TreeSpeciesConfig>& configs,
                     ResourceManager& resources);

    /// @brief Number of loaded species (for placement index validation).
    size_t getSpeciesCount() const { return m_species.size(); }

    /// @brief Releases all GPU resources.
    void shutdown();

    /// @brief Renders trees from visible chunks with LOD selection.
    /// @param chunks Visible chunks from FoliageManager::getVisibleChunks().
    /// @param camera Current (or reflection) camera.
    /// @param viewProjection Combined VP matrix for the pass.
    /// @param time Elapsed time for wind sway.
    /// @param csm Cascaded shadow map for shadow receiving (nullptr = no shadows).
    /// @param dirLight Directional light for diffuse/ambient (nullptr = unlit).
    /// @param clipPlane Water clip plane for the reflection pass (0 = disabled).
    void render(const std::vector<const FoliageChunk*>& chunks,
                const Camera& camera,
                const glm::mat4& viewProjection,
                float time,
                CascadedShadowMap* csm = nullptr,
                const DirectionalLight* dirLight = nullptr,
                const glm::vec4& clipPlane = glm::vec4(0.0f));

    /// @brief Buckets the shadow-casting trees once per shadow pass (design
    ///        §4.4/T4). The far impostor tier does NOT cast (D4) — a distant flat
    ///        card's cast is ill-defined and negligible. Casters are bucketed into
    ///        the SAME tier the viewer sees (LOD0 near, mid beyond) so the shadow
    ///        tracks the drawn mesh. One exception: a species with no mid mesh
    ///        casts LOD0 out to billboardDistance, past where the viewer already
    ///        sees its impostor, because the impostor casts nothing and a shadow
    ///        cut at lodDistance would vanish under a still-visible tree. Call
    ///        once per pass, before the first renderShadow.
    /// @param chunks Vegetation chunks (FoliageManager::getAllChunks — trees only).
    /// @param camera Camera whose position drives the distance/tier cull.
    void prepareShadowCasters(const std::vector<const FoliageChunk*>& chunks,
                              const Camera& camera);

    /// @brief Draws the trees bucketed by prepareShadowCasters that reach one
    ///        cascade's light volume into its depth. Wind/time uniforms come from
    ///        this renderer's public wind fields + @a time, matching the main pass
    ///        so shadows don't detach from the swaying canopy.
    /// @param lightSpaceMatrix This cascade's light-space view-projection.
    /// @param time Elapsed time for wind sway (synced to the main pass clock).
    /// @param lightRadiance Directional radiance (colour × intensity) for RSM flux.
    /// @param lightDir Directional light travel direction (RSM flux cosine).
    void renderShadow(const glm::mat4& lightSpaceMatrix,
                      float time,
                      const glm::vec3& lightRadiance,
                      const glm::vec3& lightDir);

    /// @brief Applies a quality tier (design D7 / T7): dials the three LOD switch
    ///        distances so weaker GPUs draw fewer heavy LOD0/mid meshes. High = the
    ///        defaults below; Medium/Low pull every boundary in together. Every tier
    ///        keeps `billboardDistance + fadeRange <= maxDistance`, so the far
    ///        crossfade always completes before the cull (no pop-out).
    void setQuality(TreeQuality quality);

    /// @brief Distance at which LOD0 → mid transition begins (m).
    float lodDistance = 45.0f;

    /// @brief Distance at which mid → far-impostor transition begins (m). Held
    ///        well out: the solid mid mesh looks better than the sparse impostor,
    ///        so only swap to the impostor where fog already hides the detail.
    float billboardDistance = 180.0f;

    /// @brief Range over which each LOD transition crossfades (m).
    float fadeRange = 15.0f;

    /// @brief Maximum render distance for trees (m). Held far out so the impostor
    ///        tier sits on the horizon (under fog) and never visibly pops in.
    float maxDistance = 350.0f;

    /// @brief Wind direction (world XZ), synced from EnvironmentForces per frame.
    glm::vec3 windDirection{1.0f, 0.0f, 0.3f};

    /// @brief Wind sway amplitude (metres at the canopy), synced per frame.
    float windAmplitude = 0.15f;

    /// @brief Wind oscillation frequency.
    float windFrequency = 1.2f;

    /// @brief True when the renderer's AA mode is MSAA_4X (the only mode with a
    ///        multisample scene FBO). Gates T10 alpha-to-coverage soft leaf edges;
    ///        set per frame at the engine's tree-render call site.
    bool msaaActive = false;

    /// @brief Claims @p count instances of a buffer that holds @p capacity,
    ///        starting at @p cursor, and moves the cursor past them. When
    ///        they do not fit before the end, the claim starts again at 0
    ///        and @p wrapped is set: the caller must then discard the
    ///        buffer's old contents. @p count must not exceed @p capacity.
    /// @return The first claimed instance.
    static int claimInstanceRange(int& cursor, int count, int capacity, bool& wrapped);

private:
    /// @brief One primitive to draw for a tier: its mesh VAO, the node's baked
    ///        world matrix (§4.4), and its material (alpha mode / albedo).
    struct PrimDraw
    {
        const Mesh* mesh = nullptr;
        glm::mat4 nodeMatrix{1.0f};
        const Material* material = nullptr;
    };

    /// @brief Runtime holder for one species (design §4.1). Owns nothing GPU;
    ///        the Models (and their VAOs/textures) are shared via ResourceManager.
    struct TreeSpecies
    {
        std::shared_ptr<Model> lod0;       ///< Near mesh.
        std::shared_ptr<Model> lodMid;     ///< Mid mesh (null → collapse to far tier).
        std::shared_ptr<Model> billboard;  ///< Far impostor (LOD3) mesh (null → mid holds to maxDistance).
        std::vector<PrimDraw> lod0Prims;   ///< Flattened draw list for LOD0.
        std::vector<PrimDraw> midPrims;    ///< Flattened draw list for the mid tier.
        std::vector<PrimDraw> billboardPrims;  ///< Flattened draw list for the far impostor.
        AABB casterBounds;                 ///< Tree-local extent of the LOD0 + mid prims.
        bool casterBoundsKnown = false;    ///< False: a mesh has no bounds; never culled.
    };

    /// @brief A tree resolved to one tier with its crossfade alpha.
    struct Bucketed
    {
        glm::mat4 model;   ///< translate · rotateY · scale.
        float alpha;       ///< Crossfade weight (1 = fully this tier).
    };

    /// @brief Walks a model's node graph, composing world matrices, and emits a
    ///        flat {mesh, nodeMatrix, material} draw list (design §4.4).
    void buildDrawList(const Model& model, std::vector<PrimDraw>& out) const;

    /// @brief (Re)binds the shared instance + alpha VBOs to every species-tier
    ///        mesh VAO (binding 1 = model mat4 @6–9, binding 3 = alpha @12).
    void bindInstanceBuffers();

    /// @brief Points a tree mesh's model-matrix and fade inputs back at this
    ///        renderer's buffers. Call before every draw: a model is cached, so
    ///        the same VAO serves copies placed as ordinary objects, and the
    ///        scene's batched draw re-points binding 1 and attribute 12.
    void reclaimInstanceStreams(GLuint vao) const;

    /// @brief Grows the shared instance/alpha VBOs to hold @a count instances,
    ///        rebinding all VAOs if a reallocation happened.
    void ensureInstanceCapacity(int count);

    /// @brief Copies a bucket's model matrices and alphas into the next unused
    ///        slice of the shared instance buffers.
    ///
    /// Each tier of each pass gets its own slice, because rewriting a slice
    /// an earlier draw may still be reading makes the driver send its queued
    /// commands and wait for the graphics card (radeonsi, Mesa 26.2, measured
    /// on the meadow flythrough 2026-11-13, 3D_E-0975).
    /// @return The slice's first instance, for the draw call's base instance.
    GLuint uploadTierInstances(const std::vector<Bucketed>& bucket);

    /// @brief Uploads a bucket's model matrices + alphas and draws every prim in
    ///        @a prims instanced, honouring per-material alpha mode. The far
    ///        impostor tier passes @a forceAlphaTest to cut out its BLEND atlas
    ///        as an order-independent cutout (@a forceCutoff threshold).
    void drawMeshTier(const std::vector<PrimDraw>& prims,
                      const std::vector<Bucketed>& bucket,
                      bool forceAlphaTest = false,
                      float forceCutoff = 0.5f);

    /// @brief Depth-only sibling of drawMeshTier for the shadow pass: uploads a
    ///        bucket's model matrices and crossfade alpha (so shadows dissolve
    ///        with the canopy) and draws every prim
    ///        instanced through m_shadowShader, honouring per-material
    ///        alpha-cutout + double-sided cull for correct leaf shadows.
    void drawShadowTier(const std::vector<PrimDraw>& prims,
                        const std::vector<Bucketed>& bucket);

    /// @brief Copies the casters of @p bucket whose @p bounds reach the cascade
    ///        into m_shadowCascadeScratch, keeping their order.
    void cullShadowTier(const glm::mat4& lightSpaceMatrix,
                        const std::vector<Bucketed>& bucket,
                        const std::vector<AABB>& bounds);

    /// @brief Sets the shared CSM + directional-light uniforms on @a shader
    ///        (Mesa fallback binds a sampler2DArray to unit 3 when unshadowed).
    void setLightingUniforms(Shader& shader, CascadedShadowMap* csm,
                             const DirectionalLight* dirLight);

    // Shaders (all three LOD tiers use the one instanced mesh shader)
    Shader m_meshShader;
    // Depth+flux caster for the shadow pass (LOD0 + mid only, D4).
    Shader m_shadowShader;

    // Species table (indexed by TreeInstance::speciesIndex)
    std::vector<TreeSpecies> m_species;

    // Shared instanced-mesh buffers (model mat4 @ binding 1, alpha @ binding 3)
    GLuint m_meshInstanceVbo = 0;   ///< Per-instance model mat4.
    GLuint m_meshAlphaVbo = 0;      ///< Per-instance crossfade alpha (float).
    int m_meshInstanceCapacity = 0;
    int m_meshInstanceCursor = 0;   ///< First instance no tier has written since the last wrap.
    // Ring traffic since init, logged at shutdown. Divided by the run's frame
    // count, wraps show whether the ring holds a frame or one upload (3D_E-1222).
    long long m_ringUploads = 0;
    long long m_ringWraps = 0;
    long long m_ringGrows = 0;

    // Per-frame staging (reused to avoid per-frame allocation). All three tiers
    // are meshes drawn per species (distinct VAOs), so each outer vector is
    // indexed by species like m_species.
    std::vector<std::vector<Bucketed>> m_lod0BySpecies;
    std::vector<std::vector<Bucketed>> m_midBySpecies;
    std::vector<std::vector<Bucketed>> m_bbBySpecies;
    // Shadow-pass caster buckets (LOD0 + mid only; refilled once per shadow
    // pass), with each caster's world bounds in parallel for the cascade cull.
    std::vector<std::vector<Bucketed>> m_shadowLod0BySpecies;
    std::vector<std::vector<Bucketed>> m_shadowMidBySpecies;
    std::vector<std::vector<AABB>> m_shadowLod0Bounds;
    std::vector<std::vector<AABB>> m_shadowMidBounds;
    std::vector<Bucketed> m_shadowCascadeScratch;   ///< One tier's casters inside a cascade.
    std::vector<glm::mat4> m_matScratch;    ///< Flat mat4 upload staging.
    std::vector<float> m_alphaScratch;      ///< Flat alpha upload staging.

    bool m_initialized = false;
};

} // namespace Vestige
