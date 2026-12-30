// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_renderer.cpp
/// @brief FoliageRenderer implementation — instanced star-mesh grass with wind.
#include "renderer/foliage_renderer.h"
#include "profiler/run_inputs.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/sampler_fallback.h"
#include "renderer/directional_shadow_uniforms.h"
#include "renderer/scoped_blend_state.h"
#include "renderer/scoped_cull_face.h"
#include "renderer/tree_renderer.h"
#include "core/logger.h"
#include "utils/load_guard.h"
#include "utils/stb_pixels.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace Vestige
{

FoliageRenderer::~FoliageRenderer()
{
    shutdown();
}

bool FoliageRenderer::init(const std::string& assetPath)
{
    if (m_initialized)
    {
        return true;
    }

    // Load foliage shaders
    if (!m_shader.loadFromFiles(assetPath + "/shaders/foliage.vert.glsl",
                                assetPath + "/shaders/foliage.frag.glsl"))
    {
        Logger::error("Failed to load foliage shaders");
        return false;
    }

    // Load foliage shadow shaders
    if (!m_shadowShader.loadFromFiles(assetPath + "/shaders/foliage_shadow.vert.glsl",
                                      assetPath + "/shaders/foliage_shadow.frag.glsl"))
    {
        Logger::warning("Failed to load foliage shadow shaders — grass won't cast shadows");
    }

    createStarMesh();
    generateTypeTextures();

    m_initialized = true;
    Logger::info("Foliage renderer initialized");
    return true;
}

void FoliageRenderer::shutdown()
{
    if (m_ringUploads > 0)
    {
        Logger::info("Foliage instance ring: " + std::to_string(m_ringUploads) + " uploads, "
                     + std::to_string(m_ringWraps) + " wraps, " + std::to_string(m_ringGrows)
                     + " grows, capacity " + std::to_string(m_instanceCapacity));
        m_ringUploads = m_ringWraps = m_ringGrows = 0;  // shutdown can run twice
    }
    if (m_starVao != 0)
    {
        glDeleteVertexArrays(1, &m_starVao);
        m_starVao = 0;
    }
    if (m_starVbo != 0)
    {
        glDeleteBuffers(1, &m_starVbo);
        m_starVbo = 0;
    }
    if (m_instanceVbo != 0)
    {
        glDeleteBuffers(1, &m_instanceVbo);
        m_instanceVbo = 0;
    }
    for (auto& [typeId, tex] : m_typeTextures)
    {
        if (tex != 0)
        {
            glDeleteTextures(1, &tex);
        }
    }
    m_typeTextures.clear();
    m_instanceCapacity = 0;
    m_shader.destroy();
    m_shadowShader.destroy();
    m_initialized = false;
}

void FoliageRenderer::render(
    const std::vector<const FoliageChunk*>& chunks,
    const Camera& camera,
    const glm::mat4& viewProjection,
    float time,
    float maxDistance,
    CascadedShadowMap* csm,
    const DirectionalLight* dirLight,
    const glm::vec4& clipPlane)
{
    if (!m_initialized || chunks.empty())
    {
        return;
    }

    // Collect visible foliage instances grouped by type
    for (auto& [typeId, vec] : m_visibleByType)
    {
        vec.clear();
    }

    glm::vec3 camPos = camera.getPosition();
    float maxDistSq = maxDistance * maxDistance;

    for (const FoliageChunk* chunk : chunks)
    {
        // X/Z distance only, so the centre comes from the grid cell (3D_E-1155).
        const glm::vec2 chunkCenter = chunk->getCenterXZ();
        const float dx = chunkCenter.x - camPos.x;
        const float dz = chunkCenter.y - camPos.z;
        float chunkDistSq = dx * dx + dz * dz;
        float chunkRadius = FoliageChunk::CHUNK_SIZE * 0.707f;
        if (chunkDistSq > (maxDistance + chunkRadius) * (maxDistance + chunkRadius))
        {
            continue;
        }

        for (const auto& [typeId, instances] : chunk->getFoliageByType())
        {
            // AUDIT M30: hoist the map lookup out of the per-instance loop —
            // one hash probe per (chunk, typeId) instead of per (chunk, typeId,
            // instance). Thousands of probes per frame become tens.
            auto& visibleVec = m_visibleByType[typeId];
            for (const auto& inst : instances)
            {
                glm::vec3 d = inst.position - camPos;
                float distSq = d.x * d.x + d.z * d.z;
                if (distSq <= maxDistSq)
                {
                    visibleVec.push_back(inst);
                }
            }
        }
    }

    // Check if anything is visible
    bool anyVisible = false;
    for (const auto& [typeId, vec] : m_visibleByType)
    {
        if (!vec.empty())
        {
            anyVisible = true;
            break;
        }
    }
    if (!anyVisible)
    {
        return;
    }

    // Set up shared shader state
    m_shader.use();
    m_shader.setMat4("u_viewProjection", viewProjection);
    m_shader.setMat4("u_view", camera.getViewMatrix());
    m_shader.setFloat("u_time", time);
    m_shader.setVec3("u_windDirection", glm::normalize(windDirection));
    m_shader.setFloat("u_maxDistance", maxDistance);
    m_shader.setVec3("u_cameraPos", camPos);
    m_shader.setVec4("u_clipPlane", clipPlane);

    // Sun + CSM shadow receive (shared with grass, trees and terrain).
    setDirectionalLightUniforms(m_shader, dirLight);
    setCascadeShadowUniforms(m_shader, dirLight != nullptr ? csm : nullptr);

    m_shader.setInt("u_texture", 0);

    // R4: bracket blend + cull state via RAII so the foliage pass
    // composes safely with any caller state (the previous bare
    // `glEnable(GL_BLEND)` / `glDisable(GL_CULL_FACE)` + manual
    // re-restore at end-of-function assumed the caller had blend
    // off / cull on, which doesn't hold under e.g. an editor debug-
    // draw mode that runs with cull off).
    ScopedBlendState blendGuard{true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
    ScopedCullFace cullGuard{false};
    glBindVertexArray(m_starVao);

    // Draw each foliage type with its own texture
    for (const auto& [typeId, instances] : m_visibleByType)
    {
        if (instances.empty())
        {
            continue;
        }

        // Bind type-specific texture (fall back to type 0 if unknown)
        auto texIt = m_typeTextures.find(typeId);
        if (texIt == m_typeTextures.end())
        {
            texIt = m_typeTextures.find(0);
        }
        if (texIt != m_typeTextures.end())
        {
            glBindTextureUnit(0, texIt->second);
        }

        setWindUniforms(m_shader, typeId);
        const GLuint first = uploadInstances(instances);
        glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, 18,
                                          static_cast<GLsizei>(instances.size()), first);
    }

    // R4: blend + cull state restored by RAII on function exit (was
    // a manual `glEnable(GL_CULL_FACE)` + `glDisable(GL_BLEND)` pair
    // that assumed caller's prior state — see ScopedBlendState /
    // ScopedCullFace constructions above).
}

FoliageWind FoliageRenderer::currentWind(uint32_t typeId) const
{
    const FoliageWind standard;
    FoliageWind wind;
    if (typeWinds != nullptr)
    {
        const auto it = typeWinds->find(typeId);
        if (it != typeWinds->end())
        {
            wind = it->second;
        }
    }
    wind.amplitude *= windAmplitude / standard.amplitude;
    wind.frequency *= windFrequency / standard.frequency;
    return wind;
}

void FoliageRenderer::setWindUniforms(Shader& shader, uint32_t typeId) const
{
    const FoliageWind wind = currentWind(typeId);
    shader.setFloat("u_windAmplitude", wind.amplitude);
    shader.setFloat("u_windFrequency", wind.frequency);
}

void FoliageRenderer::prepareShadowCasters(
    const std::vector<const FoliageChunk*>& chunks,
    const Camera& camera)
{
    m_shadowRuns.clear();
    // castShadows == false is the Low quality tier's grass-shadow cut (3D_E-0038
    // B3): early-out here keeps the decision in the renderer, caller untouched.
    if (!m_initialized || !castShadows || !m_shadowShader.getId() || chunks.empty())
    {
        return;
    }

    for (auto& [typeId, vec] : m_shadowByType)
    {
        vec.clear();
    }
    for (auto& [typeId, runs] : m_shadowRunsByType)
    {
        runs.clear();
    }

    glm::vec3 camPos = camera.getPosition();
    float maxDistSq = shadowMaxDistance * shadowMaxDistance;
    // A card reaches at most CARD_HEIGHT·scale from its root (its half width is
    // smaller) and sways at most its type's amplitude sideways.

    for (const FoliageChunk* chunk : chunks)
    {
        // X/Z distance only, so the centre comes from the grid cell (3D_E-1155).
        const glm::vec2 chunkCenter = chunk->getCenterXZ();
        const float dx = chunkCenter.x - camPos.x;
        const float dz = chunkCenter.y - camPos.z;
        float chunkDistSq = dx * dx + dz * dz;
        float chunkRadius = FoliageChunk::CHUNK_SIZE * 0.707f;
        if (chunkDistSq > (shadowMaxDistance + chunkRadius) * (shadowMaxDistance + chunkRadius))
        {
            continue;
        }

        for (const auto& [typeId, instances] : chunk->getFoliageByType())
        {
            // AUDIT M30: one hash probe per (chunk, typeId), not per instance.
            auto& visibleVec = m_shadowByType[typeId];
            const size_t begin = visibleVec.size();
            glm::vec3 lo(std::numeric_limits<float>::max());
            glm::vec3 hi(std::numeric_limits<float>::lowest());
            float maxScale = 0.0f;
            for (const auto& inst : instances)
            {
                glm::vec3 d = inst.position - camPos;
                float distSq = d.x * d.x + d.z * d.z;
                if (distSq <= maxDistSq)
                {
                    visibleVec.push_back(inst);
                    lo = glm::min(lo, inst.position);
                    hi = glm::max(hi, inst.position);
                    maxScale = std::max(maxScale, std::abs(inst.scale));
                }
            }
            if (visibleVec.size() > begin)
            {
                const glm::vec3 reach(maxScale * CARD_HEIGHT
                                      + std::abs(currentWind(typeId).amplitude));
                m_shadowRunsByType[typeId].push_back(
                    {typeId, AABB{lo - reach, hi + reach}, static_cast<GLuint>(begin),
                     static_cast<GLsizei>(visibleVec.size() - begin)});
            }
        }
    }

    m_shadowInstances.clear();
    for (const auto& [typeId, vec] : m_shadowByType)
    {
        const auto offset = static_cast<GLuint>(m_shadowInstances.size());
        m_shadowInstances.insert(m_shadowInstances.end(), vec.begin(), vec.end());
        for (ShadowRun run : m_shadowRunsByType[typeId])
        {
            run.first += offset;
            m_shadowRuns.push_back(run);
        }
    }
    if (m_shadowInstances.empty())
    {
        return;
    }

    // One upload for every type and cascade. Separate uploads could wrap the
    // ring buffer, whose discard would drop a range a later cascade still draws.
    const GLuint base = uploadInstances(m_shadowInstances);
    for (ShadowRun& run : m_shadowRuns)
    {
        run.first += base;
    }
}

void FoliageRenderer::renderShadow(
    const glm::mat4& lightSpaceMatrix,
    float time,
    const glm::vec3& lightRadiance,
    const glm::vec3& lightDir)
{
    if (m_shadowRuns.empty())
    {
        return;
    }

    m_shadowShader.use();
    m_shadowShader.setMat4("u_lightSpaceMatrix", lightSpaceMatrix);
    m_shadowShader.setFloat("u_time", time);
    m_shadowShader.setVec3("u_windDirection", glm::normalize(windDirection));
    m_shadowShader.setInt("u_texture", 0);
    // Phase 13 G1: directional radiance + travel direction for the RSM flux term.
    m_shadowShader.setVec3("u_lightRadiance", lightRadiance);
    m_shadowShader.setVec3("u_lightDir", lightDir);

    // R4: bracket cull state — shadow pass disables culling so two-
    // sided star-mesh foliage shadows correctly, RAII restores the
    // caller's prior enable bit on function exit.
    ScopedCullFace cullGuard{false};
    glBindVertexArray(m_starVao);

    // Adjacent runs of one type sit next to each other in the buffer, so the
    // runs inside this cascade merge into as few draws as possible.
    bool typeBound = false;
    uint32_t boundType = 0;
    GLuint first = 0;
    GLsizei count = 0;
    auto flush = [&]()
    {
        if (count > 0)
        {
            glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, 18, count, first);
        }
        count = 0;
    };

    for (const ShadowRun& run : m_shadowRuns)
    {
        if (!CascadedShadowMap::boundsOverlapCascadeXY(lightSpaceMatrix, run.bounds))
        {
            continue;
        }
        if (!typeBound || run.typeId != boundType)
        {
            flush();
            auto texIt = m_typeTextures.find(run.typeId);
            if (texIt == m_typeTextures.end())
            {
                texIt = m_typeTextures.find(0);
            }
            if (texIt != m_typeTextures.end())
            {
                glBindTextureUnit(0, texIt->second);
            }
            setWindUniforms(m_shadowShader, run.typeId);
            typeBound = true;
            boundType = run.typeId;
        }
        if (count > 0 && run.first == first + static_cast<GLuint>(count))
        {
            count += run.count;
        }
        else
        {
            flush();
            first = run.first;
            count = run.count;
        }
    }
    flush();
}

void FoliageRenderer::createStarMesh()
{
    // A 3-quad star mesh: 3 intersecting vertical quads at 60-degree intervals.
    // Each quad: 2 triangles, 6 vertices. Total: 18 vertices.
    // Card dimensions: 2·CARD_HALF_WIDTH (0.26 m) wide, `height` tall. The wider
    // card (was 0.15 m) is the C2 dense-grass lever — fewer, wider clumps cover the
    // ground continuously (density design §4.2).
    const float halfWidth = CARD_HALF_WIDTH;
    const float height = CARD_HEIGHT;

    struct Vertex
    {
        glm::vec3 position;
        glm::vec2 texCoord;
    };

    std::vector<Vertex> vertices;
    vertices.reserve(18);

    // 3 quads at 0, 60, 120 degrees around Y axis
    for (int i = 0; i < 3; ++i)
    {
        float angle = static_cast<float>(i) * glm::radians(60.0f);
        float s = std::sin(angle);
        float c = std::cos(angle);

        glm::vec3 right(c * halfWidth, 0.0f, s * halfWidth);

        // Quad corners
        glm::vec3 bl = -right;                        // bottom-left
        glm::vec3 br = right;                         // bottom-right
        glm::vec3 tl = -right + glm::vec3(0, height, 0);  // top-left
        glm::vec3 tr = right + glm::vec3(0, height, 0);   // top-right

        // Triangle 1: bl, br, tr
        vertices.push_back({bl, {0.0f, 0.0f}});
        vertices.push_back({br, {1.0f, 0.0f}});
        vertices.push_back({tr, {1.0f, 1.0f}});

        // Triangle 2: bl, tr, tl
        vertices.push_back({bl, {0.0f, 0.0f}});
        vertices.push_back({tr, {1.0f, 1.0f}});
        vertices.push_back({tl, {0.0f, 1.0f}});
    }

    // Create VAO and VBO for the star mesh (DSA)
    glCreateVertexArrays(1, &m_starVao);
    glCreateBuffers(1, &m_starVbo);

    // Upload star mesh geometry (immutable, static)
    glNamedBufferStorage(m_starVbo, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                         vertices.data(), 0);

    // Bind VBO to VAO binding point 0
    glVertexArrayVertexBuffer(m_starVao, 0, m_starVbo, 0, sizeof(Vertex));

    // Position attribute (location 0, binding 0)
    glEnableVertexArrayAttrib(m_starVao, 0);
    glVertexArrayAttribFormat(m_starVao, 0, 3, GL_FLOAT, GL_FALSE,
                              offsetof(Vertex, position));
    glVertexArrayAttribBinding(m_starVao, 0, 0);

    // TexCoord attribute (location 1, binding 0)
    glEnableVertexArrayAttrib(m_starVao, 1);
    glVertexArrayAttribFormat(m_starVao, 1, 2, GL_FLOAT, GL_FALSE,
                              offsetof(Vertex, texCoord));
    glVertexArrayAttribBinding(m_starVao, 1, 0);

    // Create instance VBO with a generous initial capacity so the first
    // `uploadInstances()` call doesn't have to delete + recreate the
    // buffer mid-frame. Steady-state growth uses 2× expansion (see
    // `uploadInstances`), so a chunk of typical density (≤ INITIAL_CAPACITY
    // visible instances, common for grass/rocks/trees in one biome)
    // never triggers a reallocation. (Phase 10.9 Pe3.)
    m_instanceCapacity = INITIAL_INSTANCE_CAPACITY;
    m_instanceCursor = 0;
    glCreateBuffers(1, &m_instanceVbo);
    glNamedBufferStorage(m_instanceVbo,
                         m_instanceCapacity * static_cast<GLsizeiptr>(sizeof(FoliageInstance)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);
    glVertexArrayVertexBuffer(m_starVao, 1, m_instanceVbo, 0, sizeof(FoliageInstance));

    // Per-instance attributes layout (binding 1):
    // location 3: vec3 i_position  (offset 0)
    // location 4: float i_rotation (offset 12)
    // location 5: float i_scale    (offset 16)
    // location 6: vec3 i_colorTint (offset 20)
    // Total stride: 32 bytes (matches FoliageInstance layout)

    // i_position (location 3, binding 1)
    glEnableVertexArrayAttrib(m_starVao, 3);
    glVertexArrayAttribFormat(m_starVao, 3, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_starVao, 3, 1);
    glVertexArrayBindingDivisor(m_starVao, 1, 1);

    // i_rotation (location 4, binding 1)
    glEnableVertexArrayAttrib(m_starVao, 4);
    glVertexArrayAttribFormat(m_starVao, 4, 1, GL_FLOAT, GL_FALSE, 12);
    glVertexArrayAttribBinding(m_starVao, 4, 1);

    // i_scale (location 5, binding 1)
    glEnableVertexArrayAttrib(m_starVao, 5);
    glVertexArrayAttribFormat(m_starVao, 5, 1, GL_FLOAT, GL_FALSE, 16);
    glVertexArrayAttribBinding(m_starVao, 5, 1);

    // i_colorTint (location 6, binding 1)
    glEnableVertexArrayAttrib(m_starVao, 6);
    glVertexArrayAttribFormat(m_starVao, 6, 3, GL_FLOAT, GL_FALSE, 20);
    glVertexArrayAttribBinding(m_starVao, 6, 1);
}

void FoliageRenderer::generateTypeTextures()
{
    // Generate procedural textures for each built-in foliage type
    // 0 = Short Grass, 1 = Tall Grass, 2 = Flowers, 3 = Ferns
    int generated = 0;
    for (uint32_t typeId = 0; typeId < 4; typeId++)
    {
        m_typeTextures[typeId] = generateProceduralTexture(typeId);
        if (m_typeTextures[typeId] == 0)
        {
            Logger::warning("FoliageRenderer: no procedural texture for foliage type "
                            + std::to_string(typeId) + " (GL upload failed)");
            continue;
        }
        ++generated;
    }
    Logger::info("Foliage textures generated: " + std::to_string(generated)
                 + " of 4 types (grass, tall grass, flowers, ferns)");
}

GLuint FoliageRenderer::generateProceduralTexture(uint32_t typeId)
{
    const int width = 32;
    const int height = 64;
    std::vector<uint8_t> pixels(width * height * 4);

    for (int y = 0; y < height; ++y)
    {
        float t = static_cast<float>(y) / static_cast<float>(height - 1);
        for (int x = 0; x < width; ++x)
        {
            float u = static_cast<float>(x) / static_cast<float>(width - 1);
            float distFromCenter = std::abs(u - 0.5f) * 2.0f;

            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
            float a = 0.0f;

            if (typeId == 0)
            {
                // Short Grass — a tuft of several THIN blades. A single wide
                // blade (the old code) filled ~70% of the quad and read as a
                // solid cone once alpha-tested; thin separated blades read as
                // grass. Each blade curves (leans with height) and tapers to a
                // point at its own top.
                struct Blade { float center; float lean; float topT; };
                static constexpr Blade blades[] = {
                    {0.30f, -0.14f, 0.80f},
                    {0.50f,  0.02f, 1.00f},
                    {0.70f,  0.13f, 0.86f},
                };
                constexpr float baseHalf = 0.055f;  // blade half-width at the base
                for (const Blade& bl : blades)
                {
                    if (t > bl.topT) continue;
                    const float bx = bl.center + bl.lean * t;     // curved stalk
                    const float hw = baseHalf * (1.0f - 0.9f * t); // taper to tip
                    if (hw <= 0.0f) continue;
                    const float d = std::abs(u - bx);
                    if (d >= hw) continue;
                    const float dn = d / hw;
                    float cov = 1.0f - dn * dn;                    // soft edge
                    if (t > bl.topT - 0.14f)                       // fade the tip
                    {
                        cov *= (bl.topT - t) / 0.14f;
                    }
                    a = std::max(a, cov);
                }
                // Green gradient — darker at the base, brighter toward the tip.
                r = 0.13f + 0.07f * (1.0f - t);
                g = 0.40f + 0.30f * t;
                b = 0.07f;
            }
            else if (typeId == 1)
            {
                // Tall Grass — wider, darker blade with drooping tip
                float bladeWidth = 0.35f + 0.35f * (1.0f - t);
                a = (distFromCenter < bladeWidth) ? 1.0f : 0.0f;
                if (distFromCenter > bladeWidth * 0.7f && distFromCenter < bladeWidth)
                {
                    a = 1.0f - (distFromCenter - bladeWidth * 0.7f) / (bladeWidth * 0.3f);
                }
                if (t > 0.85f)
                {
                    a *= 1.0f - (t - 0.85f) / 0.15f;
                }
                r = 0.12f + 0.06f * (1.0f - t);
                g = 0.35f + 0.2f * t;
                b = 0.06f;
            }
            else if (typeId == 2)
            {
                // Flowers — green stem with colored petal cluster at top
                bool isStem = (distFromCenter < 0.15f) && (t < 0.65f);
                bool isPetal = (t > 0.5f) && (distFromCenter < (0.6f - 0.3f * (t - 0.5f) * 2.0f));

                if (isPetal)
                {
                    // Colorful petal — warm red/yellow/pink
                    r = 0.85f + 0.15f * std::sin(u * 6.28f);
                    g = 0.35f + 0.2f * t;
                    b = 0.15f + 0.3f * std::cos(u * 3.14f);
                    a = 1.0f;
                    // Soft petal edge
                    float petalEdge = 0.6f - 0.3f * (t - 0.5f) * 2.0f;
                    if (distFromCenter > petalEdge * 0.7f)
                    {
                        a = 1.0f - (distFromCenter - petalEdge * 0.7f) / (petalEdge * 0.3f);
                    }
                    if (t > 0.9f)
                    {
                        a *= 1.0f - (t - 0.9f) / 0.1f;
                    }
                }
                else if (isStem)
                {
                    r = 0.12f;
                    g = 0.4f;
                    b = 0.06f;
                    a = 1.0f;
                }
            }
            else if (typeId == 3)
            {
                // Fern — wide frond shape with jagged edges
                float frondWidth = 0.5f * (1.0f - 0.6f * t);
                float jaggedOffset = 0.08f * std::sin(t * 20.0f);
                float effectiveWidth = frondWidth + jaggedOffset;

                a = (distFromCenter < effectiveWidth) ? 1.0f : 0.0f;
                if (distFromCenter > effectiveWidth * 0.6f && distFromCenter < effectiveWidth)
                {
                    a = 1.0f - (distFromCenter - effectiveWidth * 0.6f) / (effectiveWidth * 0.4f);
                }
                if (t > 0.9f)
                {
                    a *= 1.0f - (t - 0.9f) / 0.1f;
                }
                // Deep green fern color
                r = 0.08f + 0.05f * (1.0f - t);
                g = 0.3f + 0.25f * t;
                b = 0.1f + 0.05f * t;
            }

            a = std::max(0.0f, std::min(1.0f, a));

            size_t idx = static_cast<size_t>((y * width + x) * 4);
            pixels[idx + 0] = static_cast<uint8_t>(r * 255.0f);
            pixels[idx + 1] = static_cast<uint8_t>(g * 255.0f);
            pixels[idx + 2] = static_cast<uint8_t>(b * 255.0f);
            pixels[idx + 3] = static_cast<uint8_t>(a * 255.0f);
        }
    }

    return uploadRGBA8(pixels.data(), width, height);
}

GLuint FoliageRenderer::uploadRGBA8(const uint8_t* pixels, int w, int h)
{
    // Shared GL upload for both the procedural generator and setTypeTexture
    // (Rule 3): immutable storage + full mip chain, LINEAR_MIPMAP_LINEAR /
    // CLAMP_TO_EDGE — the star-mesh quads map one texture per face.
    // Report and clear an older error, so the check below sees only this
    // upload's.
    for (GLenum err = glGetError(); err != GL_NO_ERROR; err = glGetError())
    {
        Logger::warning("FoliageRenderer: GL error " + std::to_string(err)
                        + " was pending before a texture upload");
    }
    GLuint texture = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    GLsizei mipLevels = 1 + static_cast<GLsizei>(
        std::floor(std::log2(std::max(w, h))));
    glTextureStorage2D(texture, mipLevels, GL_RGBA8, w, h);
    glTextureSubImage2D(texture, 0, 0, 0, w, h,
                        GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateTextureMipmap(texture);

    // A texture left without storage (out of GPU memory, for one) samples
    // black: report failure so the caller keeps its current texture.
    if (glGetError() != GL_NO_ERROR)
    {
        glDeleteTextures(1, &texture);
        return 0;
    }
    return texture;
}

void FoliageRenderer::setQuality(FoliageQuality quality)
{
    // 3D_E-0038 B3: map the graphics quality tier to the two runtime grass knobs.
    // Distance is the highest-value meadow perf lever (fewer metres = fewer
    // instances drawn); Low also drops the grass shadow pass.
    switch (quality)
    {
    case FoliageQuality::Low:
        renderDistance = 45.0f;
        castShadows = false;
        break;
    case FoliageQuality::Medium:
        renderDistance = 70.0f;
        castShadows = true;
        break;
    case FoliageQuality::High:
        renderDistance = 100.0f;
        castShadows = true;
        break;
    }
}

void FoliageRenderer::setTypeTexture(uint32_t typeId, const std::string& path)
{
    // 3D_E-0038 B1 (grass design §4.1): honour a real blade texture through the
    // FoliageTypeConfig.texturePath slot, with a procedural fallback. Must run
    // after init() so a procedural default already exists to keep on failure.
    if (!m_initialized)
    {
        Logger::warning("FoliageRenderer::setTypeTexture called before init(); ignored");
        return;
    }
    if (path.empty())
    {
        return;  // empty path = "no override": silently keep the current texture
    }
    loadOrRefuse("Texture", path, [&] { return readTypeTexture(typeId, path); });
}

bool FoliageRenderer::readTypeTexture(uint32_t typeId, const std::string& path)
{
    // Engine texture convention (matches terrain_material_set): row 0 is the image
    // top, so flip on load to map image-top -> quad-top (texCoord v = 1).
    stbi_set_flip_vertically_on_load_thread(true);
    int w = 0;
    int h = 0;
    int channels = 0;
    noteRunInput(path);
    StbPixels<unsigned char> data(
        stbi_load(path.c_str(), &w, &h, &channels, 4));  // force RGBA
    const bool decodeNull = (data == nullptr);

    // Upload into a TEMPORARY handle first — the old texture is never freed until
    // the replacement is known-good, so neither a decode nor a GL-upload failure
    // can strand this type with no texture (grass design §4.1).
    GLuint uploaded = 0;
    if (!decodeNull)
    {
        uploaded = uploadRGBA8(data.get(), w, h);
        data.reset();
    }

    if (!foliageAdoptLoadedTexture(/*pathEmpty=*/false, decodeNull, uploaded))
    {
        if (uploaded != 0)
        {
            glDeleteTextures(1, &uploaded);
        }
        const char* why = decodeNull
            ? (stbi_failure_reason() ? stbi_failure_reason() : "decode failed")
            : "GL upload failed";
        Logger::warning("FoliageRenderer::setTypeTexture: could not load '" + path
                        + "' (" + why + "); keeping current texture");
        return false;
    }

    // Adopt: free the old handle (the procedural default) before replacing it.
    auto it = m_typeTextures.find(typeId);
    if (it != m_typeTextures.end() && it->second != 0)
    {
        glDeleteTextures(1, &it->second);
    }
    m_typeTextures[typeId] = uploaded;
    return true;
}

GLuint FoliageRenderer::uploadInstances(const std::vector<FoliageInstance>& instances)
{
    int count = static_cast<int>(instances.size());

    if (count > m_instanceCapacity)
    {
        // Phase 10.9 Pe3: 2× grow-in-place. Previous policy was
        // `count + count/4 + 256` (~1.25× + small floor), which on a
        // density spike could trigger 2-3 reallocations as the headroom
        // was eaten up incrementally. Geometric 2× growth amortises to
        // O(1) reallocations across a single playthrough; combined with
        // the generous initial capacity (set in initialize()), most
        // scenes never reallocate after engine start.
        const int doubled = m_instanceCapacity * 2;
        m_instanceCapacity = std::max(count + 256, doubled);
        ++m_ringGrows;

        // Buffer storage is immutable (GL_DYNAMIC_STORAGE_BIT for SubData
        // updates only). Resizing requires destroy + recreate.
        glDeleteBuffers(1, &m_instanceVbo);
        glCreateBuffers(1, &m_instanceVbo);
        glNamedBufferStorage(m_instanceVbo,
                             m_instanceCapacity * static_cast<GLsizeiptr>(sizeof(FoliageInstance)),
                             nullptr, GL_DYNAMIC_STORAGE_BIT);

        // Re-bind to VAO binding point 1
        glVertexArrayVertexBuffer(m_starVao, 1, m_instanceVbo, 0, sizeof(FoliageInstance));
        m_instanceCursor = 0;
    }

    bool wrapped = false;
    const int first = TreeRenderer::claimInstanceRange(m_instanceCursor, count,
                                                       m_instanceCapacity, wrapped);
    ++m_ringUploads;
    if (wrapped)
    {
        ++m_ringWraps;
        // Back at the start, where an earlier draw may still be reading:
        // declare the old contents dead so the driver hands out fresh
        // storage instead of waiting for that draw.
        glInvalidateBufferData(m_instanceVbo);
    }
    glNamedBufferSubData(m_instanceVbo,
                         first * static_cast<GLintptr>(sizeof(FoliageInstance)),
                         count * static_cast<GLsizeiptr>(sizeof(FoliageInstance)),
                         instances.data());
    return static_cast<GLuint>(first);
}

} // namespace Vestige
