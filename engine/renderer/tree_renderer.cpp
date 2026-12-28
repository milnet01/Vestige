// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tree_renderer.cpp
/// @brief TreeRenderer — real artist trees, 3-bucket mesh LOD + billboard crossfade.
///
/// Design: docs/phases/phase_10_meadow_realism_c_trees_plants_design.md (3D_E-0033).
/// Deviation from §4.4: the doc describes flattening node transforms *into
/// vertices* at load. The engine's Mesh discards its CPU vertex data after
/// upload(), so that is not implementable against a ResourceManager-loaded
/// Model. The functionally identical path used here keeps the shared cached
/// Model + Mesh VAOs untouched and applies each node's baked world matrix as a
/// per-draw `u_nodeMatrix` uniform in the vertex shader — same rendered result,
/// full ResourceManager reuse, no per-instance vertex duplication.
#include "renderer/tree_renderer.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/directional_shadow_uniforms.h"
#include "renderer/sampler_fallback.h"
#include "renderer/scoped_cull_face.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "core/logger.h"

#include "renderer/mesh.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>

namespace Vestige
{

namespace
{

/// Grows @p bounds (reset first when @p reset) by every prim's mesh bounds in
/// tree-local space, through its node matrix. False when a prim's mesh has no
/// bounds, or the first list has no prims, so the extent is unknown.
template <typename Prims>
bool extendLocalBounds(const Prims& prims, AABB& bounds, bool reset)
{
    if (reset)
    {
        bounds = AABB{glm::vec3(std::numeric_limits<float>::max()),
                      glm::vec3(std::numeric_limits<float>::lowest())};
    }
    bool any = !reset;
    for (const auto& prim : prims)
    {
        if (!prim.mesh)
        {
            continue;
        }
        const AABB& local = prim.mesh->getLocalBounds();
        if (local.getSize() == glm::vec3(0.0f))
        {
            return false;
        }
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 p((corner & 1) ? local.max.x : local.min.x,
                              (corner & 2) ? local.max.y : local.min.y,
                              (corner & 4) ? local.max.z : local.min.z);
            const glm::vec3 node(prim.nodeMatrix * glm::vec4(p, 1.0f));
            bounds.min = glm::min(bounds.min, node);
            bounds.max = glm::max(bounds.max, node);
        }
        any = true;
    }
    return any;
}

} // namespace

namespace
{
/// @brief Pre-sized shared instance buffer capacity — a meadow rarely has more
///        than a few hundred trees of one species in one tier at once, so this
///        holds without a mid-frame grow (256 KB mat4 + 8 KB alpha).
constexpr int INITIAL_MESH_CAPACITY = 4096;
}

TreeRenderer::~TreeRenderer()
{
    shutdown();
}

bool TreeRenderer::init(const std::string& assetPath)
{
    if (m_initialized)
    {
        return true;
    }

    if (!m_meshShader.loadFromFiles(assetPath + "/shaders/tree_mesh.vert.glsl",
                                     assetPath + "/shaders/tree_mesh.frag.glsl"))
    {
        Logger::error("Failed to load tree mesh shaders");
        return false;
    }
    // Shadow-caster shader (LOD0 + mid → cascade depth + RSM flux, T4). Trees
    // still render if this fails; they just won't cast ground shadows.
    if (!m_shadowShader.loadFromFiles(assetPath + "/shaders/tree_shadow.vert.glsl",
                                       assetPath + "/shaders/tree_shadow.frag.glsl"))
    {
        Logger::warning("Failed to load tree shadow shaders — trees won't cast shadows");
    }
    // Shared instanced-mesh streams (model mat4 @ binding 1, crossfade alpha @ binding 3).
    glCreateBuffers(1, &m_meshInstanceVbo);
    glCreateBuffers(1, &m_meshAlphaVbo);
    m_meshInstanceCapacity = INITIAL_MESH_CAPACITY;
    glNamedBufferStorage(m_meshInstanceVbo,
                         m_meshInstanceCapacity * static_cast<GLsizeiptr>(sizeof(glm::mat4)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);
    glNamedBufferStorage(m_meshAlphaVbo,
                         m_meshInstanceCapacity * static_cast<GLsizeiptr>(sizeof(float)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);

    m_initialized = true;
    Logger::info("Tree renderer initialized");
    return true;
}

void TreeRenderer::shutdown()
{
    if (m_ringUploads > 0)
    {
        Logger::info("Tree instance ring: " + std::to_string(m_ringUploads) + " uploads, "
                     + std::to_string(m_ringWraps) + " wraps, " + std::to_string(m_ringGrows)
                     + " grows, capacity " + std::to_string(m_meshInstanceCapacity));
        m_ringUploads = m_ringWraps = m_ringGrows = 0;  // shutdown can run twice
    }
    if (m_meshInstanceVbo != 0) { glDeleteBuffers(1, &m_meshInstanceVbo); m_meshInstanceVbo = 0; }
    if (m_meshAlphaVbo != 0) { glDeleteBuffers(1, &m_meshAlphaVbo); m_meshAlphaVbo = 0; }
    m_meshInstanceCapacity = 0;
    m_species.clear();
    m_lod0BySpecies.clear();
    m_midBySpecies.clear();
    m_bbBySpecies.clear();
    m_shadowLod0BySpecies.clear();
    m_shadowMidBySpecies.clear();
    m_meshShader.destroy();
    m_shadowShader.destroy();
    m_initialized = false;
}

void TreeRenderer::setQuality(TreeQuality quality)
{
    // High is the header's default tuning. The cheaper tiers pull the two
    // EXPENSIVE boundaries in hard (lodDistance, billboardDistance) but keep
    // maxDistance long: the cost is the LOD0/mid meshes, whereas the far tier is
    // the cheap impostor, and that impostor treeline is what masks the blurry
    // 1K-HDRI horizon. Shortening maxDistance to "save" it would cull the
    // silhouette and buy almost no frame time — a visible cliff for nothing.
    // The shadow caster culls at billboardDistance + fadeRange, so pulling that
    // boundary in also shortens the tree shadow pass — the real saving.
    switch (quality)
    {
    case TreeQuality::Low:
        lodDistance = 18.0f;
        billboardDistance = 55.0f;
        fadeRange = 10.0f;
        maxDistance = 260.0f;
        break;
    case TreeQuality::Medium:
        lodDistance = 30.0f;
        billboardDistance = 110.0f;
        fadeRange = 12.0f;
        maxDistance = 300.0f;
        break;
    case TreeQuality::High:
        lodDistance = 45.0f;
        billboardDistance = 180.0f;
        fadeRange = 15.0f;
        maxDistance = 350.0f;
        break;
    }
}

void TreeRenderer::buildDrawList(const Model& model, std::vector<PrimDraw>& out) const
{
    out.clear();
    // Recursive node walk composing world matrices (design §4.4). The produced
    // packs are flat (root nodes with their own TRS), but the walk handles a
    // nested hierarchy generically so any glTF loads correctly.
    struct Frame { int node; glm::mat4 parent; };
    std::vector<Frame> stack;
    for (auto it = model.m_rootNodes.rbegin(); it != model.m_rootNodes.rend(); ++it)
    {
        stack.push_back({*it, glm::mat4(1.0f)});
    }
    while (!stack.empty())
    {
        Frame f = stack.back();
        stack.pop_back();
        if (f.node < 0 || f.node >= static_cast<int>(model.m_nodes.size()))
        {
            continue;
        }
        const ModelNode& node = model.m_nodes[static_cast<size_t>(f.node)];
        glm::mat4 world = f.parent * node.computeLocalMatrix();
        for (int primIdx : node.primitiveIndices)
        {
            if (primIdx < 0 || primIdx >= static_cast<int>(model.m_primitives.size()))
            {
                continue;
            }
            const ModelPrimitive& prim = model.m_primitives[static_cast<size_t>(primIdx)];
            const Material* mat = nullptr;
            if (prim.materialIndex >= 0
                && prim.materialIndex < static_cast<int>(model.m_materials.size()))
            {
                mat = model.m_materials[static_cast<size_t>(prim.materialIndex)].get();
            }
            out.push_back({prim.mesh.get(), world, mat});
        }
        for (int child : node.childIndices)
        {
            stack.push_back({child, world});
        }
    }
}

void TreeRenderer::loadSpecies(const std::vector<TreeSpeciesConfig>& configs,
                               ResourceManager& resources)
{
    namespace fs = std::filesystem;
    m_species.clear();

    for (const TreeSpeciesConfig& cfg : configs)
    {
        TreeSpecies sp;
        sp.lod0 = resources.loadModel(cfg.meshPath);
        if (!sp.lod0)
        {
            Logger::warning("Tree species LOD0 missing, skipped: " + cfg.meshPath);
            continue;
        }
        buildDrawList(*sp.lod0, sp.lod0Prims);

        // Mid tier = the LOD0 path with the "_lod0" stem swapped for "_lod2".
        std::string midPath = cfg.meshPath;
        const std::string tag = "_lod0";
        size_t pos = midPath.rfind(tag);
        if (pos != std::string::npos)
        {
            midPath.replace(pos, tag.size(), "_lod2");
            // The error_code overloads: a filesystem error (permission denied,
            // say) skips the tier instead of throwing out of loadSpecies.
            std::error_code ec;
            if (fs::exists(midPath, ec))
            {
                sp.lodMid = resources.loadModel(midPath);
                if (sp.lodMid)
                {
                    buildDrawList(*sp.lodMid, sp.midPrims);
                }
            }
        }

        // Far impostor (LOD3): the artist's billboard glTF is a small 3-D cloud
        // of leaf cards with the atlas UVs baked in. Draw it as a mesh tier — its
        // baked UVs crop the atlas correctly (a flat card would show the whole
        // 3×3 view-grid at once). Config's billboardTexturePath is that glTF path.
        std::error_code bbEc;
        if (!cfg.billboardTexturePath.empty() && fs::exists(cfg.billboardTexturePath, bbEc))
        {
            sp.billboard = resources.loadModel(cfg.billboardTexturePath);
            if (sp.billboard)
            {
                buildDrawList(*sp.billboard, sp.billboardPrims);
            }
        }

        sp.casterBoundsKnown = extendLocalBounds(sp.lod0Prims, sp.casterBounds, true)
                            && extendLocalBounds(sp.midPrims, sp.casterBounds, false);

        m_species.push_back(std::move(sp));
    }

    m_lod0BySpecies.assign(m_species.size(), {});
    m_midBySpecies.assign(m_species.size(), {});
    m_bbBySpecies.assign(m_species.size(), {});
    m_shadowLod0BySpecies.assign(m_species.size(), {});
    m_shadowMidBySpecies.assign(m_species.size(), {});
    m_shadowLod0Bounds.assign(m_species.size(), {});
    m_shadowMidBounds.assign(m_species.size(), {});
    bindInstanceBuffers();

    Logger::info("Tree renderer: " + std::to_string(m_species.size()) + " species loaded");
}

void TreeRenderer::bindInstanceBuffers()
{
    // Point every species-tier mesh VAO at the shared instance (mat4 @6-9,
    // binding 1) + crossfade-alpha (float @12, binding 3) streams. Re-run after
    // a grow reallocated a buffer. Repeated setup on a shared/duplicate mesh is
    // idempotent.
    auto setup = [this](const std::vector<PrimDraw>& prims)
    {
        for (const PrimDraw& p : prims)
        {
            if (!p.mesh)
            {
                continue;
            }
            p.mesh->setupInstanceAttributes(m_meshInstanceVbo);  // binding 1, loc 6-9
            GLuint vao = p.mesh->getVao();
            glVertexArrayVertexBuffer(vao, 3, m_meshAlphaVbo, 0, sizeof(float));
            glVertexArrayBindingDivisor(vao, 3, 1);
            glEnableVertexArrayAttrib(vao, 12);
            reclaimInstanceStreams(vao);
        }
    };
    for (const TreeSpecies& sp : m_species)
    {
        setup(sp.lod0Prims);
        setup(sp.midPrims);
        setup(sp.billboardPrims);
    }
}

void TreeRenderer::reclaimInstanceStreams(GLuint vao) const
{
    glVertexArrayVertexBuffer(vao, 1, m_meshInstanceVbo, 0, sizeof(glm::mat4));
    glVertexArrayAttribFormat(vao, 12, 1, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao, 12, 3);
}

void TreeRenderer::ensureInstanceCapacity(int count)
{
    if (count <= m_meshInstanceCapacity)
    {
        return;
    }
    m_meshInstanceCapacity = count + count / 4 + 64;
    ++m_ringGrows;
    glDeleteBuffers(1, &m_meshInstanceVbo);
    glDeleteBuffers(1, &m_meshAlphaVbo);
    glCreateBuffers(1, &m_meshInstanceVbo);
    glCreateBuffers(1, &m_meshAlphaVbo);
    glNamedBufferStorage(m_meshInstanceVbo,
                         m_meshInstanceCapacity * static_cast<GLsizeiptr>(sizeof(glm::mat4)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);
    glNamedBufferStorage(m_meshAlphaVbo,
                         m_meshInstanceCapacity * static_cast<GLsizeiptr>(sizeof(float)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);
    bindInstanceBuffers();  // re-point every VAO at the new buffers
    m_meshInstanceCursor = 0;
}

int TreeRenderer::claimInstanceRange(int& cursor, int count, int capacity, bool& wrapped)
{
    wrapped = cursor + count > capacity;
    if (wrapped)
    {
        cursor = 0;
    }
    const int first = cursor;
    cursor += count;
    return first;
}

GLuint TreeRenderer::uploadTierInstances(const std::vector<Bucketed>& bucket)
{
    const int count = static_cast<int>(bucket.size());
    ensureInstanceCapacity(count);

    m_matScratch.resize(bucket.size());
    m_alphaScratch.resize(bucket.size());
    for (size_t i = 0; i < bucket.size(); ++i)
    {
        m_matScratch[i] = bucket[i].model;
        m_alphaScratch[i] = bucket[i].alpha;
    }

    bool wrapped = false;
    const int first = claimInstanceRange(m_meshInstanceCursor, count,
                                         m_meshInstanceCapacity, wrapped);
    ++m_ringUploads;
    if (wrapped)
    {
        ++m_ringWraps;
        // Back at the start, where an earlier draw may still be reading:
        // declare the old contents dead so the driver hands out fresh
        // storage instead of waiting for that draw.
        glInvalidateBufferData(m_meshInstanceVbo);
        glInvalidateBufferData(m_meshAlphaVbo);
    }
    glNamedBufferSubData(m_meshInstanceVbo,
                         first * static_cast<GLintptr>(sizeof(glm::mat4)),
                         count * static_cast<GLsizeiptr>(sizeof(glm::mat4)), m_matScratch.data());
    glNamedBufferSubData(m_meshAlphaVbo,
                         first * static_cast<GLintptr>(sizeof(float)),
                         count * static_cast<GLsizeiptr>(sizeof(float)), m_alphaScratch.data());
    return static_cast<GLuint>(first);
}

void TreeRenderer::setLightingUniforms(Shader& shader, CascadedShadowMap* csm,
                                       const DirectionalLight* dirLight)
{
    // §4.6 — the sun + CSM block every shadow-receiving renderer shares.
    // Shadows need a sun to cast them.
    setDirectionalLightUniforms(shader, dirLight);
    setCascadeShadowUniforms(shader, dirLight != nullptr ? csm : nullptr);
}

void TreeRenderer::drawMeshTier(const std::vector<PrimDraw>& prims,
                                const std::vector<Bucketed>& bucket,
                                bool forceAlphaTest,
                                float forceCutoff)
{
    if (prims.empty() || bucket.empty())
    {
        return;
    }
    int count = static_cast<int>(bucket.size());
    const GLuint baseInstance = uploadTierInstances(bucket);

    for (const PrimDraw& prim : prims)
    {
        if (!prim.mesh)
        {
            continue;
        }
        m_meshShader.setMat4("u_nodeMatrix", prim.nodeMatrix);

        bool hasTex = false;
        glm::vec3 albedo(0.30f, 0.40f, 0.20f);
        bool doubleSided = false;
        bool useAlphaTest = false;
        float cutoff = 0.5f;
        if (prim.material)
        {
            if (prim.material->hasDiffuseTexture())
            {
                glBindTextureUnit(0, prim.material->getDiffuseTexture()->getId());
                hasTex = true;
            }
            albedo = (prim.material->getType() == MaterialType::PBR)
                         ? prim.material->getAlbedo()
                         : prim.material->getDiffuseColor();
            doubleSided = prim.material->isDoubleSided();
            // Leaf/foliage atlases are tagged MASK on some species (fir) but BLEND on
            // others (maple, pine) — both are cutout foliage, not translucent glass.
            // Treat ANY non-OPAQUE material as a two-sided alpha-cutout leaf so it gets
            // the clean silhouette + two-sided abs() lighting (the u_useAlphaTest path).
            // A BLEND cluster left on the signed bark path renders near-black once
            // normal-mapped (T8). Bark is OPAQUE → stays on the signed one-sided path.
            AlphaMode am = prim.material->getAlphaMode();
            useAlphaTest = (am != AlphaMode::OPAQUE);
            // BLEND carries no authored glTF cutoff; use the tuned value the far
            // impostor's leaf atlas already uses. MASK provides its own.
            cutoff = (am == AlphaMode::MASK) ? prim.material->getAlphaCutoff() : 0.4f;
        }
        // The far impostor's atlas is BLEND; without depth sorting that haloes,
        // so cut it out at a fixed threshold instead (order-independent).
        if (forceAlphaTest && hasTex)
        {
            useAlphaTest = true;
            cutoff = forceCutoff;
        }
        m_meshShader.setBool("u_hasTexture", hasTex);
        m_meshShader.setVec3("u_albedo", albedo);
        m_meshShader.setBool("u_useAlphaTest", useAlphaTest);
        m_meshShader.setFloat("u_alphaCutoff", cutoff);

        // Normal map (unit 1, T8): per-pixel relief on leaf/bark cards so light
        // plays across the canopy. Bind a fallback sampler2D when absent so unit 1
        // is never left unbound (Mesa-safe, mirrors the CSM fallback on unit 3).
        bool hasNormalMap = prim.material && prim.material->hasNormalMap()
                            && prim.material->getNormalMap();
        glBindTextureUnit(1, hasNormalMap ? prim.material->getNormalMap()->getId()
                                          : sharedSamplerFallback().getSampler2D());
        m_meshShader.setInt("u_normalMap", 1);
        m_meshShader.setBool("u_hasNormalMap", hasNormalMap);

        if (doubleSided)
        {
            glDisable(GL_CULL_FACE);
        }
        else
        {
            glEnable(GL_CULL_FACE);
        }

        reclaimInstanceStreams(prim.mesh->getVao());
        glBindVertexArray(prim.mesh->getVao());
        glDrawElementsInstancedBaseInstance(GL_TRIANGLES,
                                            static_cast<GLsizei>(prim.mesh->getIndexCount()),
                                            GL_UNSIGNED_INT, nullptr, count, baseInstance);
    }
}

void TreeRenderer::render(const std::vector<const FoliageChunk*>& chunks,
                          const Camera& camera,
                          const glm::mat4& viewProjection,
                          float time,
                          CascadedShadowMap* csm,
                          const DirectionalLight* dirLight,
                          const glm::vec4& clipPlane)
{
    if (!m_initialized || m_species.empty() || chunks.empty())
    {
        return;
    }

    const glm::vec3 camPos = camera.getPosition();

    for (auto& v : m_lod0BySpecies) { v.clear(); }
    for (auto& v : m_midBySpecies) { v.clear(); }
    for (auto& v : m_bbBySpecies) { v.clear(); }

    // --- Bucket every visible tree into a tier (with crossfade alpha) -------
    for (const FoliageChunk* chunk : chunks)
    {
        for (const TreeInstance& tree : chunk->getTrees())
        {
            if (tree.speciesIndex >= m_species.size())
            {
                continue;
            }
            const float dist = glm::distance(camPos, tree.position);
            if (dist > maxDistance)
            {
                continue;
            }
            const uint32_t si = tree.speciesIndex;
            const TreeSpecies& sp = m_species[si];

            glm::mat4 model = glm::translate(glm::mat4(1.0f), tree.position);
            model = glm::rotate(model, tree.rotation, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, glm::vec3(tree.scale));

            const bool hasMid = !sp.midPrims.empty();
            const bool hasBB = !sp.billboardPrims.empty();

            auto pushLod0 = [&](float a) { m_lod0BySpecies[si].push_back({model, a}); };
            auto pushMid = [&](float a) { m_midBySpecies[si].push_back({model, a}); };
            auto pushBB = [&](float a) { m_bbBySpecies[si].push_back({model, a}); };

            // Effective near→far switch: mid collapses to LOD0-then-billboard,
            // billboard-less species hold their last mesh tier to maxDistance.
            const float nearSwitch = lodDistance;
            const float farSwitch = hasMid ? billboardDistance : lodDistance;

            // v_alpha is the SIGNED screen-door dissolve (tree_mesh.frag §T9):
            // +1 solid; OUTGOING tier +(1-t) keeps dither<v; INCOMING tier -(1-t)
            // keeps dither>=|v|. The two form a complementary dither partition —
            // exactly one draws per pixel, so the crossfade has no holes/double-draw.
            if (dist < nearSwitch)
            {
                pushLod0(1.0f);
            }
            else if (hasMid && dist < nearSwitch + fadeRange)
            {
                const float t = (dist - nearSwitch) / fadeRange;
                pushLod0(1.0f - t);   // outgoing
                pushMid(t - 1.0f);    // incoming = -(1-t)
            }
            else if (dist < farSwitch)
            {
                // Steady mid band (only reached when hasMid).
                pushMid(1.0f);
            }
            else if (hasBB && dist < farSwitch + fadeRange)
            {
                // Crossfade the last mesh tier (mid if present, else LOD0) → billboard.
                const float t = (dist - farSwitch) / fadeRange;
                if (hasMid) { pushMid(1.0f - t); }   // outgoing
                else { pushLod0(1.0f - t); }
                pushBB(t - 1.0f);                     // incoming = -(1-t)
            }
            else if (hasBB)
            {
                pushBB(1.0f);
            }
            else if (hasMid)
            {
                pushMid(1.0f);   // no billboard → mid holds to maxDistance
            }
            else
            {
                pushLod0(1.0f);  // no mid, no billboard → LOD0 holds to maxDistance
            }
        }
    }

    // --- Mesh tiers (LOD0 + mid), per species, per material ----------------
    m_meshShader.use();
    m_meshShader.setMat4("u_viewProjection", viewProjection);
    m_meshShader.setMat4("u_view", camera.getViewMatrix());
    m_meshShader.setVec3("u_cameraPos", camPos);
    m_meshShader.setFloat("u_time", time);
    m_meshShader.setVec3("u_windDirection", glm::normalize(windDirection));
    m_meshShader.setFloat("u_windAmplitude", windAmplitude);
    m_meshShader.setFloat("u_windFrequency", windFrequency);
    m_meshShader.setVec4("u_clipPlane", clipPlane);
    m_meshShader.setInt("u_texture", 0);
    m_meshShader.setBool("u_msaaActive", msaaActive);
    setLightingUniforms(m_meshShader, csm, dirLight);

    {
        // T9: no blend — the crossfade is a screen-door dissolve (opaque fragments,
        // proper depth), so tiers z-sort correctly and there's no sorting/halo. Cull
        // is toggled per-material inside drawMeshTier (two-sided leaves disable it).
        ScopedCullFace cullGuard{true};
        // T10: alpha-to-coverage anti-aliases the leaf-cutout edges — but only works
        // against a multisample target, so enable it only in MSAA_4X. Bark writes
        // fragColor.a = 1.0 → full coverage → unaffected.
        if (msaaActive) { glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE); }
        for (size_t si = 0; si < m_species.size(); ++si)
        {
            drawMeshTier(m_species[si].lod0Prims, m_lod0BySpecies[si]);
            drawMeshTier(m_species[si].midPrims, m_midBySpecies[si]);
            drawMeshTier(m_species[si].billboardPrims, m_bbBySpecies[si], true, 0.4f);
        }
        if (msaaActive) { glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); }
    }
}

void TreeRenderer::drawShadowTier(const std::vector<PrimDraw>& prims,
                                  const std::vector<Bucketed>& bucket)
{
    if (prims.empty() || bucket.empty())
    {
        return;
    }
    int count = static_cast<int>(bucket.size());
    // T9: upload the model matrices AND the signed crossfade-dissolve alpha (@12)
    // so the depth pass dissolves in lockstep with the visible canopy (tree_shadow.*).
    const GLuint baseInstance = uploadTierInstances(bucket);

    for (const PrimDraw& prim : prims)
    {
        if (!prim.mesh)
        {
            continue;
        }
        m_shadowShader.setMat4("u_nodeMatrix", prim.nodeMatrix);

        bool hasTex = false;
        glm::vec3 albedo(0.30f, 0.40f, 0.20f);
        bool doubleSided = false;
        bool useAlphaTest = false;
        float cutoff = 0.5f;
        if (prim.material)
        {
            if (prim.material->hasDiffuseTexture())
            {
                glBindTextureUnit(0, prim.material->getDiffuseTexture()->getId());
                hasTex = true;
            }
            albedo = (prim.material->getType() == MaterialType::PBR)
                         ? prim.material->getAlbedo()
                         : prim.material->getDiffuseColor();
            doubleSided = prim.material->isDoubleSided();
            // Same leaf discriminator as drawMeshTier: BLEND clusters (maple/pine)
            // must cut out too, or they cast solid-block shadows instead of leaf-shaped.
            AlphaMode am = prim.material->getAlphaMode();
            useAlphaTest = (am != AlphaMode::OPAQUE);
            cutoff = (am == AlphaMode::MASK) ? prim.material->getAlphaCutoff() : 0.4f;
        }
        m_shadowShader.setBool("u_hasTexture", hasTex);
        m_shadowShader.setVec3("u_albedoFactor", albedo);
        m_shadowShader.setBool("u_useAlphaTest", useAlphaTest);
        m_shadowShader.setFloat("u_alphaCutoff", cutoff);

        // Two-sided leaves must not cull or half the canopy shadow drops out.
        if (doubleSided)
        {
            glDisable(GL_CULL_FACE);
        }
        else
        {
            glEnable(GL_CULL_FACE);
        }

        reclaimInstanceStreams(prim.mesh->getVao());
        glBindVertexArray(prim.mesh->getVao());
        glDrawElementsInstancedBaseInstance(GL_TRIANGLES,
                                            static_cast<GLsizei>(prim.mesh->getIndexCount()),
                                            GL_UNSIGNED_INT, nullptr, count, baseInstance);
    }
}

void TreeRenderer::prepareShadowCasters(const std::vector<const FoliageChunk*>& chunks,
                                        const Camera& camera)
{
    for (auto& v : m_shadowLod0BySpecies) { v.clear(); }
    for (auto& v : m_shadowMidBySpecies) { v.clear(); }
    for (auto& v : m_shadowLod0Bounds) { v.clear(); }
    for (auto& v : m_shadowMidBounds) { v.clear(); }

    if (!m_initialized || m_species.empty() || chunks.empty() || m_shadowShader.getId() == 0)
    {
        return;
    }

    const glm::vec3 camPos = camera.getPosition();
    // tree_shadow.vert sways a vertex by at most windAmplitude·0.05 per metre
    // above the tree's base.
    const float swayPerMetre = std::abs(windAmplitude) * 0.05f;
    // Bounds that pass every cascade test, for a species whose extent is unknown.
    constexpr float kUnboundedReach = 1.0e30f;

    // Bucket casters into the SAME mesh tier the viewer sees, with the SAME signed
    // screen-door dissolve as the visible pass (T9) so the ground shadow tracks the
    // canopy through both tier transitions instead of snapping:
    //   • LOD0↔mid band (lodDistance): two-caster crossfade (LOD0 +(1-t), mid -(1-t)).
    //   • far boundary (billboardDistance): the active near-tier caster fades to
    //     nothing over [billboardDistance, billboardDistance+fadeRange] — the impostor
    //     never casts (D4), so this is a single-caster fade-out, not a crossfade.
    // A no-mid species casts LOD0 across the whole range (skips the near crossfade).
    const float shadowCull = billboardDistance + fadeRange;
    for (const FoliageChunk* chunk : chunks)
    {
        for (const TreeInstance& tree : chunk->getTrees())
        {
            if (tree.speciesIndex >= m_species.size())
            {
                continue;
            }
            const float dist = glm::distance(camPos, tree.position);
            if (dist > shadowCull)
            {
                continue;
            }
            const uint32_t si = tree.speciesIndex;
            const TreeSpecies& sp = m_species[si];

            glm::mat4 model = glm::translate(glm::mat4(1.0f), tree.position);
            model = glm::rotate(model, tree.rotation, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, glm::vec3(tree.scale));

            // World box around the scaled local extent's bounding sphere, which
            // any rotation about Y keeps inside, widened by the wind sway.
            AABB world{glm::vec3(-kUnboundedReach), glm::vec3(kUnboundedReach)};
            if (sp.casterBoundsKnown)
            {
                const glm::vec3 centre(model * glm::vec4(sp.casterBounds.getCenter(), 1.0f));
                const glm::vec3 half = (sp.casterBounds.max - sp.casterBounds.min) * 0.5f;
                const float reach = std::abs(tree.scale)
                    * (glm::length(half)
                       + swayPerMetre * std::max(sp.casterBounds.max.y, 0.0f));
                world = AABB{centre - glm::vec3(reach), centre + glm::vec3(reach)};
            }

            const bool hasMid = !sp.midPrims.empty();
            auto pushSL = [&](float a)
            {
                m_shadowLod0BySpecies[si].push_back({model, a});
                m_shadowLod0Bounds[si].push_back(world);
            };
            auto pushSM = [&](float a)
            {
                m_shadowMidBySpecies[si].push_back({model, a});
                m_shadowMidBounds[si].push_back(world);
            };

            if (dist < lodDistance)
            {
                pushSL(1.0f);
            }
            else if (hasMid && dist < lodDistance + fadeRange)
            {
                const float t = (dist - lodDistance) / fadeRange;
                pushSL(1.0f - t);   // outgoing LOD0
                pushSM(t - 1.0f);   // incoming mid = -(1-t)
            }
            else if (dist < billboardDistance)
            {
                if (hasMid) { pushSM(1.0f); } else { pushSL(1.0f); }
            }
            else
            {
                // Far fade-out to nothing (dist in [billboardDistance, shadowCull]).
                const float t = (dist - billboardDistance) / fadeRange;
                if (hasMid) { pushSM(1.0f - t); } else { pushSL(1.0f - t); }
            }
        }
    }
}

void TreeRenderer::cullShadowTier(const glm::mat4& lightSpaceMatrix,
                                  const std::vector<Bucketed>& bucket,
                                  const std::vector<AABB>& bounds)
{
    m_shadowCascadeScratch.clear();
    for (size_t i = 0; i < bucket.size(); ++i)
    {
        if (CascadedShadowMap::boundsOverlapCascadeXY(lightSpaceMatrix, bounds[i]))
        {
            m_shadowCascadeScratch.push_back(bucket[i]);
        }
    }
}

void TreeRenderer::renderShadow(const glm::mat4& lightSpaceMatrix,
                                float time,
                                const glm::vec3& lightRadiance,
                                const glm::vec3& lightDir)
{
    if (!m_initialized || m_shadowShader.getId() == 0)
    {
        return;
    }
    bool anyCaster = false;
    for (size_t si = 0; si < m_species.size() && !anyCaster; ++si)
    {
        anyCaster = !m_shadowLod0BySpecies[si].empty() || !m_shadowMidBySpecies[si].empty();
    }
    if (!anyCaster)
    {
        return;
    }

    m_shadowShader.use();
    m_shadowShader.setMat4("u_lightSpaceMatrix", lightSpaceMatrix);
    m_shadowShader.setFloat("u_time", time);
    m_shadowShader.setVec3("u_windDirection", glm::normalize(windDirection));
    m_shadowShader.setFloat("u_windAmplitude", windAmplitude);
    m_shadowShader.setFloat("u_windFrequency", windFrequency);
    m_shadowShader.setVec3("u_lightRadiance", lightRadiance);
    m_shadowShader.setVec3("u_lightDir", lightDir);
    m_shadowShader.setInt("u_texture", 0);

    // Per-material cull toggling inside; RAII restores the shadow pass's prior
    // cull state so the caller (renderer shadow pass) stays composable.
    // Each tier's cascade subset gets its own instance-buffer range, drawn at
    // once, so a ring-buffer wrap never discards a range still to be drawn.
    ScopedCullFace cullGuard{true};
    for (size_t si = 0; si < m_species.size(); ++si)
    {
        cullShadowTier(lightSpaceMatrix, m_shadowLod0BySpecies[si], m_shadowLod0Bounds[si]);
        drawShadowTier(m_species[si].lod0Prims, m_shadowCascadeScratch);
        cullShadowTier(lightSpaceMatrix, m_shadowMidBySpecies[si], m_shadowMidBounds[si]);
        drawShadowTier(m_species[si].midPrims, m_shadowCascadeScratch);
    }
}

} // namespace Vestige
