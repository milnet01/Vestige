// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain.cpp
/// @brief Heightmap-based terrain with CDLOD quadtree LOD system.

#include "environment/terrain.h"
#include "profiler/run_inputs.h"
#include "environment/terrain_material_blend.h"
#include "core/logger.h"
#include "utils/atomic_write.h"
#include "utils/stream_read.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string_view>

namespace Vestige
{

Terrain::Terrain() = default;

Terrain::~Terrain()
{
    shutdown();
}

bool Terrain::initialize(const TerrainConfig& config)
{
    if (m_initialized)
    {
        shutdown();
    }

    m_config = config;
    ++m_heightRevision;  // A new (or resized) heightmap.

    // Validate dimensions (should be power-of-two + 1)
    if (m_config.width < 3 || m_config.depth < 3)
    {
        Logger::error("Terrain: width and depth must be >= 3");
        return false;
    }

    // Grid resolution must be odd so boundary vertices (index 0 and index res-1)
    // are both even-indexed "anchor" vertices in the CDLOD morph scheme.
    // Even resolution causes seams: the right/top boundary vertex becomes an odd
    // "morph target" in one node but an even "anchor" in the adjacent node.
    if (m_config.gridResolution % 2 == 0)
    {
        Logger::warning("Terrain: gridResolution must be odd for seamless LOD morphing, "
                     "adjusting " + std::to_string(m_config.gridResolution)
                     + " -> " + std::to_string(m_config.gridResolution + 1));
        m_config.gridResolution += 1;
    }

    int totalTexels = m_config.width * m_config.depth;

    // Initialize flat heightmap (all zeros)
    m_heightData.resize(static_cast<size_t>(totalTexels), 0.0f);

    // Initialize normals (all pointing up)
    m_normalData.resize(static_cast<size_t>(totalTexels), glm::vec3(0.0f, 1.0f, 0.0f));

    // Initialize splatmap (layer 0 = 100%, rest = 0%)
    m_splatData.resize(static_cast<size_t>(totalTexels), glm::vec4(1.0f, 0.0f, 0.0f, 0.0f));
    ++m_splatRevision;

    // Create GPU textures
    createGpuTextures();

    // Compute LOD ranges (geometric progression)
    m_lodRanges.resize(static_cast<size_t>(m_config.maxLodLevels));
    for (int i = 0; i < m_config.maxLodLevels; ++i)
    {
        m_lodRanges[static_cast<size_t>(i)] =
            m_config.baseLodDistance * std::pow(2.0f, static_cast<float>(i));
    }

    // Build the CDLOD quadtree
    buildQuadtree();

    m_initialized = true;
    Logger::info("Terrain initialized: " + std::to_string(m_config.width) + "x"
                 + std::to_string(m_config.depth) + " ("
                 + std::to_string(getWorldWidth()) + "m x "
                 + std::to_string(getWorldDepth()) + "m)");
    return true;
}

void Terrain::shutdown()
{
    if (m_heightmapTex)
    {
        glDeleteTextures(1, &m_heightmapTex);
        m_heightmapTex = 0;
    }
    if (m_normalMapTex)
    {
        glDeleteTextures(1, &m_normalMapTex);
        m_normalMapTex = 0;
    }
    if (m_splatmapTex)
    {
        glDeleteTextures(1, &m_splatmapTex);
        m_splatmapTex = 0;
    }

    m_heightData.clear();
    m_normalData.clear();
    m_splatData.clear();
    m_nodes.clear();
    m_lodRanges.clear();
    m_rootNode = -1;
    m_initialized = false;
}

// ---------------------------------------------------------------------------
// Height queries
// ---------------------------------------------------------------------------

float Terrain::getHeight(float worldX, float worldZ) const
{
    float tx = 0.0f;
    float tz = 0.0f;
    worldToTexel(worldX, worldZ, tx, tz);

    int ix = static_cast<int>(std::floor(tx));
    int iz = static_cast<int>(std::floor(tz));
    float fx = tx - static_cast<float>(ix);
    float fz = tz - static_cast<float>(iz);

    ix = std::clamp(ix, 0, m_config.width - 2);
    iz = std::clamp(iz, 0, m_config.depth - 2);

    int w = m_config.width;
    float h00 = m_heightData[static_cast<size_t>(iz * w + ix)];
    float h10 = m_heightData[static_cast<size_t>(iz * w + ix + 1)];
    float h01 = m_heightData[static_cast<size_t>((iz + 1) * w + ix)];
    float h11 = m_heightData[static_cast<size_t>((iz + 1) * w + ix + 1)];

    float h0 = h00 * (1.0f - fx) + h10 * fx;
    float h1 = h01 * (1.0f - fx) + h11 * fx;
    float h = h0 * (1.0f - fz) + h1 * fz;

    return h * m_config.heightScale;
}

glm::vec3 Terrain::getNormal(float worldX, float worldZ) const
{
    float tx = 0.0f;
    float tz = 0.0f;
    worldToTexel(worldX, worldZ, tx, tz);

    int ix = static_cast<int>(std::floor(tx));
    int iz = static_cast<int>(std::floor(tz));
    float fx = tx - static_cast<float>(ix);
    float fz = tz - static_cast<float>(iz);

    ix = std::clamp(ix, 0, m_config.width - 2);
    iz = std::clamp(iz, 0, m_config.depth - 2);

    int w = m_config.width;
    const auto& n00 = m_normalData[static_cast<size_t>(iz * w + ix)];
    const auto& n10 = m_normalData[static_cast<size_t>(iz * w + ix + 1)];
    const auto& n01 = m_normalData[static_cast<size_t>((iz + 1) * w + ix)];
    const auto& n11 = m_normalData[static_cast<size_t>((iz + 1) * w + ix + 1)];

    glm::vec3 n0 = n00 * (1.0f - fx) + n10 * fx;
    glm::vec3 n1 = n01 * (1.0f - fx) + n11 * fx;
    return glm::normalize(n0 * (1.0f - fz) + n1 * fz);
}

float Terrain::getRawHeight(int x, int z) const
{
    if (m_heightData.empty() || m_config.width <= 0 || m_config.depth <= 0)
    {
        return 0.0f;
    }
    // Clamp-to-edge: a read past the grid repeats the edge texel, so border
    // normals and the smooth brush see flat ground there, not a drop to 0.
    x = std::clamp(x, 0, m_config.width - 1);
    z = std::clamp(z, 0, m_config.depth - 1);
    return m_heightData[static_cast<size_t>(z * m_config.width + x)];
}

void Terrain::setRawHeight(int x, int z, float height)
{
    if (x < 0 || x >= m_config.width || z < 0 || z >= m_config.depth)
    {
        return;
    }
    m_heightData[static_cast<size_t>(z * m_config.width + x)] = height;
}

// ---------------------------------------------------------------------------
// CDLOD Quadtree
// ---------------------------------------------------------------------------

void Terrain::buildQuadtree()
{
    m_nodes.clear();

    // The root node covers the entire terrain
    float halfW = getWorldWidth() * 0.5f;
    float halfD = getWorldDepth() * 0.5f;
    float halfSize = std::max(halfW, halfD);

    float cx = m_config.origin.x + halfW;
    float cz = m_config.origin.z + halfD;

    int maxLod = m_config.maxLodLevels - 1;
    m_rootNode = buildNode(cx, cz, halfSize, maxLod);
}

int Terrain::buildNode(float cx, float cz, float halfSize, int lodLevel)
{
    // Determine min/max height in this node's region
    float worldMinX = cx - halfSize;
    float worldMaxX = cx + halfSize;
    float worldMinZ = cz - halfSize;
    float worldMaxZ = cz + halfSize;

    // Convert to texel range
    float txMin = 0.0f;
    float tzMin = 0.0f;
    float txMax = 0.0f;
    float tzMax = 0.0f;
    worldToTexel(worldMinX, worldMinZ, txMin, tzMin);
    worldToTexel(worldMaxX, worldMaxZ, txMax, tzMax);

    int ixMin = std::clamp(static_cast<int>(std::floor(txMin)), 0, m_config.width - 1);
    int izMin = std::clamp(static_cast<int>(std::floor(tzMin)), 0, m_config.depth - 1);
    int ixMax = std::clamp(static_cast<int>(std::ceil(txMax)), 0, m_config.width - 1);
    int izMax = std::clamp(static_cast<int>(std::ceil(tzMax)), 0, m_config.depth - 1);

    float minH = std::numeric_limits<float>::max();
    float maxH = std::numeric_limits<float>::lowest();
    int w = m_config.width;

    for (int z = izMin; z <= izMax; ++z)
    {
        for (int x = ixMin; x <= ixMax; ++x)
        {
            float h = m_heightData[static_cast<size_t>(z * w + x)];
            minH = std::min(minH, h);
            maxH = std::max(maxH, h);
        }
    }

    // Scale to world units
    minH *= m_config.heightScale;
    maxH *= m_config.heightScale;

    CDLODNode node;
    node.center = glm::vec2(cx, cz);
    node.size = halfSize;
    node.minHeight = minH;
    node.maxHeight = maxH;
    node.lodLevel = lodLevel;

    int nodeIdx = static_cast<int>(m_nodes.size());
    m_nodes.push_back(node);

    // Recurse into children if not at finest level
    if (lodLevel > 0)
    {
        float childHalf = halfSize * 0.5f;
        // Only create children if the node is large enough to benefit from subdivision
        // (at least a few texels across)
        float texelsAcross = (halfSize * 2.0f) / m_config.spacingX;
        if (texelsAcross > static_cast<float>(m_config.gridResolution))
        {
            m_nodes[static_cast<size_t>(nodeIdx)].children[0] =
                buildNode(cx - childHalf, cz - childHalf, childHalf, lodLevel - 1);
            m_nodes[static_cast<size_t>(nodeIdx)].children[1] =
                buildNode(cx + childHalf, cz - childHalf, childHalf, lodLevel - 1);
            m_nodes[static_cast<size_t>(nodeIdx)].children[2] =
                buildNode(cx - childHalf, cz + childHalf, childHalf, lodLevel - 1);
            m_nodes[static_cast<size_t>(nodeIdx)].children[3] =
                buildNode(cx + childHalf, cz + childHalf, childHalf, lodLevel - 1);
        }
    }

    return nodeIdx;
}

void Terrain::selectNodes(const Camera& camera, float aspectRatio,
                          std::vector<TerrainDrawNode>& outNodes,
                          float lodRangeScale) const
{
    if (m_rootNode < 0 || m_nodes.empty())
    {
        return;
    }

    glm::mat4 cullingVP = camera.getCullingProjectionMatrix(aspectRatio)
                        * camera.getViewMatrix();
    FrustumPlanes frustum = extractFrustumPlanes(cullingVP);

    selectNode(m_rootNode, camera.getPosition(), frustum, outNodes, lodRangeScale);
}

void Terrain::selectNode(int nodeIdx, const glm::vec3& cameraPos,
                         const FrustumPlanes& frustum,
                         std::vector<TerrainDrawNode>& outNodes,
                         float lodRangeScale) const
{
    const CDLODNode& node = m_nodes[static_cast<size_t>(nodeIdx)];

    // Build AABB for frustum culling
    AABB nodeBox;
    nodeBox.min = glm::vec3(node.center.x - node.size,
                            node.minHeight,
                            node.center.y - node.size);
    nodeBox.max = glm::vec3(node.center.x + node.size,
                            node.maxHeight,
                            node.center.y + node.size);

    // Frustum cull
    if (!isAabbInFrustum(nodeBox, frustum))
    {
        return;
    }

    // Distance from camera to closest point on node (not center) for better LOD selection
    float closestX = std::clamp(cameraPos.x, node.center.x - node.size,
                                              node.center.x + node.size);
    float closestZ = std::clamp(cameraPos.z, node.center.y - node.size,
                                              node.center.y + node.size);
    float dist = glm::length(glm::vec2(cameraPos.x - closestX, cameraPos.z - closestZ));

    // Check if this node's LOD range covers the distance
    int lod = node.lodLevel;
    float lodRange = m_lodRanges[static_cast<size_t>(lod)] * lodRangeScale;

    // If this node has children and the camera is close enough to warrant finer detail
    bool hasChildren = (node.children[0] >= 0);
    // CDLOD: a node with children is drawn only when the camera is FARTHER
    // than the range of the level below it, so its draw interval is
    // [range[lod-1], range[lod]) — which is exactly the band the morph factor
    // is computed over (see prevRange below, and terrain.vert.glsl:52).
    // Testing against this node's OWN range put every subdivided node past the
    // band's far edge, pinning morphFactor at 1.0: coarse nodes rendered at
    // half their configured resolution and every LOD join had a T-junction.
    // hasChildren implies lod > 0 (buildNode only subdivides when lodLevel > 0).
    const float childRange = (lod > 0)
        ? m_lodRanges[static_cast<size_t>(lod - 1)] * lodRangeScale
        : 0.0f;
    if (hasChildren && dist < childRange)
    {
        // Recurse into children for finer detail
        for (int i = 0; i < 4; ++i)
        {
            if (node.children[i] >= 0)
            {
                selectNode(node.children[i], cameraPos, frustum, outNodes, lodRangeScale);
            }
        }
        return;
    }

    // Select this node for rendering
    TerrainDrawNode drawNode;
    drawNode.worldOffset = glm::vec2(node.center.x - node.size,
                                     node.center.y - node.size);
    drawNode.scale = node.size * 2.0f;
    drawNode.lodLevel = lod;

    // Compute morph factor based on distance within this LOD's range
    // Morph ramps from 0 to 1 as the node approaches the far edge of its LOD range.
    // This smoothly blends fine vertices toward coarse positions, preventing cracks.
    float prevRange = (lod > 0) ? m_lodRanges[static_cast<size_t>(lod - 1)] * lodRangeScale : 0.0f;
    float distFromCenter = glm::length(glm::vec2(cameraPos.x, cameraPos.z) - node.center);
    float rangeSpan = lodRange - prevRange;
    if (rangeSpan > 0.0f)
    {
        float t = (distFromCenter - prevRange) / rangeSpan;
        // Morph activates in the upper half of the range
        drawNode.morphFactor = std::clamp(t * 2.0f - 1.0f, 0.0f, 1.0f);
    }
    else
    {
        drawNode.morphFactor = 0.0f;
    }

    outNodes.push_back(drawNode);
}

// ---------------------------------------------------------------------------
// GPU Textures
// ---------------------------------------------------------------------------

void Terrain::createGpuTextures()
{
    int w = m_config.width;
    int d = m_config.depth;

    // Heightmap: R32F (DSA)
    glCreateTextures(GL_TEXTURE_2D, 1, &m_heightmapTex);
    glTextureStorage2D(m_heightmapTex, 1, GL_R32F, w, d);
    glTextureSubImage2D(m_heightmapTex, 0, 0, 0, w, d,
                        GL_RED, GL_FLOAT, m_heightData.data());
    glTextureParameteri(m_heightmapTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_heightmapTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_heightmapTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_heightmapTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Normal map: RGB16 (encoded as n * 0.5 + 0.5). 8-bit gave only ~6 codes
    // across a gentle slope's near-vertical normal → banded ("contour") shading
    // on flat terrain; 16-bit removes it. Round (+0.5) rather than truncate.
    std::vector<uint16_t> normalWords(static_cast<size_t>(w * d * 3));
    for (size_t i = 0; i < m_normalData.size(); ++i)
    {
        const auto& n = m_normalData[i];
        normalWords[i * 3 + 0] = static_cast<uint16_t>((n.x * 0.5f + 0.5f) * 65535.0f + 0.5f);
        normalWords[i * 3 + 1] = static_cast<uint16_t>((n.y * 0.5f + 0.5f) * 65535.0f + 0.5f);
        normalWords[i * 3 + 2] = static_cast<uint16_t>((n.z * 0.5f + 0.5f) * 65535.0f + 0.5f);
    }

    glCreateTextures(GL_TEXTURE_2D, 1, &m_normalMapTex);
    glTextureStorage2D(m_normalMapTex, 1, GL_RGB16, w, d);
    // RGB rows are 3 components wide, so at odd widths the row length is not a
    // multiple of the default 4-byte unpack alignment — GL then misreads each
    // row start and shears the normals into diagonal bands. Upload tightly
    // packed (alignment 1), then restore the default.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(m_normalMapTex, 0, 0, 0, w, d,
                        GL_RGB, GL_UNSIGNED_SHORT, normalWords.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTextureParameteri(m_normalMapTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_normalMapTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_normalMapTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_normalMapTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Splatmap: RGBA8
    std::vector<uint8_t> splatBytes(static_cast<size_t>(w * d * 4));
    for (size_t i = 0; i < m_splatData.size(); ++i)
    {
        const auto& s = m_splatData[i];
        splatBytes[i * 4 + 0] = static_cast<uint8_t>(s.r * 255.0f);
        splatBytes[i * 4 + 1] = static_cast<uint8_t>(s.g * 255.0f);
        splatBytes[i * 4 + 2] = static_cast<uint8_t>(s.b * 255.0f);
        splatBytes[i * 4 + 3] = static_cast<uint8_t>(s.a * 255.0f);
    }

    glCreateTextures(GL_TEXTURE_2D, 1, &m_splatmapTex);
    glTextureStorage2D(m_splatmapTex, 1, GL_RGBA8, w, d);
    glTextureSubImage2D(m_splatmapTex, 0, 0, 0, w, d,
                        GL_RGBA, GL_UNSIGNED_BYTE, splatBytes.data());
    glTextureParameteri(m_splatmapTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_splatmapTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_splatmapTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_splatmapTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// ---------------------------------------------------------------------------
// Partial GPU updates
// ---------------------------------------------------------------------------

void Terrain::updateHeightmapRegion(int x, int z, int w, int h)
{
    ++m_heightRevision;  // Before the GL check: the CPU heights changed either way.
    if (!m_heightmapTex) return;

    // Extract the sub-rectangle from the CPU data
    std::vector<float> region(static_cast<size_t>(w * h));
    for (int rz = 0; rz < h; ++rz)
    {
        int srcZ = z + rz;
        if (srcZ < 0 || srcZ >= m_config.depth) continue;
        for (int rx = 0; rx < w; ++rx)
        {
            int srcX = x + rx;
            if (srcX < 0 || srcX >= m_config.width) continue;
            region[static_cast<size_t>(rz * w + rx)] =
                m_heightData[static_cast<size_t>(srcZ * m_config.width + srcX)];
        }
    }

    glTextureSubImage2D(m_heightmapTex, 0, x, z, w, h,
                        GL_RED, GL_FLOAT, region.data());
}

void Terrain::updateNormalMapRegion(int x, int z, int w, int h)
{
    // Recompute normals in the region (with 1-texel border for correct gradients)
    int x0 = std::max(0, x - 1);
    int z0 = std::max(0, z - 1);
    int x1 = std::min(m_config.width - 1, x + w);
    int z1 = std::min(m_config.depth - 1, z + h);

    for (int nz = z0; nz <= z1; ++nz)
    {
        for (int nx = x0; nx <= x1; ++nx)
        {
            computeNormalAt(nx, nz);
        }
    }

    // Upload the updated region
    int uploadW = x1 - x0 + 1;
    int uploadH = z1 - z0 + 1;
    std::vector<uint16_t> normalWords(static_cast<size_t>(uploadW * uploadH * 3));
    for (int rz = 0; rz < uploadH; ++rz)
    {
        for (int rx = 0; rx < uploadW; ++rx)
        {
            int srcIdx = (z0 + rz) * m_config.width + (x0 + rx);
            const auto& n = m_normalData[static_cast<size_t>(srcIdx)];
            size_t dstIdx = static_cast<size_t>(rz * uploadW + rx) * 3;
            normalWords[dstIdx + 0] = static_cast<uint16_t>((n.x * 0.5f + 0.5f) * 65535.0f + 0.5f);
            normalWords[dstIdx + 1] = static_cast<uint16_t>((n.y * 0.5f + 0.5f) * 65535.0f + 0.5f);
            normalWords[dstIdx + 2] = static_cast<uint16_t>((n.z * 0.5f + 0.5f) * 65535.0f + 0.5f);
        }
    }

    // Tight packing — RGB rows aren't 4-byte aligned at odd widths (see
    // initializeGpuResources); default alignment shears the normals diagonally.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(m_normalMapTex, 0, x0, z0, uploadW, uploadH,
                        GL_RGB, GL_UNSIGNED_SHORT, normalWords.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

void Terrain::updateSplatmapRegion(int x, int z, int w, int h)
{
    if (!m_splatmapTex) return;

    std::vector<uint8_t> splatBytes(static_cast<size_t>(w * h * 4));
    for (int rz = 0; rz < h; ++rz)
    {
        int srcZ = z + rz;
        if (srcZ < 0 || srcZ >= m_config.depth) continue;
        for (int rx = 0; rx < w; ++rx)
        {
            int srcX = x + rx;
            if (srcX < 0 || srcX >= m_config.width) continue;
            const auto& s = m_splatData[static_cast<size_t>(srcZ * m_config.width + srcX)];
            size_t dstIdx = static_cast<size_t>(rz * w + rx) * 4;
            splatBytes[dstIdx + 0] = static_cast<uint8_t>(s.r * 255.0f);
            splatBytes[dstIdx + 1] = static_cast<uint8_t>(s.g * 255.0f);
            splatBytes[dstIdx + 2] = static_cast<uint8_t>(s.b * 255.0f);
            splatBytes[dstIdx + 3] = static_cast<uint8_t>(s.a * 255.0f);
        }
    }

    glTextureSubImage2D(m_splatmapTex, 0, x, z, w, h,
                        GL_RGBA, GL_UNSIGNED_BYTE, splatBytes.data());
}

// ---------------------------------------------------------------------------
// Splatmap access
// ---------------------------------------------------------------------------

void Terrain::setSplatWeight(int x, int z, int channel, float weight)
{
    if (x < 0 || x >= m_config.width || z < 0 || z >= m_config.depth) return;
    if (channel < 0 || channel > 3) return;

    auto& s = m_splatData[static_cast<size_t>(z * m_config.width + x)];
    s[channel] = weight;
    ++m_splatRevision;
}

glm::dvec4 sumSplatWeights(const std::vector<glm::vec4>& texels)
{
    glm::dvec4 total(0.0);
    for (const glm::vec4& t : texels)
    {
        total += glm::dvec4(t);
    }
    return total;
}

glm::dvec4 Terrain::getSplatTotals() const
{
    return sumSplatWeights(m_splatData);
}

glm::vec4 Terrain::getSplatWeight(int x, int z) const
{
    if (x < 0 || x >= m_config.width || z < 0 || z >= m_config.depth)
    {
        return glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    }
    return m_splatData[static_cast<size_t>(z * m_config.width + x)];
}

// ---------------------------------------------------------------------------
// Raycast
// ---------------------------------------------------------------------------

bool Terrain::raycast(const Ray& ray, float maxDist, glm::vec3& outHit) const
{
    float stepSize = m_config.spacingX;  // Step by one texel width

    for (float t = 0.0f; t < maxDist; t += stepSize)
    {
        glm::vec3 p = ray.origin + ray.direction * t;
        float terrainH = getHeight(p.x, p.z);

        if (p.y < terrainH)
        {
            // Binary search refinement
            float lo = t - stepSize;
            float hi = t;
            for (int i = 0; i < 8; ++i)
            {
                float mid = (lo + hi) * 0.5f;
                glm::vec3 mp = ray.origin + ray.direction * mid;
                if (mp.y < getHeight(mp.x, mp.z))
                {
                    hi = mid;
                }
                else
                {
                    lo = mid;
                }
            }
            outHit = ray.origin + ray.direction * ((lo + hi) * 0.5f);
            return true;
        }
    }

    return false;
}

// ---------------------------------------------------------------------------
// Normal computation
// ---------------------------------------------------------------------------

void Terrain::computeAllNormals()
{
    for (int z = 0; z < m_config.depth; ++z)
    {
        for (int x = 0; x < m_config.width; ++x)
        {
            computeNormalAt(x, z);
        }
    }
}

void Terrain::computeNormalAt(int x, int z)
{
    // Central differences: sample 4 cardinal neighbors
    float hL = getRawHeight(x - 1, z);
    float hR = getRawHeight(x + 1, z);
    float hD = getRawHeight(x, z - 1);
    float hU = getRawHeight(x, z + 1);

    // Scale by height scale and spacing for correct world-space normal
    float dX = (hL - hR) * m_config.heightScale;
    float dZ = (hD - hU) * m_config.heightScale;

    // Use respective axis spacing (two texels apart in each direction)
    glm::vec3 normal = glm::normalize(glm::vec3(
        dX / (2.0f * m_config.spacingX),
        1.0f,
        dZ / (2.0f * m_config.spacingZ)));
    m_normalData[static_cast<size_t>(z * m_config.width + x)] = normal;
}

// ---------------------------------------------------------------------------
// Utility
// ---------------------------------------------------------------------------

void Terrain::worldToTexel(float worldX, float worldZ, float& tx, float& tz) const
{
    tx = (worldX - m_config.origin.x) / m_config.spacingX;
    tz = (worldZ - m_config.origin.z) / m_config.spacingZ;
}

// ---------------------------------------------------------------------------
// Serialization
// ---------------------------------------------------------------------------

nlohmann::json Terrain::serializeSettings() const
{
    nlohmann::json j;
    j["width"] = m_config.width;
    j["depth"] = m_config.depth;
    j["spacingX"] = m_config.spacingX;
    j["spacingZ"] = m_config.spacingZ;
    j["heightScale"] = m_config.heightScale;
    j["origin"] = {m_config.origin.x, m_config.origin.y, m_config.origin.z};
    j["gridResolution"] = m_config.gridResolution;
    j["maxLodLevels"] = m_config.maxLodLevels;
    j["baseLodDistance"] = m_config.baseLodDistance;
    return j;
}

bool Terrain::validateJsonConfig(const nlohmann::json& j)
{
    TerrainConfig config;

    try
    {
        config.width = j.value("width", config.width);
        config.depth = j.value("depth", config.depth);
        config.gridResolution = j.value("gridResolution", config.gridResolution);
        config.maxLodLevels = j.value("maxLodLevels", config.maxLodLevels);
    }
    catch (const nlohmann::json::exception& e)
    {
        Logger::error("Terrain: failed to deserialize settings: " + std::string(e.what()));
        return false;
    }

    // Phase 10.9 Slice 5 D8: hard caps on attacker-controllable JSON inputs.
    // `width * depth * sizeof(float)` on uncapped JSON requests up to ~320 GB
    // of heap when paired with width=depth=2^17 — instant OOM kill. The caps
    // align with the heightmap power-of-two-plus-one convention (8193 = 2^13+1)
    // and the CDLOD quadtree's practical depth.
    constexpr int kMaxDimension = 8193;
    constexpr int kMinDimension = 3;          // 2x2 grid + 1 (smallest valid heightmap)
    constexpr int kMaxGridResolution = 257;   // 2^8 + 1
    constexpr int kMinGridResolution = 3;
    constexpr int kMaxLodLevels = 10;         // 1024x reduction at deepest LOD
    constexpr int kMinLodLevels = 1;

    if (config.width < kMinDimension || config.width > kMaxDimension
        || config.depth < kMinDimension || config.depth > kMaxDimension)
    {
        Logger::error("Terrain: width/depth out of range ["
            + std::to_string(kMinDimension) + ", "
            + std::to_string(kMaxDimension) + "]: width="
            + std::to_string(config.width) + " depth="
            + std::to_string(config.depth));
        return false;
    }
    if (config.gridResolution < kMinGridResolution
        || config.gridResolution > kMaxGridResolution)
    {
        Logger::error("Terrain: gridResolution out of range ["
            + std::to_string(kMinGridResolution) + ", "
            + std::to_string(kMaxGridResolution) + "]: "
            + std::to_string(config.gridResolution));
        return false;
    }
    if (config.maxLodLevels < kMinLodLevels || config.maxLodLevels > kMaxLodLevels)
    {
        Logger::error("Terrain: maxLodLevels out of range ["
            + std::to_string(kMinLodLevels) + ", "
            + std::to_string(kMaxLodLevels) + "]: "
            + std::to_string(config.maxLodLevels));
        return false;
    }

    return true;
}

bool Terrain::deserializeSettings(const nlohmann::json& j)
{
    if (!validateJsonConfig(j))
    {
        return false;
    }

    TerrainConfig config;
    try
    {
        config.width = j.value("width", config.width);
        config.depth = j.value("depth", config.depth);
        config.spacingX = j.value("spacingX", config.spacingX);
        config.spacingZ = j.value("spacingZ", config.spacingZ);
        config.heightScale = j.value("heightScale", config.heightScale);
        config.gridResolution = j.value("gridResolution", config.gridResolution);
        config.maxLodLevels = j.value("maxLodLevels", config.maxLodLevels);
        config.baseLodDistance = j.value("baseLodDistance", config.baseLodDistance);

        if (j.contains("origin") && j["origin"].is_array() && j["origin"].size() == 3)
        {
            config.origin.x = j["origin"][0].get<float>();
            config.origin.y = j["origin"][1].get<float>();
            config.origin.z = j["origin"][2].get<float>();
        }
    }
    catch (const nlohmann::json::exception& e)
    {
        Logger::error("Terrain: failed to deserialize settings: " + std::string(e.what()));
        return false;
    }

    return initialize(config);
}

bool Terrain::saveHeightmap(const std::filesystem::path& path) const
{
    if (!m_initialized)
    {
        Logger::error("Terrain: cannot save heightmap — not initialized");
        return false;
    }

    // Raw float32 grid — std::string_view is binary-safe (may contain
    // NUL bytes). Routed through the canonical AtomicWrite helper.
    const std::string_view payload(
        reinterpret_cast<const char*>(m_heightData.data()),
        m_heightData.size() * sizeof(float));
    AtomicWrite::Status s = AtomicWrite::writeFile(path, payload);
    if (s != AtomicWrite::Status::Ok)
    {
        Logger::error(std::string("Terrain: heightmap save ")
                      + AtomicWrite::describe(s) + " for " + path.string());
        return false;
    }

    Logger::info("Terrain: saved heightmap to " + path.string()
                 + " (" + std::to_string(payload.size()) + " bytes)");
    return true;
}

bool Terrain::loadHeightmap(const std::filesystem::path& path)
{
    if (!m_initialized)
    {
        Logger::error("Terrain: cannot load heightmap — not initialized");
        return false;
    }

    noteRunInput(path.string());
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        Logger::error("Terrain: failed to open " + path.string() + " for reading");
        return false;
    }

    auto fileSize = file.tellg();

    // Phase 10.9 Slice 5 D9: defense-in-depth absolute file-size cap.
    // D8 already caps width × depth ≤ 8193² so a legitimate heightmap is
    // bounded at 8193 × 8193 × 4 ≈ 268 MB. We round up to 1 GB to leave
    // headroom for future format extensions but still reject pathologically
    // large files (e.g. the two-stage attack: corrupt config so expectedSize
    // is huge, then feed a multi-GB binary).
    constexpr std::streamoff kMaxHeightmapBytes = 1LL * 1024 * 1024 * 1024;
    if (fileSize > kMaxHeightmapBytes)
    {
        Logger::error("Terrain: heightmap file exceeds 1 GB cap: "
                     + std::to_string(fileSize) + " bytes — rejecting");
        return false;
    }

    auto expectedSize = static_cast<std::streamoff>(m_heightData.size() * sizeof(float));
    if (fileSize != expectedSize)
    {
        Logger::error("Terrain: heightmap file size mismatch: expected "
                     + std::to_string(expectedSize) + " bytes, got "
                     + std::to_string(fileSize));
        return false;
    }

    file.seekg(0);
    // AUDIT M25: a short read (mid-read I/O error, file truncated between
    // tellg() and read()) must not leave m_heightData half new, half old.
    std::streamsize gotBytes = 0;
    if (!readWholeOrKeep(file, m_heightData, &gotBytes))
    {
        Logger::error("Terrain: heightmap read short: got "
                     + std::to_string(gotBytes) + " / "
                     + std::to_string(expectedSize) + " bytes");
        return false;
    }

    // Rebuild GPU textures and quadtree from loaded data
    updateHeightmapRegion(0, 0, m_config.width, m_config.depth);
    computeAllNormals();
    updateNormalMapRegion(0, 0, m_config.width, m_config.depth);
    buildQuadtree();

    Logger::info("Terrain: loaded heightmap from " + path.string());
    return true;
}

bool Terrain::saveSplatmap(const std::filesystem::path& path) const
{
    if (!m_initialized)
    {
        Logger::error("Terrain: cannot save splatmap — not initialized");
        return false;
    }

    const std::string_view payload(
        reinterpret_cast<const char*>(m_splatData.data()),
        m_splatData.size() * sizeof(glm::vec4));
    AtomicWrite::Status s = AtomicWrite::writeFile(path, payload);
    if (s != AtomicWrite::Status::Ok)
    {
        Logger::error(std::string("Terrain: splatmap save ")
                      + AtomicWrite::describe(s) + " for " + path.string());
        return false;
    }

    Logger::info("Terrain: saved splatmap to " + path.string()
                 + " (" + std::to_string(payload.size()) + " bytes)");
    return true;
}

bool Terrain::loadSplatmap(const std::filesystem::path& path)
{
    if (!m_initialized)
    {
        Logger::error("Terrain: cannot load splatmap — not initialized");
        return false;
    }

    noteRunInput(path.string());
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        Logger::error("Terrain: failed to open " + path.string() + " for reading");
        return false;
    }

    auto fileSize = file.tellg();

    // Phase 10.9 Slice 5 D9: defense-in-depth absolute file-size cap
    // (mirrors loadHeightmap above). Splatmap is 4× heightmap (vec4 vs
    // float per texel), so the cap is 4 GB — the realistic ceiling is
    // 8193 × 8193 × 16 ≈ 1.07 GB.
    constexpr std::streamoff kMaxSplatmapBytes = 4LL * 1024 * 1024 * 1024;
    if (fileSize > kMaxSplatmapBytes)
    {
        Logger::error("Terrain: splatmap file exceeds 4 GB cap: "
                     + std::to_string(fileSize) + " bytes — rejecting");
        return false;
    }

    auto expectedSize = static_cast<std::streamoff>(m_splatData.size() * sizeof(glm::vec4));
    if (fileSize != expectedSize)
    {
        Logger::error("Terrain: splatmap file size mismatch: expected "
                     + std::to_string(expectedSize) + " bytes, got "
                     + std::to_string(fileSize));
        return false;
    }

    file.seekg(0);
    // AUDIT M25: a truncated splatmap must not leave m_splatData half new,
    // half old.
    std::streamsize gotSplatBytes = 0;
    if (!readWholeOrKeep(file, m_splatData, &gotSplatBytes))
    {
        Logger::error("Terrain: splatmap read short: got "
                     + std::to_string(gotSplatBytes) + " / "
                     + std::to_string(expectedSize) + " bytes");
        return false;
    }
    ++m_splatRevision;

    updateSplatmapRegion(0, 0, m_config.width, m_config.depth);

    Logger::info("Terrain: loaded splatmap from " + path.string());
    return true;
}

// Simple hash-based value noise for splatmap perturbation (no external dependency)
namespace
{

float hashNoise(float x, float y)
{
    // Integer cell coordinates
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - std::floor(x);
    float fy = y - std::floor(y);

    // Smoothstep interpolation weights
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);

    // Hash function (simple integer hashing)
    auto hash = [](int px, int py) -> float {
        int n = px * 374761393 + py * 668265263;
        n = (n ^ (n >> 13)) * 1274126177;
        return static_cast<float>(n & 0x7fffffff) / static_cast<float>(0x7fffffff);
    };

    float a = hash(ix, iy);
    float b = hash(ix + 1, iy);
    float c = hash(ix, iy + 1);
    float d = hash(ix + 1, iy + 1);

    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}

// Fractal Brownian Motion — 3 octaves for natural-looking variation
float fbmNoise(float x, float y, int octaves = 3)
{
    float value = 0.0f;
    float amplitude = 1.0f;
    float frequency = 1.0f;
    float total = 0.0f;

    for (int i = 0; i < octaves; ++i)
    {
        value += hashNoise(x * frequency, y * frequency) * amplitude;
        total += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }
    return value / total;
}

} // anonymous namespace

void Terrain::generateAutoTexture(const AutoTextureConfig& config)
{
    if (!m_initialized)
    {
        Logger::warning("Terrain: cannot auto-texture — not initialized");
        return;
    }

    int w = m_config.width;
    int d = m_config.depth;

    for (int z = 0; z < d; ++z)
    {
        for (int x = 0; x < w; ++x)
        {
            // Normalized height (0..1)
            float h = m_heightData[static_cast<size_t>(z * w + x)];

            // Slope from pre-computed normal (0 = flat, 1 = vertical)
            glm::vec3 normal = m_normalData[static_cast<size_t>(z * w + x)];
            float slope = 1.0f - normal.y;

            // World position for noise sampling
            float wx = m_config.origin.x + static_cast<float>(x) * m_config.spacingX;
            float wz = m_config.origin.z + static_cast<float>(z) * m_config.spacingZ;

            // Noise perturbation to break up uniform transition lines
            float noise = fbmNoise(wx * config.noiseScale, wz * config.noiseScale)
                          * 2.0f - 1.0f; // Remap 0..1 to -1..1
            float perturbedSlope = slope + noise * config.noiseAmplitude;
            float perturbedHeight = h + noise * config.noiseAmplitude * 0.5f;

            // Smoothstep helper
            auto smoothstep = [](float edge0, float edge1, float val) -> float {
                float t = std::clamp((val - edge0) / (edge1 - edge0), 0.0f, 1.0f);
                return t * t * (3.0f - 2.0f * t);
            };

            // Layer weights: R=grass, G=rock, B=dirt, A=sand
            float grass = 1.0f;
            float rock = smoothstep(config.slopeGrassEnd, config.slopeRockStart, perturbedSlope);
            // Edges are deliberately reversed (SandEnd 0.08 > SandStart 0.02):
            // the weight is 1 below SandStart and falls to 0 at SandEnd.
            // Do not swap the arguments.
            float sand = smoothstep(config.altitudeSandEnd, config.altitudeSandStart, perturbedHeight);
            float dirt = smoothstep(config.altitudeDirtStart, config.altitudeDirtEnd, perturbedHeight);

            // Rock replaces grass on steep slopes
            grass *= (1.0f - rock);

            // Sand replaces grass/rock at low altitudes
            float sandFactor = sand;
            grass *= (1.0f - sandFactor);
            rock *= (1.0f - sandFactor * 0.5f); // Rock can still show through sand partially

            // Dirt blends in at higher altitudes
            grass *= (1.0f - dirt * 0.7f);

            // Meadow C1 (3D_E-0038): noise-driven grass→dirt patches so flat bare
            // ground reads as soil, not a mowed lawn. Opt-in (dirtPatchAmount
            // defaults 0 → this whole block is a no-op for existing scenes). A
            // SEPARATE low-frequency noise lookup keeps patch layout independent of
            // the slope/height thresholds above. Mass transfer conserves grass+dirt
            // before the renormalize below.
            if (config.dirtPatchAmount > 0.0f)
            {
                float patchNoise = fbmNoise(wx * config.dirtPatchScale,
                                            wz * config.dirtPatchScale);  // 0..1
                float patch = grassDirtPatchWeight(patchNoise, config.dirtPatchThreshold,
                                                   config.dirtPatchAmount);
                dirt += grass * patch;
                grass *= (1.0f - patch);
            }

            // Normalize weights to sum to 1
            float total = grass + rock + dirt + sand;
            if (total > 0.0f)
            {
                grass /= total;
                rock /= total;
                dirt /= total;
                sand /= total;
            }
            else
            {
                grass = 1.0f;
                rock = dirt = sand = 0.0f;
            }

            m_splatData[static_cast<size_t>(z * w + x)] = glm::vec4(grass, rock, dirt, sand);
        }
    }
    ++m_splatRevision;

    // Upload to GPU
    updateSplatmapRegion(0, 0, w, d);

    Logger::info("Terrain: auto-texture generated (slope/altitude blending)");
}

void Terrain::applyBankBlend(const glm::vec2& waterCenter,
                              const glm::vec2& waterHalfExtent,
                              const BankBlendConfig& config)
{
    if (!m_initialized)
    {
        return;
    }

    int w = m_config.width;
    int d = m_config.depth;
    int ch = std::clamp(config.bankChannel, 0, 3);

    // Compute the water AABB in world space
    float waterMinX = waterCenter.x - waterHalfExtent.x;
    float waterMaxX = waterCenter.x + waterHalfExtent.x;
    float waterMinZ = waterCenter.y - waterHalfExtent.y;
    float waterMaxZ = waterCenter.y + waterHalfExtent.y;

    // Expand search region by blend width
    float searchMinX = waterMinX - config.blendWidth;
    float searchMaxX = waterMaxX + config.blendWidth;
    float searchMinZ = waterMinZ - config.blendWidth;
    float searchMaxZ = waterMaxZ + config.blendWidth;

    // Convert to texel range
    float txMin = 0.0f, tzMin = 0.0f, txMax = 0.0f, tzMax = 0.0f;
    worldToTexel(searchMinX, searchMinZ, txMin, tzMin);
    worldToTexel(searchMaxX, searchMaxZ, txMax, tzMax);

    int x0 = std::max(0, static_cast<int>(std::floor(txMin)));
    int z0 = std::max(0, static_cast<int>(std::floor(tzMin)));
    int x1 = std::min(w - 1, static_cast<int>(std::ceil(txMax)));
    int z1 = std::min(d - 1, static_cast<int>(std::ceil(tzMax)));

    // Smoothstep helper
    auto smoothstep = [](float edge0, float edge1, float val) -> float {
        float t = std::clamp((val - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };

    for (int z = z0; z <= z1; ++z)
    {
        for (int x = x0; x <= x1; ++x)
        {
            // Convert texel to world position
            float wx = m_config.origin.x + static_cast<float>(x) * m_config.spacingX;
            float wz = m_config.origin.z + static_cast<float>(z) * m_config.spacingZ;

            // Signed distance to water AABB (negative = inside, positive = outside)
            float dx = std::max(waterMinX - wx, std::max(0.0f, wx - waterMaxX));
            float dz = std::max(waterMinZ - wz, std::max(0.0f, wz - waterMaxZ));
            float dist = std::sqrt(dx * dx + dz * dz);

            // Check if we're inside the water body
            bool insideWater = (wx >= waterMinX && wx <= waterMaxX &&
                                wz >= waterMinZ && wz <= waterMaxZ);

            float blendFactor = 0.0f;
            if (insideWater)
            {
                // Inside the water: full bank material
                blendFactor = config.bankStrength;
            }
            else if (dist < config.blendWidth)
            {
                // Outside but within blend range: smooth falloff
                blendFactor = config.bankStrength * (1.0f - smoothstep(0.0f, config.blendWidth, dist));
            }
            else
            {
                continue;  // Outside blend range
            }

            blendBankChannel(x, z, ch, blendFactor);
        }
    }

    // Upload modified region to GPU
    int regionW = x1 - x0 + 1;
    int regionH = z1 - z0 + 1;
    if (regionW > 0 && regionH > 0)
    {
        updateSplatmapRegion(x0, z0, regionW, regionH);
    }

    Logger::info("Terrain: bank blending applied (width=" + std::to_string(config.blendWidth)
                 + "m, channel=" + std::to_string(ch) + ")");
}

void Terrain::blendBankChannel(int x, int z, int channel, float blendFactor)
{
    // Increase the bank channel, then rescale the others so the four weights
    // still sum to 1 (the splat shader samples normalized weights).
    glm::vec4& splat = m_splatData[static_cast<size_t>(z * m_config.width + x)];
    ++m_splatRevision;
    const float newBank = splat[channel] + (1.0f - splat[channel]) * blendFactor;

    float otherSum = 0.0f;
    for (int c = 0; c < 4; ++c)
    {
        if (c != channel)
        {
            otherSum += splat[c];
        }
    }
    if (otherSum > 0.0f)
    {
        const float scale = (1.0f - newBank) / otherSum;
        for (int c = 0; c < 4; ++c)
        {
            if (c != channel)
            {
                splat[c] *= scale;
            }
        }
    }
    splat[channel] = newBank;
}

void Terrain::applyContourBankBlend(float waterLevelY,
                                    const glm::vec2& regionCenter,
                                    float regionRadius,
                                    const BankBlendConfig& config)
{
    if (!m_initialized)
    {
        return;
    }

    const int w = m_config.width;
    const int d = m_config.depth;
    const int ch = std::clamp(config.bankChannel, 0, 3);

    auto smoothstep = [](float edge0, float edge1, float val) -> float {
        float t = std::clamp((val - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };

    // Texel bounding box of the region disc.
    float txMin = 0.0f, tzMin = 0.0f, txMax = 0.0f, tzMax = 0.0f;
    worldToTexel(regionCenter.x - regionRadius, regionCenter.y - regionRadius, txMin, tzMin);
    worldToTexel(regionCenter.x + regionRadius, regionCenter.y + regionRadius, txMax, tzMax);
    const int x0 = std::max(0, static_cast<int>(std::floor(txMin)));
    const int z0 = std::max(0, static_cast<int>(std::floor(tzMin)));
    const int x1 = std::min(w - 1, static_cast<int>(std::ceil(txMax)));
    const int z1 = std::min(d - 1, static_cast<int>(std::ceil(tzMax)));
    const float regionR2 = regionRadius * regionRadius;

    for (int z = z0; z <= z1; ++z)
    {
        for (int x = x0; x <= x1; ++x)
        {
            const float wx = m_config.origin.x + static_cast<float>(x) * m_config.spacingX;
            const float wz = m_config.origin.z + static_cast<float>(z) * m_config.spacingZ;
            const float dx = wx - regionCenter.x;
            const float dz = wz - regionCenter.y;
            if (dx * dx + dz * dz > regionR2)
            {
                continue;  // outside the region disc
            }
            // Blend strength falls off with vertical distance from the waterline,
            // so the damp band hugs the height contour (curved), not a rectangle.
            const float heightDelta = std::abs(getHeight(wx, wz) - waterLevelY);
            const float blendFactor =
                config.bankStrength * (1.0f - smoothstep(0.0f, config.blendWidth, heightDelta));
            if (blendFactor > 0.001f)
            {
                blendBankChannel(x, z, ch, blendFactor);
            }
        }
    }

    const int regionW = x1 - x0 + 1;
    const int regionH = z1 - z0 + 1;
    if (regionW > 0 && regionH > 0)
    {
        updateSplatmapRegion(x0, z0, regionW, regionH);
    }
    Logger::info("Terrain: contour bank blending applied (band=" + std::to_string(config.blendWidth)
                 + "m, channel=" + std::to_string(ch) + ")");
}

} // namespace Vestige
