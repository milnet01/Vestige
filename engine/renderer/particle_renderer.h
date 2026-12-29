// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file particle_renderer.h
/// @brief Instanced billboard renderer for particle systems.
#pragma once

#include "renderer/depth_sort.h"
#include "renderer/shader.h"
#include "renderer/texture.h"
#include "renderer/camera.h"
#include "scene/particle_emitter.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige { class GPUParticleEmitter; }  // Forward declaration

namespace Vestige
{

/// @brief Renders particles as camera-facing billboards using instanced drawing.
///
/// Manages a static quad VAO and dynamic per-instance data buffers (position,
/// color, size, normalizedAge). Supports texture binding, soft particles via
/// depth comparison, and per-emitter blend modes.
class ParticleRenderer
{
public:
    ParticleRenderer();
    ~ParticleRenderer();

    // Non-copyable
    ParticleRenderer(const ParticleRenderer&) = delete;
    ParticleRenderer& operator=(const ParticleRenderer&) = delete;

    /// @brief Loads the particle shader.
    /// @param assetPath Base path to the assets directory.
    /// @return True if shader loaded successfully.
    bool init(const std::string& assetPath);

    /// @brief Cleans up GPU resources.
    void shutdown();

    /// @brief Renders all CPU particle emitters in the scene.
    /// @param emitters List of (emitter, worldMatrix) pairs to render.
    /// @param camera Current camera for billboard orientation and sorting.
    /// @param viewProjection The view-projection matrix.
    /// @param depthTexture Scene depth texture for soft particles (0 = disabled).
    /// @param screenWidth Viewport width for soft particle UV calculation.
    /// @param screenHeight Viewport height for soft particle UV calculation.
    /// @param depthToDistance depthTerms() of the projection depthTexture was drawn with.
    void render(const std::vector<std::pair<const ParticleEmitterComponent*, glm::mat4>>& emitters,
                const Camera& camera,
                const glm::mat4& viewProjection,
                GLuint depthTexture = 0,
                int screenWidth = 0,
                int screenHeight = 0,
                const glm::vec4& depthToDistance = DEFAULT_DEPTH_TERMS);

    /// @brief Renders GPU particle emitters using compute-driven indirect draw.
    /// @param emitters List of GPU emitter pointers to render.
    /// @param camera Current camera for billboard orientation and sorting.
    /// @param viewProjection The view-projection matrix.
    /// @param depthTexture Scene depth texture for soft particles (0 = disabled).
    /// @param screenWidth Viewport width for soft particle UV calculation.
    /// @param screenHeight Viewport height for soft particle UV calculation.
    /// @param depthToDistance depthTerms() of the projection depthTexture was drawn with.
    void renderGPU(const std::vector<const GPUParticleEmitter*>& emitters,
                   const Camera& camera,
                   const glm::mat4& viewProjection,
                   GLuint depthTexture = 0,
                   int screenWidth = 0,
                   int screenHeight = 0,
                   const glm::vec4& depthToDistance = DEFAULT_DEPTH_TERMS);

    /// @brief The per-instance position buffer; tests read where each
    ///        emitter's particles went (3D_E-1208).
    GLuint getInstancePositionBuffer() const;

    /// @brief The per-instance size buffer, in the position buffer's order;
    ///        tests check the two still describe the same particles.
    GLuint getInstanceSizeBuffer() const;

private:
    void createQuadVao();
    void ensureInstanceBufferCapacity(int count);
    GLuint getOrLoadTexture(const std::string& path);

    /// @brief Binds the particle texture to unit 0, or a white fallback when
    ///        there is none.
    /// @return True when the emitter's own texture was bound.
    bool bindParticleTexture(const std::string& path);

    /// @brief Fills the m_sorted* arrays with the live particles, farthest
    ///        from the camera first.
    void sortBackToFront(const ParticleData& data, const glm::mat4& view);

    Shader m_shader;
    Shader m_gpuShader;    ///< GPU particle billboard shader (reads from SSBO)
    std::string m_assetPath;

    // GPU particle rendering
    GLuint m_gpuVao = 0;   ///< Empty VAO for GPU particle rendering (vertices generated in shader)

    // Static quad geometry (2 triangles)
    GLuint m_quadVao = 0;
    GLuint m_quadVbo = 0;

    // Per-instance data buffers
    GLuint m_instancePositionVbo = 0;
    GLuint m_instanceColorVbo = 0;
    GLuint m_instanceSizeVbo = 0;
    GLuint m_instanceAgeVbo = 0;    // per-instance normalizedAge; particle.vert passes it on, particle.frag does not use it yet
    int m_instanceBufferCapacity = 0;
    /// First unclaimed instance. Each emitter takes the next range, so it never
    /// overwrites one an earlier draw may still be reading (3D_E-1208).
    int m_instanceCursor = 0;

    // One alpha-blended emitter's particles in draw order, kept between frames
    // for their memory.
    std::vector<DepthSortEntry> m_sortOrder;
    std::vector<DepthSortEntry> m_sortScratch;
    std::vector<glm::vec3> m_sortedPositions;
    std::vector<glm::vec4> m_sortedColors;
    std::vector<float> m_sortedSizes;
    std::vector<float> m_sortedAges;

    // Texture cache (path → texture; a null entry is a failed load, not retried)
    std::unordered_map<std::string, std::unique_ptr<Texture>> m_textureCache;
};

} // namespace Vestige
