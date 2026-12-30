// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_renderer.h
/// @brief Instanced renderer for grass and ground cover using star-mesh geometry.
///
/// Design: docs/phases/phase_10_meadow_grass_design.md ("grass design": blade
/// texture and fallback) and docs/phases/phase_10_meadow_grass_density_flowers_design.md
/// ("density design": wider cards).
#pragma once

#include "renderer/shader.h"
#include "renderer/camera.h"
#include "renderer/light.h"
#include "environment/foliage_chunk.h"

#include <glm/glm.hpp>
#include <glad/gl.h>

#include <map>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class CascadedShadowMap;

/// @brief Grass graphics-quality tier (3D_E-0038 B3), driven by the graphics
///        `QualityPreset` via `RendererQualitySink` — the same path A5 uses for
///        `TerrainGroundQuality`. Free-standing (not nested) so `settings_apply.h`
///        can forward-declare it without including this header. The tier only
///        drives CPU-side render distance + shadow-casting, so its integer values
///        carry no wire contract and are free to change.
enum class FoliageQuality
{
    Low,     ///< Shorter draw distance, no grass shadows.
    Medium,  ///< Mid draw distance, grass shadows on.
    High     ///< Full draw distance, grass shadows on.
};

/// @brief Pure decision for `setTypeTexture` (3D_E-0038 B1, grass design §4.1/§7):
///        given whether the path was empty, whether `stbi_load` returned null,
///        and the GL handle `uploadRGBA8` produced (0 on GL failure), decide
///        whether to ADOPT the freshly-loaded texture. Otherwise the caller keeps
///        the existing (procedural) texture. Factored out so the fallback +
///        upload-failure ordering contract is unit-testable without a GL context.
///        `uploadedHandle` is a `GLuint` value, taken as `unsigned` here so the
///        predicate carries no GL dependency.
inline bool foliageAdoptLoadedTexture(bool pathEmpty, bool decodeNull,
                                      unsigned uploadedHandle)
{
    return !pathEmpty && !decodeNull && uploadedHandle != 0u;
}

/// @brief Renders foliage instances using instanced 3-quad star meshes with wind animation.
class FoliageRenderer
{
public:
    FoliageRenderer() = default;
    ~FoliageRenderer();

    // Non-copyable
    FoliageRenderer(const FoliageRenderer&) = delete;
    FoliageRenderer& operator=(const FoliageRenderer&) = delete;

    /// @brief Initializes the foliage renderer (shaders, star mesh geometry).
    /// @param assetPath Path to the assets directory.
    /// @return True if initialization succeeded.
    bool init(const std::string& assetPath);

    /// @brief Releases all GPU resources.
    void shutdown();

    /// @brief Renders visible foliage instances from frustum-culled chunks.
    /// @param chunks Visible chunks from FoliageManager::getVisibleChunks().
    /// @param camera Current camera.
    /// @param viewProjection Combined VP matrix.
    /// @param time Elapsed time for wind animation.
    /// @param maxDistance Distance beyond which foliage is not rendered.
    /// @param csm Cascaded shadow map for shadow receiving (nullptr = no shadows).
    /// @param dirLight Directional light for diffuse/translucency (nullptr = unlit).
    void render(const std::vector<const FoliageChunk*>& chunks,
                const Camera& camera,
                const glm::mat4& viewProjection,
                float time,
                float maxDistance = 100.0f,
                CascadedShadowMap* csm = nullptr,
                const DirectionalLight* dirLight = nullptr,
                const glm::vec4& clipPlane = glm::vec4(0.0f));

    /// @brief Gathers the shadow-casting instances within shadowMaxDistance of
    ///        @p camera and uploads them once, for every cascade of this shadow
    ///        pass. Call once per pass, before the first renderShadow.
    /// @param chunks Vegetation chunks (FoliageManager::getAllChunks).
    /// @param camera Current camera (for distance culling).
    void prepareShadowCasters(const std::vector<const FoliageChunk*>& chunks,
                              const Camera& camera);

    /// @brief Draws the casters gathered by prepareShadowCasters into one
    ///        cascade with alpha testing, skipping chunks outside its light volume.
    /// @param lightSpaceMatrix This cascade's light-space view-projection.
    /// @param time Elapsed time for wind animation (must match main pass).
    /// @param lightRadiance Directional light radiance (colour × intensity) for
    ///        the RSM flux term (Phase 13 G1). Pass black to write zero flux.
    /// @param lightDir Direction the light travels (`DirectionalLight::direction`).
    void renderShadow(const glm::mat4& lightSpaceMatrix,
                      float time,
                      const glm::vec3& lightRadiance,
                      const glm::vec3& lightDir);

    /// @brief Half-width of each star-mesh quad, metres — the full card is
    ///        `2·CARD_HALF_WIDTH` wide. Widened from the original 0.075 for dense
    ///        continuous grass (3D_E-0038 C2): wider clumps reach continuous
    ///        coverage at a lower instance count (less overdraw). Pinned by a unit
    ///        test to 0.26 m full width so a revert is caught.
    static constexpr float CARD_HALF_WIDTH = 0.13f;

    /// @brief Height of each star-mesh quad, metres, before instance scale.
    static constexpr float CARD_HEIGHT = 0.4f;

    /// @brief Loads a real alpha texture for a foliage type from disk, replacing
    ///        the procedural default. On an empty path (= "no override") or a
    ///        decode/GL-upload failure, the current texture is kept (fallback) and
    ///        — for a non-empty path that fails — a warning is logged. Must be
    ///        called after `init()` so a procedural default already exists to keep.
    ///        (3D_E-0038 B1, grass design §4.1.)
    void setTypeTexture(uint32_t typeId, const std::string& path);

    /// @brief Applies a grass quality tier (3D_E-0038 B3): sets `renderDistance`
    ///        and `castShadows`. High = 100 m + shadows; Medium = 70 m + shadows;
    ///        Low = 45 m + no grass shadows.
    void setQuality(FoliageQuality quality);

    /// @brief Grass render distance (m). The main-pass caller reads this instead
    ///        of a hardcoded literal so the quality tier can shorten the field on
    ///        weaker GPUs. Public, mutated directly, like `windAmplitude`.
    float renderDistance = 100.0f;

    /// @brief Whether grass casts shadows. The Low tier turns this off — the
    ///        shadow pass early-returns when false (3D_E-0038 B3).
    bool castShadows = true;

    /// @brief Maximum distance for grass shadow casting (cascade 0 range).
    float shadowMaxDistance = 30.0f;

    /// @brief Wind direction (normalized XZ).
    glm::vec3 windDirection{1.0f, 0.0f, 0.3f};

    /// @brief Wind amplitude (sway distance in meters) of a type left at the
    ///        default FoliageWind; the other types sway in proportion.
    float windAmplitude = 0.08f;

    /// @brief Wind frequency (oscillation speed), scaled per type likewise.
    float windFrequency = 2.0f;

    /// @brief The types whose wind differs from the default
    ///        (FoliageManager::getTypeWinds). Not owned; null when there are none.
    const std::map<uint32_t, FoliageWind>* typeWinds = nullptr;

private:
    /// @brief One type's sway now: its own settings times the current wind.
    FoliageWind currentWind(uint32_t typeId) const;

    /// @brief Sets currentWind() on a shader, before drawing that type.
    void setWindUniforms(Shader& shader, uint32_t typeId) const;

    /// @brief Creates the 3-quad intersecting star mesh (6 triangles, 18 vertices).
    void createStarMesh();

    /// @brief Generates procedural textures for each foliage type.
    void generateTypeTextures();

    /// @brief Generates a single procedural texture for a foliage type.
    GLuint generateProceduralTexture(uint32_t typeId);

    /// @brief Loads and adopts setTypeTexture's image; may throw.
    /// @return False when the current texture was kept.
    bool readTypeTexture(uint32_t typeId, const std::string& path);

    /// @brief Uploads a straight-RGBA8 pixel buffer as an immutable-storage 2D
    ///        texture with a full mip chain (LINEAR_MIPMAP_LINEAR / CLAMP_TO_EDGE).
    ///        Shared by the procedural generator and `setTypeTexture` so the GL
    ///        setup lives in one place (Rule 3). Returns 0 on GL failure.
    GLuint uploadRGBA8(const uint8_t* pixels, int w, int h);

    /// @brief Uploads foliage instances to a range of the GPU instance buffer
    ///        that no upload has written since the buffer was last discarded.
    ///        Writing every type at the start, over instances the frame
    ///        before may still be drawing, made the driver wait for the
    ///        graphics card (3D_E-0976).
    /// @return The first instance of the range, for a base-instance draw.
    GLuint uploadInstances(const std::vector<FoliageInstance>& instances);

    /// @brief Pre-allocated instance-buffer capacity. Phase 10.9 Pe3:
    ///        sized to cover a typical chunk's visible foliage so the
    ///        first `uploadInstances()` call doesn't have to delete +
    ///        recreate the buffer mid-frame. 16 384 × 32 B = 512 KB,
    ///        well within VRAM budget for a single foliage renderer.
    static constexpr int INITIAL_INSTANCE_CAPACITY = 16384;

    Shader m_shader;
    Shader m_shadowShader;
    GLuint m_starVao = 0;
    GLuint m_starVbo = 0;
    GLuint m_instanceVbo = 0;
    int m_instanceCapacity = 0;
    int m_instanceCursor = 0;   ///< First instance no upload has written since the last discard.
    // Ring traffic since init, logged at shutdown. Divided by the run's frame
    // count, wraps show whether the ring holds a frame or one upload (3D_E-1222).
    long long m_ringUploads = 0;
    long long m_ringWraps = 0;
    long long m_ringGrows = 0;

    // Per-type procedural textures (typeId → GL texture handle)
    std::unordered_map<uint32_t, GLuint> m_typeTextures;

    // Per-type staging buffers (reused each frame to avoid allocation)
    std::unordered_map<uint32_t, std::vector<FoliageInstance>> m_visibleByType;

    /// @brief One chunk's casters of one type: a range of the shadow upload.
    struct ShadowRun
    {
        uint32_t typeId = 0;
        AABB bounds;          ///< World extent the run's cards can reach.
        GLuint first = 0;     ///< First instance in the instance buffer.
        GLsizei count = 0;
    };
    std::unordered_map<uint32_t, std::vector<FoliageInstance>> m_shadowByType;
    std::unordered_map<uint32_t, std::vector<ShadowRun>> m_shadowRunsByType;
    std::vector<FoliageInstance> m_shadowInstances;  ///< One upload for every type.
    std::vector<ShadowRun> m_shadowRuns;             ///< Grouped by type, in buffer order.

    bool m_initialized = false;
};

} // namespace Vestige
