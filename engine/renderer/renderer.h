// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file renderer.h
/// @brief Core OpenGL rendering system with Blinn-Phong/PBR lighting, shadows, and FBO pipeline.
#pragma once

#include "renderer/anti_alias_mode.h"
#include "renderer/caustics_params.h"
#include "renderer/shader.h"
#include "renderer/mesh.h"
#include "renderer/camera.h"
#include "renderer/material.h"
#include "renderer/light.h"
#include "renderer/framebuffer.h"
#include "renderer/fullscreen_quad.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/skybox.h"
#include "renderer/point_shadow_map.h"
#include "renderer/taa.h"
#include "renderer/motion_overlay_prev_world.h"
#include "renderer/text_renderer.h"
#include "renderer/color_grading_lut.h"
#include "renderer/color_vision_filter.h"
#include "accessibility/photosensitive_safety.h"
#include "renderer/fog.h"
#include "renderer/tonemap_mode.h"
#include <cstdint>
#include "renderer/instance_buffer.h"
#include "renderer/readback_queue.h"
#include "renderer/equirect_to_cubemap.h"
#include "renderer/light_probe_manager.h"
#include "renderer/sh_probe_grid.h"
#include "renderer/environment_map.h"
#include "renderer/depth_reducer.h"
#include "renderer/volumetric_fog_pass.h"
#include "renderer/smaa.h"
#include "renderer/mesh_pool.h"
#include "renderer/indirect_buffer.h"
#include "core/event_bus.h"
#include "scene/scene.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <memory>
#include <unordered_map>
#include <vector>

#include <glad/gl.h>

namespace Vestige
{

class ParticleRenderer;
enum class ColorGradeLoad;
enum class CubeFileSource;

/// @brief Manages OpenGL rendering state and draw operations.
class Renderer
{
public:
    /// @brief GPU-side bone-matrix buffer capacity. Must equal
    /// `Skeleton::MAX_JOINTS` — the skinning vertex shaders index this
    /// SSBO with `boneIds.*` straight from the mesh attributes, with no
    /// bounds check, so the per-skeleton joint cap must not exceed the
    /// buffer size. Pinned at compile time by a static_assert in
    /// renderer.cpp.
    static constexpr int MAX_BONES = 128;

    /// @brief Creates the renderer and initializes OpenGL state.
    /// @param eventBus Tells the renderer when a scene is unloaded; it must
    ///        outlive the renderer.
    explicit Renderer(EventBus& eventBus);
    ~Renderer();

    // Non-copyable
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// @brief Loads all shader programs.
    /// @param assetPath Base path to the assets directory.
    /// @return True if all shaders loaded successfully.
    bool loadShaders(const std::string& assetPath);

    /// @brief Initializes the framebuffer pipeline (MSAA + resolve + shadow FBOs).
    /// @param width Initial framebuffer width.
    /// @param height Initial framebuffer height.
    /// @param msaaSamples Initial scene-FBO sample count; setAntiAliasMode
    ///        replaces it with the anti-aliasing mode's count when it runs.
    void initFramebuffers(int width, int height, int msaaSamples = 4);

    /// @brief Binds the scene framebuffer and clears for a new frame.
    void beginFrame();

    /// @brief Resolves MSAA and draws the final image to the screen.
    /// @param deltaTime Time elapsed since last frame (for auto-exposure smoothing).
    void endFrame(float deltaTime = 1.0f / 60.0f);

    /// @brief Frames drawn without frustum culling after `requestWarmup`.
    ///        Two, so a pass that only runs on alternate frames is covered.
    static constexpr int WARMUP_FRAMES = 2;

    /// @brief Draws the next WARMUP_FRAMES frames without frustum culling of
    ///        scene objects, in the scene, water and shadow passes. A graphics
    ///        driver may build a shader's machine code only when it is first
    ///        drawn with a given vertex layout, which costs a slow frame. Mesa
    ///        did so the first time a lone object came into view, 8 ms twice
    ///        (3D_E-0795). Drawing everything once moves that work to load
    ///        time. A new renderer starts warming up; call this when a scene
    ///        has loaded.
    void requestWarmup() { m_warmupFramesLeft = WARMUP_FRAMES; }

    /// @brief True while warm-up frames are still owed.
    bool isWarmingUp() const { return m_warmupFramesLeft > 0; }

    /// @brief Makes the next frame's temporal anti-aliasing start afresh, so
    ///        nothing of the old picture shows through the new one. Call this
    ///        when what the camera sees was replaced, as by a scene load. The
    ///        renderer does it itself on a camera cut (isCameraCut), a resize
    ///        and a change of anti-aliasing mode.
    void dropTemporalHistory() { m_dropTemporalHistory = true; }

    /// @brief Renders a mesh with material and lighting.
    /// @param boneMatrices Optional bone matrices for skeletal animation (nullptr for static).
    /// @param morphWeights Optional morph target weights (nullptr if no morphs).
    /// @param morphWeightCount Number of morph weights.
    /// @param prevModelMatrix Optional previous-frame model matrix (defaults to modelMatrix).
    /// @param prevBoneMatrices Optional previous-frame bone palette for animated motion
    ///        vectors (Slice R2); defaults to boneMatrices ⇒ zero pose motion when absent.
    /// @param prevMorphWeights Optional previous-frame morph weights (Slice R2); defaults
    ///        to morphWeights ⇒ zero morph motion when absent.
    void drawMesh(const Mesh& mesh, const glm::mat4& modelMatrix,
                  const Material& material, const Camera& camera,
                  float aspectRatio,
                  const std::vector<glm::mat4>* boneMatrices = nullptr,
                  const float* morphWeights = nullptr, int morphWeightCount = 0,
                  const glm::mat4* prevModelMatrix = nullptr,
                  const std::vector<glm::mat4>* prevBoneMatrices = nullptr,
                  const float* prevMorphWeights = nullptr);

    /// @brief Sets the clear color (background color).
    void setClearColor(const glm::vec3& color);

    /// @brief Sets the directional light.
    void setDirectionalLight(const DirectionalLight& light);

    /// @brief Replaces the active mist / ground-fog volumes (slice 11.11).
    ///        Beyond MAX_FOG_VOLUMES the extras are dropped (logged once).
    ///        Empty by default; the Fog editor panel (11.10) populates this.
    void setFogVolumes(std::vector<FogVolume> volumes)
    {
        m_fogVolumes = std::move(volumes);
        ++m_fogVolumesRevision;
    }

    /// @brief Counts every `setFogVolumes`, so the Fog panel can tell that a
    ///        scene load replaced the volumes it is editing (3D_E-1063).
    std::uint64_t fogVolumesRevision() const { return m_fogVolumesRevision; }

    /// @brief The active mist / ground-fog volumes (slice 11.11).
    const std::vector<FogVolume>& fogVolumes() const { return m_fogVolumes; }

    /// @brief Authored froxel volumetric medium + density-noise params
    ///        (slice 11.10 — exposed by the editor FogPanel). Look only; the
    ///        master volumetric enable + reduce-motion freeze stay in the
    ///        post-process accessibility settings. Defaults reproduce the
    ///        renderer's prior inlined haze look.
    void setVolumetricFogParams(const VolumetricFogParams& params) { m_volumetricFogParams = params; }
    const VolumetricFogParams& getVolumetricFogParams() const { return m_volumetricFogParams; }

    /// @brief Authored screen-space god-ray params (slice 11.5 / 11.10): an
    ///        artist gain on the shaft weight + the screen-edge fade margin.
    void setGodRayParams(const GodRayParams& params) { m_godRayParams = params; }
    const GodRayParams& getGodRayParams() const { return m_godRayParams; }

    /// @brief Froxel grid config of the volumetric fog pass (read-only — the
    ///        Fog panel's Debug tab surfaces the grid dimensions).
    const FroxelGridConfig& getVolumetricFogConfig() const { return m_volumetricFogPass.config(); }

    /// @brief Clears all point lights.
    void clearPointLights();

    /// @brief Adds a point light to the scene.
    bool addPointLight(const PointLight& light);

    /// @brief Clears all spot lights.
    void clearSpotLights();

    /// @brief Adds a spot light to the scene.
    bool addSpotLight(const SpotLight& light);

    /// @brief Enables or disables the skybox (disable for indoor scenes).
    void setSkyboxEnabled(bool enabled) { m_skyboxEnabled = enabled; }
    bool isSkyboxEnabled() const { return m_skyboxEnabled; }

    /// @brief Loads an equirectangular HDRI as the skybox and regenerates the IBL environment map.
    /// @param path File path to equirectangular image (.hdr, .jpg, .png, etc.).
    /// @return True if loaded and IBL regenerated successfully.
    bool loadSkyboxHDRI(const std::string& path);

    /// @brief The GPU sky converter, or nullptr when its shader did not load.
    const EquirectToCubemap* equirectConverter() const
    {
        return m_equirectToCubemap.isReady() ? &m_equirectToCubemap : nullptr;
    }

    /// @brief Gets the light probe manager for adding/configuring probes.
    LightProbeManager* getLightProbeManager() const { return m_lightProbeManager.get(); }

    /// @brief Gets the SH probe grid for configuration and capture.
    SHProbeGrid* getSHProbeGrid() const { return m_shProbeGrid.get(); }

    /// @brief Sets the normal bias for SH grid sampling (anti-leak, in meters).
    void setSHNormalBias(float bias) { m_shNormalBias = bias; }

    /// @brief Captures the SH probe grid by rendering cubemaps at each probe position.
    /// Call after scene geometry and lights are placed.
    /// @param faceSize Cubemap face resolution (default 64; use 16 for fast radiosity bounces).
    void captureSHGrid(const SceneRenderData& renderData,
                       const Camera& camera, float aspectRatio,
                       int faceSize = 64);

    /// Most probe readbacks captureSHGrid keeps in flight.
    static constexpr int kMaxSHCaptureReadbacks = 8;

    /// @brief How many probes' readbacks captureSHGrid keeps in flight before
    /// waiting for the oldest (clamped to 1..kMaxSHCaptureReadbacks). 1 waits
    /// after every probe; the baked result is the same for any value.
    void setSHCaptureReadbacksInFlight(int count) { m_shCaptureReadbacksInFlight = count; }

    /// @brief Captures a light probe by rendering the scene from the probe's position.
    /// @param probeIndex Index of the probe in the LightProbeManager.
    /// @param renderData Scene geometry and lights to render.
    /// @param camera The main camera (for shadow computation reference).
    /// @param aspectRatio Camera aspect ratio.
    void captureLightProbe(int probeIndex, const SceneRenderData& renderData,
                           const Camera& camera, float aspectRatio);

    /// @brief Enables or disables wireframe rendering mode.
    void setWireframeMode(bool isEnabled);

    /// @brief Checks if wireframe mode is active.
    bool isWireframeMode() const;

    /// @brief Sets the exposure multiplier for HDR tone mapping.
    /// When auto-exposure is on, this is overridden each frame.
    void setExposure(float exposure);

    /// @brief Gets the current exposure multiplier.
    float getExposure() const;

    /// @brief Enables or disables automatic exposure adaptation.
    void setAutoExposure(bool enabled);

    /// @brief Checks if auto-exposure is enabled.
    bool isAutoExposure() const;

    /// @brief Sets the tonemapper.
    void setTonemapMode(TonemapMode mode);

    /// @brief Gets the current tonemapper.
    TonemapMode getTonemapMode() const;

    /// @brief Sets the color-vision-deficiency simulation mode
    ///        (accessibility). Applied post-grade, pre-gamma in
    ///        screen_quad.frag.
    void setColorVisionMode(ColorVisionMode mode);

    /// @brief Gets the current color-vision-deficiency simulation mode.
    ColorVisionMode getColorVisionMode() const;

    /// @brief Sets the HDR debug mode: 0=off, 1=false-color luminance.
    void setDebugMode(int mode);

    /// @brief Gets the current HDR debug mode.
    int getDebugMode() const;

    /// @brief Enables or disables parallax occlusion mapping globally.
    void setPomEnabled(bool isEnabled);

    /// @brief Checks if parallax occlusion mapping is globally enabled.
    bool isPomEnabled() const;

    /// @brief Sets the global POM height multiplier (runtime depth adjustment).
    void setPomHeightMultiplier(float multiplier);

    /// @brief Gets the global POM height multiplier.
    float getPomHeightMultiplier() const;

    /// @brief Enables or disables bloom post-processing.
    void setBloomEnabled(bool isEnabled);

    /// @brief Checks if bloom is enabled.
    bool isBloomEnabled() const;

    /// @brief Sets the bloom brightness threshold.
    void setBloomThreshold(float threshold);

    /// @brief Gets the bloom brightness threshold.
    float getBloomThreshold() const;

    /// @brief Sets the bloom intensity multiplier.
    void setBloomIntensity(float intensity);

    /// @brief Gets the bloom intensity multiplier.
    float getBloomIntensity() const;

    /// @brief Enables or disables SSAO.
    void setSsaoEnabled(bool isEnabled);

    /// @brief Checks if SSAO is enabled.
    bool isSsaoEnabled() const;

    /// @brief Diagnostic toggle for the per-object motion vector overlay
    ///        added by AUDIT.md §H15 / commit a122e85. When false the TAA
    ///        path uses only the camera-only full-screen motion pass —
    ///        ghosting on dynamic geometry returns, but rules the overlay
    ///        out as a regression source. No production reason to disable.
    void setObjectMotionOverlayEnabled(bool isEnabled);
    bool isObjectMotionOverlayEnabled() const;

    /// @brief Diagnostic global override for u_iblMultiplier sent to the
    ///        scene shader. -1 (default) means use each material's own
    ///        getIblMultiplier(); >= 0 forces every draw to use this value.
    ///        Set to 0 to rule IBL specular/diffuse out as the regression
    ///        source (BRDF LUT change in commit c1b641a). Negative values
    ///        restore per-material behaviour.
    void setIblMultiplierOverride(float multiplier);
    float getIblMultiplierOverride() const;

    /// @brief Diagnostic IBL split scales — independently zero out the
    ///        diffuse-irradiance or specular-prefilter contribution to
    ///        further bisect which IBL sub-component blew up. Sets the
    ///        u_iblDiffuseScale / u_iblSpecularScale shader uniforms
    ///        once on the scene program (uniforms persist).
    void setIblSubScales(float diffuseScale, float specularScale);

    /// @brief Diagnostic: when true, force u_hasSHGrid=false in the scene
    ///        shader regardless of whether a baked SH grid is ready.
    ///        Falls the IBL-diffuse path back to cubemap probe / sky
    ///        irradiance, which was the only path active before the
    ///        Tabernacle radiosity bake landed.
    void setShGridForceDisabled(bool isDisabled);
    bool isShGridForceDisabled() const;

    /// @brief Sets the anti-aliasing mode (MSAA, TAA, or None).
    void setAntiAliasMode(AntiAliasMode mode);

    /// @brief Gets the current anti-aliasing mode.
    AntiAliasMode getAntiAliasMode() const;

    /// @brief Enables or disables color grading.
    void setColorGradingEnabled(bool enabled);

    /// @brief Checks if color grading is enabled.
    bool isColorGradingEnabled() const;

    /// @brief Cycles to the next color grading LUT preset.
    void nextColorGradingPreset();

    /// @brief Gets the name of the current color grading preset.
    std::string getColorGradingPresetName() const;

    /// @brief Sets the color grading LUT intensity (0.0 to 1.0).
    void setColorGradingIntensity(float intensity);

    /// @brief Gets the color grading LUT intensity.
    float getColorGradingIntensity() const;

    /// @brief Loads an external .cube LUT file as a preset, selects it and
    ///        turns color grading on. Loading the same file again replaces its
    ///        preset. Nothing changes if the file cannot be read.
    /// @param source Who named the file: only a path the user chose may lie
    ///        outside the asset folders.
    ColorGradeLoad loadColorGradingLut(const std::string& filePath, const std::string& name,
                                       CubeFileSource source);

    /// @brief The loaded .cube file whose look is in use (ColorGradingLut::getLookFile()).
    std::filesystem::path getColorLookFile() const;

    /// @brief Turns color grading off, back at the neutral preset
    ///        (ColorGradingLut::useNeutral()).
    void useNeutralColorLook(const std::filesystem::path& unreadFile = {});

    /// @brief The folder loadShaders() was given.
    const std::string& getAssetPath() const { return m_assetPath; }

    /// @brief Enables or disables the directional light.
    void setDirectionalLightEnabled(bool isEnabled);

    /// @brief Enables or disables cascade debug visualization.
    void setCascadeDebug(bool enabled);

    /// @brief Checks if cascade debug visualization is active.
    bool isCascadeDebug() const;

    /// @brief Sets the distance-fog curve. Pass `FogMode::None` to disable.
    ///        Applied in linear HDR between contact shadows and bloom.
    void setFogMode(FogMode mode);

    /// @brief Gets the current distance-fog curve.
    FogMode getFogMode() const;

    /// @brief Sets distance-fog parameters (colour, start/end, density).
    void setFogParams(const FogParams& params);

    /// @brief Gets the current distance-fog parameters.
    const FogParams& getFogParams() const;

    /// @brief Enables or disables the exponential height-fog layer
    ///        (Quílez analytic integral). Composes multiplicatively
    ///        with distance fog.
    void setHeightFogEnabled(bool enabled);
    bool isHeightFogEnabled() const;

    /// @brief Sets height-fog parameters (ground density, falloff, etc.).
    void setHeightFogParams(const HeightFogParams& params);
    const HeightFogParams& getHeightFogParams() const;

    /// @brief Enables or disables the sun-direction inscatter lobe.
    void setSunInscatterEnabled(bool enabled);
    bool isSunInscatterEnabled() const;

    /// @brief Sets sun-inscatter parameters (colour, exponent, start distance).
    void setSunInscatterParams(const SunInscatterParams& params);
    const SunInscatterParams& getSunInscatterParams() const;

    /// @brief Sets the post-process accessibility settings that gate
    ///        fog visibility (master toggle, intensity scale, and
    ///        reduce-motion for the sun-inscatter lobe).
    ///
    /// The authored fog parameters above stay untouched; the transform
    /// in `fog.cpp` (`applyFogAccessibilitySettings`) runs each frame
    /// between the stored state and the GPU uniform upload so users
    /// can toggle accessibility without losing their scene-authored
    /// look. See `docs/phases/phase_10_fog_design.md` §0 (slice 11.9) and §10.
    void setPostProcessAccessibility(const PostProcessAccessibilitySettings& settings);
    const PostProcessAccessibilitySettings& getPostProcessAccessibility() const;

    /// @brief Tier-1 (Phase 10) quality perf-gate for the two heaviest
    ///        optional passes — volumetric fog + dynamic GI. AND-ed with
    ///        the accessibility gate: a pass runs iff BOTH accessibility
    ///        and quality allow it, so a low-quality preset can drop these
    ///        for performance without ever re-enabling a pass that
    ///        accessibility disabled (INV-A11Y, design §4.3).
    void setHeavyPostEnabled(bool isEnabled);
    bool isHeavyPostEnabled() const;

    /// @brief Phase 10.7 slice C1 — pushes the engine's photosensitive
    ///        safe-mode state into the renderer so the bloom composite
    ///        can clamp its uploaded intensity at draw time.
    ///
    /// Called once per frame from `Engine::run()` so a mid-session
    /// Settings toggle takes effect on the next drawn frame. Passing
    /// `enabled = false` (default) means "no clamp" — the renderer
    /// uploads `m_bloomIntensity` unchanged.
    void setPhotosensitive(bool enabled,
                           const PhotosensitiveLimits& limits);

    /// @brief Enables or disables SDSM (Sample Distribution Shadow Maps).
    void setSdsmEnabled(bool enabled);

    /// @brief Checks if SDSM is enabled.
    bool isSdsmEnabled() const;

    /// @brief Renders an entire scene from collected render data.
    /// @param clipPlane Optional clip plane for water reflection/refraction (0,0,0,0 = disabled).
    /// @param geometryOnly When true, skips shadow passes and FBO rebinding (caller manages FBO).
    ///        Used for water reflection/refraction passes that reuse existing shadow maps.
    /// @param viewOverride Optional view matrix override (for cubemap face rendering).
    /// @param projOverride Optional projection matrix override (for cubemap face rendering).
    /// @param isReflection Leaves out the items marked notInReflections. For the
    ///        water reflection and light probes, not for the view into the water.
    void renderScene(const SceneRenderData& renderData, const Camera& camera, float aspectRatio,
                     const glm::vec4& clipPlane = glm::vec4(0.0f),
                     bool geometryOnly = false,
                     const glm::mat4& viewOverride = glm::mat4(0.0f),
                     const glm::mat4& projOverride = glm::mat4(0.0f),
                     bool isReflection = false);

    /// @brief Re-binds the active scene FBO and restores viewport.
    /// Call after rendering to an external FBO (e.g., water reflection/refraction).
    void rebindSceneFbo();

    /// @brief The projection the last renderScene() drew with. Every later draw into
    ///        the same target (terrain, foliage, grass, water, particles) must use
    ///        it: with TAA it holds this frame's sub-pixel shift, and a draw without
    ///        the shift gets no smoothing and flickers against the ones that have it.
    ///        The water, probe and cube captures are drawn without the shift.
    const glm::mat4& getSceneProjection() const { return m_lastProjection; }

    /// @brief getSceneProjection() times the view of the last renderScene().
    const glm::mat4& getSceneViewProjection() const { return m_lastViewProjection; }

    /// @brief Saves view/projection state that geometryOnly renderScene calls overwrite.
    void saveViewState();

    /// @brief Restores view/projection state saved by saveViewState().
    void restoreViewState();

    /// @brief Sets this frame's caustics for underwater geometry. Call each
    ///        frame; a default CausticsParams turns them off.
    void setCaustics(const CausticsParams& params) { m_caustics = params; }

    /// @brief This frame's caustics, as last set.
    const CausticsParams& getCaustics() const { return m_caustics; }

    /// @brief The forward scene shader, for reading back its uniforms.
    const Shader& getSceneShader() const { return m_sceneShader; }

    /// @brief Tints the final image as seen through water when @a enabled
    ///        (camera below a water surface). Call each frame; off by default.
    void setUnderwater(bool enabled, const glm::vec3& absorption = glm::vec3(0.0f),
                       const glm::vec3& colour = glm::vec3(0.0f))
    {
        m_underwaterEnabled = enabled;
        m_underwaterAbsorption = absorption;
        m_underwaterColour = colour;
    }

    /// @brief Gets the procedural caustics texture ID (for external renderers like terrain).
    GLuint getCausticsTexture() const { return m_causticsTexture; }

    /// @brief Per-frame rendering statistics.
    struct CullingStats
    {
        int totalItems = 0;           // Total opaque items before culling
        int culledItems = 0;          // Items remaining after frustum cull
        int transparentTotal = 0;     // Total transparent items before culling
        int transparentCulled = 0;    // Transparent items remaining after cull
        int shadowCastersTotal = 0;   // Total shadow casters before culling
        int shadowCastersCulled = 0;  // Shadow casters per cascade (avg)
        int drawCalls = 0;            // Total draw calls this frame
        int instanceBatches = 0;      // Draw calls that used instancing
    };

    /// @brief Gets the most recent frame's culling statistics.
    const CullingStats& getCullingStats() const;

    /// @brief Gets the number of active point lights.
    int getPointLightCount() const;

    /// @brief Gets the number of active spot lights.
    int getSpotLightCount() const;

    /// @brief Resizes the render target FBOs to match a new viewport size.
    /// Call this when the editor viewport panel changes dimensions.
    /// Does nothing if the size matches the current render target.
    /// @param width New render width in pixels.
    /// @param height New render height in pixels.
    void resizeRenderTarget(int width, int height);

    /// @brief Gets the current render target width.
    int getRenderWidth() const;

    /// @brief Gets the current render target height.
    int getRenderHeight() const;

    /// @brief Gets the OpenGL texture ID of the final composited (post-tonemapped) frame.
    /// Used by the editor viewport panel to display the scene in ImGui.
    GLuint getOutputTextureId() const;

    /// @brief Blits the final output to the default framebuffer (screen).
    /// Call this in play mode when ImGui is not displaying the viewport.
    /// @param screenWidth Actual window width (may differ from render resolution).
    /// @param screenHeight Actual window height.
    void blitToScreen(int screenWidth = 0, int screenHeight = 0);

    /// @brief Renders the scene to the ID buffer for mouse picking.
    /// Call on-demand (when the user clicks in the viewport).
    void renderIdBuffer(const SceneRenderData& renderData,
                        const Camera& camera, float aspectRatio);

    /// @brief Reads the ID buffer pixel at (x, y) and decodes the entity ID.
    /// @param x Pixel X in FBO coordinates (0 = left).
    /// @param y Pixel Y in FBO coordinates (0 = bottom).
    /// @return Entity ID, or 0 if background/empty.
    uint32_t pickEntityAt(int x, int y);

    /// @brief Reads the depth of the frame just rendered at pixel (x, y):
    ///        terrain, plants and locked objects count. Waits for the GPU, so
    ///        call it for a click, not every frame.
    /// @param x,y As for pickEntityAt().
    /// @return 1 at the near plane; 0 where nothing was drawn.
    float readSceneDepthAt(int x, int y);

    /// @brief Reads a rectangular region of the ID buffer and returns unique entity IDs.
    /// @param x0 Left pixel X.
    /// @param y0 Bottom pixel Y.
    /// @param x1 Right pixel X.
    /// @param y1 Top pixel Y.
    /// @return Set of unique non-zero entity IDs in the region.
    std::vector<uint32_t> pickEntitiesInRect(int x0, int y0, int x1, int y1);

    /// @brief Binds the output FBO and sets viewport for overlay rendering (debug draw, etc.).
    void bindOutputFbo();

    /// @brief Renders selection outlines into the output FBO for the given entities.
    void renderSelectionOutline(const SceneRenderData& renderData,
                                const std::vector<uint32_t>& selectedIds,
                                const Camera& camera, float aspectRatio);

    /// @brief Gets the skybox cubemap texture ID (0 if no skybox loaded).
    GLuint getSkyboxTextureId() const;

    /// @brief Gets the cascaded shadow map (for external renderers that need shadow data).
    /// @return Pointer to the CSM, or nullptr if not initialized.
    CascadedShadowMap* getCascadedShadowMap() const;

    /// @brief The shadow map of the @p slot-th shadow-casting point light, or
    ///        nullptr when there is none; tests read what its faces hold.
    const PointShadowMap* getPointShadowMap(size_t slot) const
    {
        return slot < m_pointShadowMaps.size() ? m_pointShadowMaps[slot].get() : nullptr;
    }

    /// @brief SMAA's targets and lookup textures, nullptr until SMAA is first
    ///        selected; tests read what its passes wrote.
    Smaa* getSmaa() const { return m_smaa.get(); }

    /// @brief The buffer instanced draws take their matrices from; tests read
    ///        how many instances a pass uploaded (3D_E-1211).
    const InstanceBuffer* getInstanceBuffer() const;

    /// @brief Supplies the GPU timer so renderScene can emit its own timer passes.
    /// @param gpuTimer Pointer to the engine's GpuTimer (must outlive Renderer), or
    ///        nullptr to disable timing.
    ///
    /// 3D_E-0044. The shadow pass runs *inside* renderScene, and GpuTimer is flat —
    /// beginPass stamps into slot m_passCount and only endPass increments it — so a
    /// pass nested inside an outer one silently corrupts both. Engine therefore stops
    /// wrapping renderScene and renderScene emits "Shadow" and "Scene" as two flat
    /// siblings instead. Their sum is what the single "Scene" pass used to report.
    void setGpuTimer(class GpuTimer* gpuTimer) { m_gpuTimer = gpuTimer; }

    /// @brief Sets the foliage renderer for shadow casting during the shadow pass.
    /// @param foliageRenderer Pointer to the foliage renderer (must outlive Renderer).
    /// @param foliageManager Pointer to the foliage manager for chunk access.
    void setFoliageShadowCaster(class FoliageRenderer* foliageRenderer,
                                class FoliageManager* foliageManager);

    /// @brief Updates the elapsed time for foliage wind sync in the shadow pass.
    void setFoliageShadowTime(float time) { m_foliageShadowTime = time; }

    /// @brief Sets the tree renderer for shadow casting during the shadow pass
    ///        (T4, 3D_E-0033). Trees live in the same FoliageManager chunk store
    ///        as foliage, so the caster reuses the foliage manager set above —
    ///        no separate manager pointer. nullptr disables tree shadow casting.
    /// @param treeRenderer Pointer to the tree renderer (must outlive Renderer).
    void setTreeShadowCaster(class TreeRenderer* treeRenderer) { m_treeShadowCaster = treeRenderer; }

    /// @brief Sets the GPU-grass renderer as a shadow caster (3D_E-0042). Grass keeps its
    ///        own chunk store (not the FoliageManager's), so it needs no manager pointer.
    ///        It casts into cascade 0 ONLY — grass shadows read as contact shadows and are
    ///        invisible further out. nullptr disables grass shadow casting.
    /// @param grassRenderer Pointer to the grass renderer (must outlive Renderer).
    void setGrassShadowCaster(class GrassRenderer* grassRenderer) { m_grassShadowCaster = grassRenderer; }

    /// @brief Sets the terrain that casts sun shadows, into every cascade
    ///        (3D_E-1630). Null for either turns it off.
    /// @param terrainRenderer Draws it (must outlive Renderer, as the terrain).
    void setTerrainShadowCaster(class TerrainRenderer* terrainRenderer, const class Terrain* terrain)
    {
        m_terrainShadowCaster = terrainRenderer;
        m_shadowTerrain = terrain;
    }

    /// @brief Gets the resolved depth texture ID for soft particles and effects.
    /// @return OpenGL texture ID, or 0 if not available.
    GLuint getResolvedDepthTexture() const;

    /// @brief The last frame's per-pixel motion, as temporal anti-aliasing read it:
    ///        .rg = this frame's UV minus last frame's. 0 outside TAA.
    GLuint getMotionVectorTexture() const
    {
        return m_taa ? m_taa->getMotionVectorFbo().getColorAttachmentId() : 0;
    }

    /// @brief Resolves the MSAA scene color + depth to sampleable textures mid-frame.
    /// Call after opaques/terrain/foliage, before water rendering.
    /// The resolve FBOs are overwritten again in endFrame() — safe to use mid-frame.
    void resolveSceneForWater();

    /// @brief Draws the scene's CPU particles into the scene target. They fade
    ///        out against the depth drawn so far this frame. Call after
    ///        everything solid, before endFrame().
    void drawParticles(ParticleRenderer& particles, const SceneRenderData& renderData,
                       const Camera& camera);

    /// @brief Gets the resolved scene color texture ID (from last resolveSceneForWater call).
    /// @return OpenGL texture ID, or 0 if not available.
    GLuint getResolvedColorTexture() const;

    /// @brief Gets the text renderer (nullptr if not initialized).
    TextRenderer* getTextRenderer();

    /// @brief Initializes the text rendering subsystem.
    /// @param fontPath Path to a .ttf font file.
    /// @param assetPath Base path to assets directory.
    /// @return True if initialization succeeded.
    bool initTextRenderer(const std::string& fontPath, const std::string& assetPath);

    /// @brief A batch of instances sharing the same mesh and material, and
    ///        all mirrored or none (3D_E-1001: a draw sets one front face).
    struct InstanceBatch
    {
        const Mesh* mesh;
        const Material* material;
        bool mirrored = false;  ///< Every model matrix has a negative determinant (isMirrored)
        std::vector<glm::mat4> modelMatrices;
        std::vector<glm::mat4> prevModelMatrices;                   ///< Parallel to modelMatrices — previous-frame matrices for motion vectors (Slice R1)
        std::vector<const std::vector<glm::mat4>*> boneMatrixPtrs;  ///< Parallel to modelMatrices (nullptr for static)
        std::vector<const std::vector<float>*> morphWeightPtrs;     ///< Parallel to modelMatrices (nullptr if no morphs)
        std::vector<const std::vector<glm::mat4>*> prevBoneMatrixPtrs;  ///< Parallel — previous-frame bone palette for animated motion vectors (Slice R2)
        std::vector<const std::vector<float>*> prevMorphWeightPtrs;     ///< Parallel — previous-frame morph weights (Slice R2)
        AABB bounds;             ///< Union of the instances' world bounds (3D_E-1210)
        bool unbounded = false;  ///< An instance has no bounds, so no cull may skip the batch
    };

    /// @brief Groups render items by (mesh, material, mirrored) for instanced drawing.
    /// For tests: the grouping the renderer draws with, in containers of its
    /// own and with no previous frame, so each previous matrix is the current one.
    static std::vector<InstanceBatch> buildInstanceBatchesStatic(
        const std::vector<SceneRenderData::RenderItem>& items);

    /// @brief The one rule for "dynamic GI is running this frame". The update
    /// pass and the scene shader's read must both use it, or the scene samples
    /// a cache nobody is refreshing.
    static constexpr bool dynamicGiActive(bool accessibilityEnabled, bool heavyPostEnabled,
                                          bool fogPassReady, bool taaOrSmaaReady,
                                          bool hasResolveDepth)
    {
        return accessibilityEnabled && heavyPostEnabled && fogPassReady
            && taaOrSmaaReady && hasResolveDepth;
    }

    /// @brief Minimum instances in a batch before the draw loop takes the
    /// instanced path (`count >= MIN_INSTANCE_BATCH_SIZE`); smaller batches
    /// fall back to per-item draws. Public so tests can pin a batch size
    /// against the live threshold rather than a magic literal.
    static constexpr int MIN_INSTANCE_BATCH_SIZE = 2;

private:
    EventBus& m_eventBus;
    SubscriptionId m_sceneUnloadedSub = 0;

    void uploadLightUniforms(const Camera& camera);
    /// @brief Copies the scene target's depth to m_resolveDepthFbo. Leaves
    ///        framebuffer 0 bound.
    void copySceneDepth();
    /// @brief The ambient light where nothing baked or from the sky reaches:
    ///        the sun's, or AMBIENT_WITHOUT_SUN.
    glm::vec3 sceneAmbient() const;
    /// @brief Gives the scene shader the light probe that covers a drawn item,
    ///        or none. Every draw needs its own call: the shader otherwise
    ///        keeps the last one's probe.
    void applyLightProbeAt(const glm::vec3& position);
    /// @brief Binds an empty texture to each unit the SH probe grid samples.
    void bindSHGridFallbacks();
    /// @brief Binds what screen_quad.frag.glsl's scene-effects stage reads:
    ///        SSAO, contact shadows, fog and the underwater tint.
    void uploadSceneEffects(bool volumetricActive);
    void uploadMaterialUniforms(const Material& material);
    /// @brief Binds a batch's albedo (texture unit 0 + factor) into a shadow
    ///        shader for the RSM flux term (Phase 13 G1). Shared by the
    ///        directional + point shadow passes so they bind albedo identically.
    void bindShadowFluxAlbedo(Shader& shader, const Material* material);
    /// @brief Whether a shadow pass draws @p batch instanced, from the shared
    ///        instance buffer; otherwise it draws each instance on its own.
    bool drawsShadowInstanced(const InstanceBatch& batch) const
    {
        return m_instanceBuffer
            && batch.modelMatrices.size() >= static_cast<size_t>(MIN_INSTANCE_BATCH_SIZE);
    }
    /// @brief Draws one batch into the bound shadow target with @p shader,
    ///        for the directional and point shadow passes alike.
    /// @param instanceOffset Where the batch's matrices sit in the instance
    ///        buffer; read only when drawsShadowInstanced(batch).
    void drawShadowBatch(Shader& shader, const InstanceBatch& batch, GLintptr instanceOffset);
    /// Hash of everything a point-shadow draw of @p batch reads: geometry,
    /// the material values bindShadowFluxAlbedo binds, whether it is
    /// two-sided, matrices, bone poses and blend shape weights (3D_E-1209). Keep it in step with what that draw reads.
    static uint64_t pointShadowBatchSignature(const InstanceBatch& batch);
    /// @brief Copies the scene's lights into the renderer and picks the
    ///        shadow-casting point lights, those nearest m_shadowCasterEye.
    void applySceneLights(const SceneRenderData& renderData);

    /// @brief Warns how many lights the limits left out, once for each new
    ///        highest number in a scene.
    void warnIfLightsDropped(size_t pointLights, size_t spotLights);
    /// @brief Draws the shadow maps a probe bake samples (3D_E-0731): the sun's,
    ///        fitted to everything that casts, and the point lights' for a probe
    ///        at @p probePosition. Before each further probe, call
    ///        renderBakePointShadowsFor().
    void renderBakeShadows(const SceneRenderData& renderData, const Camera& camera,
                           const glm::vec3& probePosition);
    /// @brief Gives a bake's point shadow maps to the lights nearest this
    ///        probe, so a probe's light does not depend on where the camera
    ///        stands. Draws only the maps whose light changed.
    void renderBakePointShadowsFor(const glm::vec3& probePosition);
    /// @brief Points every sampler unit a probe capture may have left bound
    ///        at its fallback texture, after captureLightProbe and captureSHGrid.
    void bindCaptureSamplerFallbacks();
    /// @param bakeBounds When set, the pass is a bake: every cascade is fitted to
    ///        this box, only cascade 0 is drawn, and GPU grass is left out.
    void renderShadowPass(const std::vector<SceneRenderData::RenderItem>& shadowCasterItems,
                          const Camera& camera, float aspectRatio,
                          const AABB* bakeBounds = nullptr);
    void renderPointShadowPass(const std::vector<int>& shadowCasters);
    /// Points each shadow map at its light, and fills the point-shadow pass
    /// scratch: per face, the batches it sees,
    /// its signature and whether it changed since its last drawing; per
    /// batch, whether a changed face draws it. True if any face changed
    /// (3D_E-1209).
    bool findChangedPointShadowFaces(const std::vector<int>& shadowCasters);
    /// @brief Fills m_shadowCasters for m_shadowCasterEye; the margin is
    ///        selectShadowCastersFromLights()'s.
    void selectShadowCastingPointLights(float takeoverMargin = POINT_SHADOW_TAKEOVER_MARGIN);
    /// @brief Creates the TAA or SMAA targets for the current mode if they do
    ///        not exist yet; at the render-target size.
    void createAntiAliasTargets();

    Shader m_sceneShader;
    Shader m_screenShader;
    Shader m_shadowDepthShader;
    Shader m_skyboxShader;
    Shader m_pointShadowDepthShader;
    Shader m_bloomDownsampleShader;
    Shader m_bloomUpsampleShader;
    Shader m_godRaysShader;          // Screen-space god-rays gather (slice 11.5)
    Shader m_godRaysCombineShader;   // Additive half→full upsample-combine (slice 11.5)
    Shader m_ssaoShader;
    Shader m_ssaoBlurShader;
    Shader m_taaResolveShader;
    // Motion-vector COMBINE pass (Slice R1): selects object motion (emitted by the
    // scene pass via MRT) where present, else camera-reprojection / sky. Replaces the
    // deleted per-object overlay re-draw (m_motionVectorObjectShader).
    Shader m_motionVectorShader;
    PrevWorldCache m_prevWorldMatrices;
    /// @brief Most recent SceneRenderData pointer set by renderScene(),
    /// consumed by endFrame()'s prev-world-matrix cache update. endFrame
    /// nulls it in every mode once the update is done.
    const SceneRenderData* m_currentRenderData = nullptr;
    Shader m_idBufferShader;
    Shader m_outlineShader;
    std::string m_assetPath;

    // Framebuffer pipeline
    std::unique_ptr<Framebuffer> m_msaaFbo;
    std::unique_ptr<Framebuffer> m_resolveFbo;
    std::unique_ptr<Framebuffer> m_outputFbo;  // Post-tonemapped LDR output for editor viewport
    GLuint m_outlineStencilRbo = 0;            // Depth-stencil RBO attached to output FBO for outline rendering
    std::unique_ptr<Framebuffer> m_postFxFbo;  // Tier-1 LDR scratch for the FXAA→CAS ping-pong (mirrors m_outputFbo)

    // ID buffer (for mouse picking — rendered on demand)
    std::unique_ptr<Framebuffer> m_idBufferFbo;
    std::unique_ptr<FullscreenQuad> m_screenQuad;
    int m_windowWidth = 0;
    int m_windowHeight = 0;

    // Shadow mapping (cascaded)
    std::unique_ptr<CascadedShadowMap> m_cascadedShadowMap;
    bool m_cascadeDebug = false;

    // SDSM (Sample Distribution Shadow Maps)
    std::unique_ptr<DepthReducer> m_depthReducer;

    // Phase 10 volumetric (froxel) fog. Value member — self-guards via
    // isInitialized(); init() once a GL context exists, ~VolumetricFogPass
    // frees its textures while the context is still current (same lifetime
    // window as the unique_ptr GL owners above).
    VolumetricFogPass m_volumetricFogPass;
    float m_volumetricFogElapsed = 0.0f;   // Accumulated seconds for density-noise scroll (11.8)
    std::uint64_t m_fogVolumesRevision = 0;
    std::vector<FogVolume> m_fogVolumes;   // Active mist / ground-fog volumes (11.11)
    VolumetricFogParams m_volumetricFogParams; // Authored medium + noise look (11.10)
    GodRayParams m_godRayParams;               // Authored god-ray gain + edge margin (11.10)
    bool m_sdsmEnabled = true;             // Enabled by default
    float m_sdsmNear = 0.1f;              // Smoothed near bound (lerped between frames)
    float m_sdsmFar = 150.0f;             // Smoothed far bound (lerped between frames)

    // External shadow casters (foliage)
    class FoliageRenderer* m_foliageShadowCaster = nullptr;
    class FoliageManager* m_foliageShadowManager = nullptr;
    class TreeRenderer* m_treeShadowCaster = nullptr;  ///< Trees cast via the shared FoliageManager chunks (T4).
    class GrassRenderer* m_grassShadowCaster = nullptr;  ///< GPU grass casts into cascade 0 only (3D_E-0042).
    class TerrainRenderer* m_terrainShadowCaster = nullptr;  ///< Casts m_shadowTerrain into every cascade.
    const class Terrain* m_shadowTerrain = nullptr;
    float m_foliageShadowTime = 0.0f;  ///< Elapsed time for wind sync in shadow pass (shared by foliage + trees).
    class GpuTimer* m_gpuTimer = nullptr;  ///< Non-owning; set by Engine. Null disables pass timing (3D_E-0044).
    // Scratch vector for the shadow pass's foliage-chunk list — its capacity is
    // preserved across frames so the shadow pass doesn't heap-alloc. (AUDIT H9.)
    mutable std::vector<const class FoliageChunk*> m_scratchFoliageChunks;

    // Point light shadows
    std::vector<std::unique_ptr<PointShadowMap>> m_pointShadowMaps;

    // Skybox
    std::unique_ptr<Skybox> m_skybox;
    EquirectToCubemap m_equirectToCubemap;  // HDRI sky conversion on the GPU

    // Light probes
    std::unique_ptr<LightProbeManager> m_lightProbeManager;

    // SH probe grid
    std::unique_ptr<SHProbeGrid> m_shProbeGrid;
    float m_shNormalBias = 0.0f;  ///< Normal bias for SH grid sampling (anti-leak)
    int m_shCaptureReadbacksInFlight = 4;  ///< See setSHCaptureReadbacksInFlight()
    GLuint m_fallbackTex3D = 0;  ///< 1×1×1 3D texture for Mesa sampler binding safety

    // Text rendering
    std::unique_ptr<TextRenderer> m_textRenderer;

    // Lighting
    DirectionalLight m_directionalLight;
    std::vector<PointLight> m_pointLights;
    std::vector<SpotLight> m_spotLights;
    size_t m_reportedDroppedPointLights = 0;  ///< Most this scene's warnings named.
    size_t m_reportedDroppedSpotLights = 0;   ///< Most this scene's warnings named.
    bool m_hasDirectionalLight;
    bool m_isWireframe;

    // HDR / Tone mapping
    float m_exposure = 1.0f;
    float m_targetExposure = 1.0f;
    bool m_autoExposure = true;
    // TODO: revisit via Formula Workbench (the four auto-exposure constants are hand-tuned).
    float m_autoExposureSpeed = 2.0f;       // Adaptation speed (higher = faster)
    float m_autoExposureMin = 0.2f;         // Minimum auto-exposure value
    float m_autoExposureMax = 8.0f;         // Maximum auto-exposure value
    float m_autoExposureTarget = 0.25f;     // Target average luminance (mid-grey)
    TonemapMode m_tonemapMode = TonemapMode::AcesFilmic;
    int m_debugMode = 0;      // 0 = off
    ColorVisionMode m_colorVisionMode = ColorVisionMode::Normal;

    // Phase 10 fog — CPU-side source of truth for the composite pass.
    // Uniforms are pushed in endFrame() between contact-shadow and bloom
    // setup, matching the composition order in
    // docs/phases/phase_10_fog_research.md §5.
    FogMode             m_fogMode = FogMode::None;
    FogParams           m_fogParams;
    bool                m_heightFogEnabled = false;
    HeightFogParams     m_heightFogParams;
    bool                m_sunInscatterEnabled = false;
    SunInscatterParams  m_sunInscatterParams;
    glm::vec3           m_cameraWorldPosition = glm::vec3(0.0f);

    // Accessibility settings applied to fog before GPU upload. The
    // transform lives in fog.cpp (pure function); the renderer just
    // stores the settings and calls `applyFogAccessibilitySettings`
    // each frame.
    PostProcessAccessibilitySettings m_postProcessAccessibility;

    // Tier-1 (Phase 10) quality perf-gate: when false the two heaviest
    // optional passes (volumetric fog + dynamic GI) are skipped for
    // performance, independently of the accessibility gate above. The
    // runtime test is the AND of both (INV-A11Y) — a preset lowers cost
    // but can never re-enable an accessibility-disabled pass. Driven by
    // applyGraphics via setHeavyPostEnabled.
    bool m_qualityHeavyPostEnabled = true;

    // Phase 10.7 slice C1 — photosensitive safe-mode state, pushed
    // from Engine::run() once per frame. The bloom composite reads
    // these via limitBloomIntensity() at the uniform-upload site so
    // enabling safe mode mid-session takes effect on the next frame.
    bool                 m_photosensitiveEnabled = false;
    PhotosensitiveLimits m_photosensitiveLimits{};

    // Anti-aliasing mode
    AntiAliasMode m_antiAliasMode = AntiAliasMode::MSAA_4X;

    // TAA
    std::unique_ptr<Taa> m_taa;
    bool m_dropTemporalHistory = true;  ///< See dropTemporalHistory(). At first there is none.
    std::unique_ptr<Framebuffer> m_taaSceneFbo;  // Non-MSAA scene FBO for TAA mode
    std::unique_ptr<Framebuffer> m_prevNormalFbo; // Persistent prev-frame normal buffer (Slice R2); att2 blitted here end-of-frame
    glm::mat4 m_prevViewProjection = glm::mat4(1.0f);
    glm::mat4 m_lastViewProjection = glm::mat4(1.0f);
    // The same two without the TAA jitter, for motion vectors. The pair above
    // keeps it, to match the depth buffer and the light-bounce cache it drew.
    glm::mat4 m_prevMotionViewProjection = glm::mat4(1.0f);
    glm::mat4 m_motionViewProjection = glm::mat4(1.0f);
    // Slice R4: previous-frame view matrix, snapshotted alongside
    // m_prevViewProjection. The dynamic-GI inject reprojects a froxel centre
    // into the previous frame's cache and needs the previous *view* (for the
    // prev view-space depth → slice coord) separately from the previous
    // view-projection (for the screen UV). Both are hoisted unconditional
    // (updated every frame, not only in the TAA branch) so the GI cache, which
    // accumulates every frame, reprojects correctly in SMAA mode too.
    glm::mat4 m_prevView = glm::mat4(1.0f);

    // Saved view state (for restoring after water FBO passes)
    glm::mat4 m_savedLastProjection = glm::mat4(1.0f);
    glm::mat4 m_savedLastView = glm::mat4(1.0f);
    glm::mat4 m_savedLastViewProjection = glm::mat4(1.0f);
    glm::mat4 m_savedMotionViewProjection = glm::mat4(1.0f);

    // SMAA
    std::unique_ptr<Smaa> m_smaa;
    Shader m_smaaEdgeShader;
    Shader m_smaaBlendShader;
    Shader m_smaaNeighborhoodShader;

    // Tier-1 budget AA + sharpen stack (FXAA → CAS), run on the composited
    // LDR image when m_antiAliasMode == FXAA. See docs/phases/
    // phase_10_tier1_render_scale_and_presets_design.md §3.2/§3.4.
    Shader m_fxaaShader;
    Shader m_casShader;
    float  m_casSharpness = 0.5f;  // [0,1] CAS strength — mid default restores upscale softness

    // Parallax occlusion mapping
    bool m_pomEnabled = true;
    float m_pomHeightMultiplier = 1.0f;

    // Bloom post-processing (mip-chain approach)
    static constexpr int BLOOM_MIP_COUNT = 6;
    GLuint m_bloomTexture = 0;         // Single texture with mip levels
    GLuint m_bloomFbo = 0;             // FBO reused for each mip level
    // Auto-exposure luminance (separate from bloom — reads unthresholded scene)
    GLuint m_luminanceTexture = 0;     // Small texture with mipmaps for averaging
    // GPU→CPU readback ring: a slot is mapped only after its fence has
    // signalled, so the map never waits on the GPU (3D_E-1218).
    void releaseLuminanceReadbacks();  // deletes pending fences, empties the ring
    static constexpr int LUMINANCE_READBACK_SLOTS = 3;
    GLuint m_luminancePbo[LUMINANCE_READBACK_SLOTS] = {};
    GLsync m_luminanceFence[LUMINANCE_READBACK_SLOTS] = {};
    ReadbackQueue m_luminanceQueue{LUMINANCE_READBACK_SLOTS};
    bool m_luminanceWaitFailedLogged = false;
    int m_bloomMipWidths[BLOOM_MIP_COUNT] = {};
    int m_bloomMipHeights[BLOOM_MIP_COUNT] = {};
    bool m_bloomEnabled = true;
    float m_bloomThreshold = 1.0f;
    float m_bloomIntensity = 0.04f;
    float m_bloomFilterRadius = 1.0f;

    // Diagnostic toggles (CLI: --isolate-feature). See header docs above.
    bool m_objectMotionOverlayEnabled = true;
    float m_iblMultiplierOverride = -1.0f;  // <0 means "use material's value"
    bool m_shGridForceDisabled = false;

    // Instanced rendering
    std::unique_ptr<InstanceBuffer> m_instanceBuffer;
    // Parallel previous-frame instance matrices for motion vectors (Slice R1).
    std::unique_ptr<InstanceBuffer> m_prevInstanceBuffer;
    /// Where each instanced batch's matrices sit in m_instanceBuffer during
    /// the point-shadow pass, by batch index (3D_E-1211).
    std::vector<GLintptr> m_pointShadowInstanceOffsets;
    /// Point-shadow pass scratch, by batch index (3D_E-1209): each batch's
    /// signature (0 = not yet hashed this frame) and whether a face being
    /// redrawn draws it, so its matrices must go up.
    std::vector<uint64_t> m_pointShadowBatchSignatures;
    std::vector<uint8_t> m_pointShadowBatchNeeded;
    /// Point-shadow pass scratch, by light slot * 6 + face: the batches that
    /// face sees, and whether it must be drawn this frame (3D_E-1209).
    std::vector<std::vector<uint32_t>> m_pointShadowFaceBatches;
    std::vector<uint64_t> m_pointShadowFaceSignatures;
    std::vector<uint8_t> m_pointShadowFaceDirty;

    // Multi-Draw Indirect (MDI). CPU-side frustum culling happens in scene
    // gather; per-instance GPU culling is future work for a later
    // per-instance-compaction phase (per-instance AABB SSBO, atomic-counter
    // compaction, MDI command-build on GPU) that would reuse
    // assets/shaders/frustum_cull.comp.glsl. Note: ROADMAP E3 was closed by
    // finding 2026-05-02 — wiring the compute shader at per-chunk granularity
    // is redundant with FoliageManager::getVisibleChunks's CPU isAabbInFrustum
    // pass, so the future caller is the per-instance compaction work, not E3.
    std::unique_ptr<MeshPool> m_meshPool;
    std::unique_ptr<IndirectBuffer> m_indirectBuffer;
    // Off, with no setter: nothing registers meshes in m_meshPool (Mesh::upload
    // keeps no CPU copy to append), and the MDI draw lacks the legacy path's
    // skinning, per-batch light probes and single-draw motion vectors, so
    // turning it on would draw wrongly, not faster. See the MDI branch in
    // Renderer::renderScene.
    bool m_mdiEnabled = false;

    // Color grading LUT
    std::unique_ptr<ColorGradingLut> m_colorGradingLut;

    // IBL (Image-Based Lighting)
    std::unique_ptr<EnvironmentMap> m_environmentMap;

    // Stored clear color (re-applied each frame — editor may clobber glClearColor)
    glm::vec3 m_clearColor = glm::vec3(0.1f, 0.1f, 0.12f);

    // Frame counter for staggered cascade updates
    uint32_t m_shadowFrameCount = 0;
    int m_warmupFramesLeft = WARMUP_FRAMES;  ///< See requestWarmup().

    // Reusable per-frame vectors (avoid allocation every frame)
    std::vector<SceneRenderData::RenderItem> m_culledItems;
    std::vector<SceneRenderData::RenderItem> m_sortedTransparentItems;
    /// The index in m_pointLights of the light each point shadow map serves.
    std::vector<int> m_shadowCasters;
    /// Where those lights stand, to find them again in the next frame's list.
    std::vector<glm::vec3> m_shadowCasterPositions;
    /// Where the camera, or the probe a bake captures, was when the point
    /// shadow maps were last drawn.
    glm::vec3 m_shadowCasterEye = glm::vec3(0.0f);
    std::vector<SceneRenderData::RenderItem> m_shadowCasterItems;
    std::vector<SceneRenderData::RenderItem> m_cascadeCulledCasters;

    // Pooled instance batching (avoids per-frame map + vector allocation)
    struct BatchKey
    {
        const Mesh* mesh;
        const Material* material;
        bool mirrored;
        bool operator==(const BatchKey& o) const
        {
            return mesh == o.mesh && material == o.material && mirrored == o.mirrored;
        }
    };
    struct BatchKeyHash
    {
        size_t operator()(const BatchKey& k) const
        {
            size_t h1 = std::hash<const void*>{}(k.mesh);
            size_t h2 = std::hash<const void*>{}(k.material);
            return (h1 ^ (h2 * 2654435761u)) + (k.mirrored ? 1u : 0u);
        }
    };
    using BatchIndexMap = std::unordered_map<BatchKey, size_t, BatchKeyHash>;
    BatchIndexMap m_batchIndexMap;
    std::vector<InstanceBatch> m_instanceBatches;
    size_t m_instanceBatchCount = 0;
    /// Groups @a items into the first batches of @a batches, whose vectors keep
    /// their memory between calls, and returns how many it used.
    static size_t groupIntoBatches(const std::vector<SceneRenderData::RenderItem>& items,
                                   const PrevWorldCache& prevWorldMatrices,
                                   BatchIndexMap& indexMap, std::vector<InstanceBatch>& batches);
    /// The same into the renderer's own batches, with last frame's matrices.
    void buildInstanceBatches(const std::vector<SceneRenderData::RenderItem>& items);

    // Material grouping for MDI path
    std::unordered_map<const Material*, std::vector<const InstanceBatch*>> m_materialGroups;

    // SSAO
    std::unique_ptr<Framebuffer> m_resolveDepthFbo;
    std::unique_ptr<Framebuffer> m_ssaoFbo;
    std::unique_ptr<Framebuffer> m_ssaoBlurFbo;
    GLuint m_ssaoNoiseTexture = 0;
    std::vector<glm::vec3> m_ssaoKernel;
    bool m_ssaoEnabled = true;
    float m_ssaoRadius = 0.5f;
    float m_ssaoBias = 0.025f;
    glm::mat4 m_lastProjection = glm::mat4(1.0f);
    glm::mat4 m_lastView = glm::mat4(1.0f);

    // Screen-space god rays (slice 11.5) — half-res radial-blur fallback,
    // active only when the volumetric froxel path isn't producing god rays.
    std::unique_ptr<Framebuffer> m_godRaysFbo;

    // Screen-space contact shadows
    Shader m_contactShadowShader;
    std::unique_ptr<Framebuffer> m_contactShadowFbo;
    bool m_contactShadowsEnabled = false;  // Disabled: needs G-buffer normals for correct results
    float m_contactShadowLength = 0.5f;   // Max ray length in view space
    int m_contactShadowSteps = 16;

    void generateSsaoKernel();
    void generateSsaoNoiseTexture();

    bool m_skyboxEnabled = true;

    // Dummy SSBO for model matrices (binding point 0) — Mesa requires all declared
    // SSBOs to have valid buffers bound, even when the MDI code path is not taken.
    GLuint m_dummyModelSSBO = 0;

    // Dummy SSBO for previous-frame model matrices (binding point 4, Slice R1) —
    // scene.vert.glsl declares binding 4 unconditionally, so Mesa requires a valid
    // buffer bound on every scene-shader draw (cloth/transparent/non-TAA frames).
    GLuint m_dummyPrevModelSSBO = 0;

    // Fallback textures — Mesa requires ALL declared samplers to have valid textures
    // bound at draw time, even when the shader code path doesn't sample them.
    GLuint m_fallbackTexture = 0;      ///< 1x1 white 2D texture
    GLuint m_fallbackCubemap = 0;      ///< 1x1 black cubemap
    GLuint m_fallbackTexArray = 0;     ///< 1x1x1 2D array texture

    // Skeletal animation bone matrix SSBO (binding point 2).
    // Sized by Renderer::MAX_BONES (public, declared above).
    GLuint m_boneMatrixSSBO = 0;

    // Morph target dummy SSBO (binding point 3) — Mesa safety
    GLuint m_dummyMorphSSBO = 0;

    // Previous-frame bone matrix SSBO (binding point 7, Slice R2) — animated motion
    // vectors. Sized like m_boneMatrixSSBO (MAX_BONES). Bound over the dummy only for
    // skinned drawMesh calls.
    GLuint m_prevBoneMatrixSSBO = 0;

    // Dummy SSBO for previous-frame bone matrices (binding point 7, Slice R2) —
    // scene.vert.glsl declares binding 7 unconditionally, so Mesa requires a valid
    // buffer bound on every scene-shader draw (non-skinned/cloth/transparent/non-TAA).
    GLuint m_dummyPrevBoneSSBO = 0;

    // Water caustics
    GLuint m_causticsTexture = 0;
    CausticsParams m_caustics;
    bool m_underwaterEnabled = false;
    glm::vec3 m_underwaterAbsorption = glm::vec3(0.0f);
    glm::vec3 m_underwaterColour = glm::vec3(0.0f);
    void generateCausticsTexture();

    // Frustum culling statistics (updated each frame in renderScene)
    CullingStats m_cullingStats;

    // Per-frame scratch is the reusable vectors above (m_culledItems,
    // m_sortedTransparentItems, m_shadowCasterItems, m_cascadeCulledCasters),
    // which keep their capacity across frames; there is no frame arena.
};

} // namespace Vestige
