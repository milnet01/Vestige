// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain.cpp
/// @brief Heightmap-based terrain with CDLOD quadtree LOD system.

#include "environment/terrain.h"
#include "profiler/run_inputs.h"
#include "environment/terrain_material_blend.h"
#include "core/logger.h"
#include "utils/atomic_write.h"
#include "utils/json_number.h"
#include "utils/stream_read.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>

namespace Vestige
{

Terrain::Terrain() = default;

Terrain::~Terrain()
{
    shutdown();
}

bool Terrain::initialize(const TerrainConfig& config)
{
    const std::string problem = configProblem(config);
    if (!problem.empty())
    {
        Logger::error("Terrain: " + problem);
        return false;
    }

    if (m_initialized)
    {
        shutdown();
    }

    m_config = config;
    ++m_heightRevision;  // A new (or resized) heightmap.
    m_changedHeights = {0, 0, config.width - 1, config.depth - 1};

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

Terrain::TexelCell Terrain::texelCellAt(float worldX, float worldZ) const
{
    float tx = 0.0f;
    float tz = 0.0f;
    worldToTexel(worldX, worldZ, tx, tz);

    // Clamp the position before splitting it into a cell and a fraction: a
    // point off the map then reads the edge texel, and one on the last row or
    // column reads that row or column (as fraction 1 of the last cell).
    // The comparison is false for a NaN position too, which std::clamp keeps.
    tx = tx > 0.0f ? std::min(tx, static_cast<float>(m_config.width - 1)) : 0.0f;
    tz = tz > 0.0f ? std::min(tz, static_cast<float>(m_config.depth - 1)) : 0.0f;

    const int ix = std::min(static_cast<int>(tx), m_config.width - 2);
    const int iz = std::min(static_cast<int>(tz), m_config.depth - 2);

    TexelCell cell;
    cell.i00 = static_cast<size_t>(iz * m_config.width + ix);
    cell.i10 = cell.i00 + 1;
    cell.i01 = cell.i00 + static_cast<size_t>(m_config.width);
    cell.i11 = cell.i01 + 1;
    cell.fx = tx - static_cast<float>(ix);
    cell.fz = tz - static_cast<float>(iz);
    return cell;
}

float Terrain::getHeight(float worldX, float worldZ) const
{
    const TexelCell c = texelCellAt(worldX, worldZ);
    float h0 = m_heightData[c.i00] * (1.0f - c.fx) + m_heightData[c.i10] * c.fx;
    float h1 = m_heightData[c.i01] * (1.0f - c.fx) + m_heightData[c.i11] * c.fx;
    return (h0 * (1.0f - c.fz) + h1 * c.fz) * m_config.heightScale;
}

glm::vec3 Terrain::getNormal(float worldX, float worldZ) const
{
    const TexelCell c = texelCellAt(worldX, worldZ);
    glm::vec3 n0 = m_normalData[c.i00] * (1.0f - c.fx) + m_normalData[c.i10] * c.fx;
    glm::vec3 n1 = m_normalData[c.i01] * (1.0f - c.fx) + m_normalData[c.i11] * c.fx;
    return glm::normalize(n0 * (1.0f - c.fz) + n1 * c.fz);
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
    const float mapEndX = m_config.origin.x + getWorldWidth();
    const float mapEndZ = m_config.origin.z + getWorldDepth();
    if (cx + halfSize <= m_config.origin.x || cx - halfSize >= mapEndX
        || cz + halfSize <= m_config.origin.z || cz - halfSize >= mapEndZ)
    {
        return -1;
    }

    CDLODNode node{};
    node.center = glm::vec2(cx, cz);
    node.size = halfSize;
    node.lodLevel = lodLevel;

    // Children only when the node is large enough to benefit from subdivision
    // (at least a few texels across).
    const float texelsAcross = (halfSize * 2.0f) / m_config.spacingX;
    const bool subdivide = lodLevel > 0
        && texelsAcross > static_cast<float>(m_config.gridResolution);

    // Reserve this node's slot before its children take theirs.
    const int nodeIdx = static_cast<int>(m_nodes.size());
    m_nodes.push_back(node);

    if (subdivide)
    {
        const float childHalf = halfSize * 0.5f;
        node.children[0] = buildNode(cx - childHalf, cz - childHalf, childHalf, lodLevel - 1);
        node.children[1] = buildNode(cx + childHalf, cz - childHalf, childHalf, lodLevel - 1);
        node.children[2] = buildNode(cx - childHalf, cz + childHalf, childHalf, lodLevel - 1);
        node.children[3] = buildNode(cx + childHalf, cz + childHalf, childHalf, lodLevel - 1);

        // The children cover this node, so their ranges give its range without
        // reading the same texels again.
        node.minHeight = std::numeric_limits<float>::max();
        node.maxHeight = std::numeric_limits<float>::lowest();
        node.maxSlope = 0.0f;
        for (const int child : node.children)
        {
            if (child < 0)
            {
                continue;
            }
            const CDLODNode& c = m_nodes[static_cast<size_t>(child)];
            node.minHeight = std::min(node.minHeight, c.minHeight);
            node.maxHeight = std::max(node.maxHeight, c.maxHeight);
            node.maxSlope = std::max(node.maxSlope, c.maxSlope);
        }
    }
    else
    {
        scanNodeHeights(node);
    }

    m_nodes[static_cast<size_t>(nodeIdx)] = node;
    return nodeIdx;
}

void Terrain::scanNodeHeights(CDLODNode& node) const
{
    // Convert the node's world extent to a texel range
    float txMin = 0.0f;
    float tzMin = 0.0f;
    float txMax = 0.0f;
    float tzMax = 0.0f;
    worldToTexel(node.center.x - node.size, node.center.y - node.size, txMin, tzMin);
    worldToTexel(node.center.x + node.size, node.center.y + node.size, txMax, tzMax);

    int ixMin = std::clamp(static_cast<int>(std::floor(txMin)), 0, m_config.width - 1);
    int izMin = std::clamp(static_cast<int>(std::floor(tzMin)), 0, m_config.depth - 1);
    int ixMax = std::clamp(static_cast<int>(std::ceil(txMax)), 0, m_config.width - 1);
    int izMax = std::clamp(static_cast<int>(std::ceil(tzMax)), 0, m_config.depth - 1);

    float minH = std::numeric_limits<float>::max();
    float maxH = std::numeric_limits<float>::lowest();
    float maxStepX = 0.0f;  // between neighbouring samples, along each axis
    float maxStepZ = 0.0f;
    int w = m_config.width;

    for (int z = izMin; z <= izMax; ++z)
    {
        for (int x = ixMin; x <= ixMax; ++x)
        {
            float h = m_heightData[static_cast<size_t>(z * w + x)];
            minH = std::min(minH, h);
            maxH = std::max(maxH, h);
            if (x > ixMin)
            {
                const float left = m_heightData[static_cast<size_t>(z * w + x - 1)];
                maxStepX = std::max(maxStepX, std::abs(h - left));
            }
            if (z > izMin)
            {
                const float behind = m_heightData[static_cast<size_t>((z - 1) * w + x)];
                maxStepZ = std::max(maxStepZ, std::abs(h - behind));
            }
        }
    }

    // Scale to world units
    node.minHeight = minH * m_config.heightScale;
    node.maxHeight = maxH * m_config.heightScale;
    node.maxSlope = glm::length(glm::vec2(maxStepX / m_config.spacingX,
                                          maxStepZ / m_config.spacingZ)) * m_config.heightScale;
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

    selectNode(m_rootNode, camera.getPosition(), frustum, outNodes, lodRangeScale, nullptr);
}

void Terrain::selectShadowNodes(const glm::vec3& cameraPos, const glm::mat4& lightSpaceMatrix,
                                const glm::vec3& lightDirection,
                                std::vector<TerrainDrawNode>& outNodes) const
{
    if (m_rootNode < 0 || m_nodes.empty())
    {
        return;
    }
    // Only the cascade's sides cull: the shadow pass clamps depth, so ground in
    // front of the near plane still casts. The two planes below hold every point.
    FrustumPlanes sides = extractFrustumPlanes(lightSpaceMatrix);
    sides[4] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    sides[5] = sides[4];

    const glm::vec2 travel(lightDirection.x, lightDirection.z);
    const float across = glm::length(travel);
    const SunRays sun = across > 0.0f
        ? SunRays{-lightDirection.y / across, travel / across}
        : SunRays{std::numeric_limits<float>::max(), glm::vec2(0.0f)};
    selectNode(m_rootNode, cameraPos, sides, outNodes, 1.0f, &sun);
}

bool Terrain::canCastShadow(const CDLODNode& node, const SunRays& sun) const
{
    // Walk from any point on or above the ground towards the sun. The first
    // ground met rises to meet the ray from below, so it climbs at least as fast
    // as the ray: gentler nodes are never what is met first. This holds for a
    // sun above the horizon only; below it, every node counts.
    if (node.maxSlope >= sun.climb)
    {
        return true;
    }

    // A ray from beyond the map can also come in under the ground's cut edge and
    // leave through gentle ground. It starts no lower than the ground out there,
    // so by this node it has climbed at least from that height, over the way
    // from the edge.
    constexpr float HEIGHT_BEYOND_THE_MAP = 0.0f;  // as groundHeightAt()
    float fromEdge = std::numeric_limits<float>::max();
    const glm::vec2 mapStart(m_config.origin.x, m_config.origin.z);
    const glm::vec2 mapEnd = mapStart + glm::vec2(getWorldWidth(), getWorldDepth());
    for (int axis = 0; axis < 2; ++axis)
    {
        const float speed = std::abs(sun.travel[axis]);
        if (speed > 0.0f)
        {
            const float gap = sun.travel[axis] > 0.0f
                ? mapEnd[axis] - (node.center[axis] + node.size)
                : (node.center[axis] - node.size) - mapStart[axis];
            fromEdge = std::min(fromEdge, std::max(gap, 0.0f) / speed);
        }
    }
    return (node.maxHeight - HEIGHT_BEYOND_THE_MAP) / sun.climb > fromEdge;
}

void Terrain::selectNode(int nodeIdx, const glm::vec3& cameraPos,
                         const FrustumPlanes& frustum,
                         std::vector<TerrainDrawNode>& outNodes,
                         float lodRangeScale,
                         const SunRays* sun) const
{
    const CDLODNode& node = m_nodes[static_cast<size_t>(nodeIdx)];
    if (sun != nullptr && !canCastShadow(node, *sun))
    {
        return;
    }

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
    const bool hasChildren = std::any_of(std::begin(node.children), std::end(node.children),
                                         [](int child) { return child >= 0; });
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
                selectNode(node.children[i], cameraPos, frustum, outNodes, lodRangeScale, sun);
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

    const auto createTexture = [w, d](GLuint& tex, GLenum internalFormat)
    {
        glCreateTextures(GL_TEXTURE_2D, 1, &tex);
        glTextureStorage2D(tex, 1, internalFormat, w, d);
        glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    };
    createTexture(m_heightmapTex, GL_R32F);
    // 16-bit normals: 8-bit gave only ~6 codes across a gentle slope's
    // near-vertical normal → banded ("contour") shading on flat terrain.
    createTexture(m_normalMapTex, GL_RGB16);
    createTexture(m_splatmapTex, GL_RGBA8);

    uploadHeightRegion(0, 0, w, d);
    uploadNormalRegion(0, 0, w, d);
    updateSplatmapRegion(0, 0, w, d);
}

// ---------------------------------------------------------------------------
// Partial GPU updates
// ---------------------------------------------------------------------------

void Terrain::updateHeightmapRegion(int x, int z, int w, int h)
{
    ++m_heightRevision;  // The CPU heights changed, whether or not a texture exists.

    const glm::ivec4 region(std::max(x, 0), std::max(z, 0),
                            std::min(x + w, m_config.width) - 1,
                            std::min(z + h, m_config.depth) - 1);
    if (region.z >= region.x && region.w >= region.y)
    {
        const bool isFirst = m_changedHeights.z < m_changedHeights.x;
        m_changedHeights = isFirst ? region
            : glm::ivec4(std::min(m_changedHeights.x, region.x),
                         std::min(m_changedHeights.y, region.y),
                         std::max(m_changedHeights.z, region.z),
                         std::max(m_changedHeights.w, region.w));
    }

    uploadHeightRegion(x, z, w, h);
}

std::optional<Terrain::WorldArea> Terrain::takeChangedHeightArea()
{
    const glm::ivec4 changed = std::exchange(m_changedHeights, glm::ivec4(0, 0, -1, -1));
    if (changed.z < changed.x)
    {
        return std::nullopt;
    }
    const auto worldX = [this](int x)
    { return m_config.origin.x + static_cast<float>(x) * m_config.spacingX; };
    const auto worldZ = [this](int z)
    { return m_config.origin.z + static_cast<float>(z) * m_config.spacingZ; };
    return WorldArea{worldX(changed.x), worldZ(changed.y), worldX(changed.z), worldZ(changed.w)};
}

void Terrain::uploadHeightRegion(int x, int z, int w, int h)
{
    if (!m_heightmapTex) return;

    if (x == 0 && z == 0 && w == m_config.width && h == m_config.depth)
    {
        glTextureSubImage2D(m_heightmapTex, 0, 0, 0, w, h, GL_RED, GL_FLOAT, m_heightData.data());
        return;
    }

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

    uploadNormalRegion(x0, z0, x1 - x0 + 1, z1 - z0 + 1);
}

void Terrain::uploadNormalRegion(int x, int z, int w, int h)
{
    // Encoded as n * 0.5 + 0.5, rounded (+0.5) rather than truncated.
    std::vector<uint16_t> normalWords(static_cast<size_t>(w * h * 3));
    for (int rz = 0; rz < h; ++rz)
    {
        for (int rx = 0; rx < w; ++rx)
        {
            int srcIdx = (z + rz) * m_config.width + (x + rx);
            const auto& n = m_normalData[static_cast<size_t>(srcIdx)];
            size_t dstIdx = static_cast<size_t>(rz * w + rx) * 3;
            normalWords[dstIdx + 0] = static_cast<uint16_t>((n.x * 0.5f + 0.5f) * 65535.0f + 0.5f);
            normalWords[dstIdx + 1] = static_cast<uint16_t>((n.y * 0.5f + 0.5f) * 65535.0f + 0.5f);
            normalWords[dstIdx + 2] = static_cast<uint16_t>((n.z * 0.5f + 0.5f) * 65535.0f + 0.5f);
        }
    }

    // RGB rows are 3 components wide, so at odd widths the row length is not a
    // multiple of the default 4-byte unpack alignment — GL then misreads each
    // row start and shears the normals into diagonal bands. Upload tightly
    // packed (alignment 1), then restore the default.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(m_normalMapTex, 0, x, z, w, h,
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

bool Terrain::raycast(const Ray& ray, glm::vec3& outHit) const
{
    if (!m_initialized)
    {
        return false;
    }

    // The stretch of the ray that is over the map.
    float enter = 0.0f;
    float exit = std::numeric_limits<float>::max();
    const auto clipToSide = [&enter, &exit](float origin, float direction, float low, float high)
    {
        if (std::abs(direction) < 1e-8f)
        {
            return origin >= low && origin <= high;
        }
        const float a = (low - origin) / direction;
        const float b = (high - origin) / direction;
        enter = std::max(enter, std::min(a, b));
        exit = std::min(exit, std::max(a, b));
        return enter <= exit;
    };
    if (!clipToSide(ray.origin.x, ray.direction.x, m_config.origin.x,
                    m_config.origin.x + getWorldWidth())
        || !clipToSide(ray.origin.z, ray.direction.z, m_config.origin.z,
                       m_config.origin.z + getWorldDepth()))
    {
        return false;
    }

    const auto isBelowGround = [this, &ray](float t)
    {
        const glm::vec3 p = ray.origin + ray.direction * t;
        return p.y < getHeight(p.x, p.z);
    };
    if (isBelowGround(enter))
    {
        return false;  // Already under the ground: there is no top side to hit.
    }

    // Half a texel along the ground per step, so no slope is stepped over.
    // A ray that goes straight down crosses no texels and needs one step.
    const float alongGround = glm::length(glm::vec2(ray.direction.x, ray.direction.z));
    const float halfTexel = 0.5f * std::min(m_config.spacingX, m_config.spacingZ);
    float above = enter;
    float below = 0.0f;
    bool isCrossed = false;
    if (alongGround < 1e-4f)
    {
        if (ray.direction.y >= 0.0f)
        {
            return false;
        }
        const glm::vec3 start = ray.origin + ray.direction * enter;
        below = enter + (start.y - getHeight(start.x, start.z)) / -ray.direction.y + halfTexel;
        isCrossed = true;
    }
    else
    {
        const float step = halfTexel / alongGround;
        while (!isCrossed && above < exit)
        {
            below = std::min(above + step, exit);
            isCrossed = isBelowGround(below);
            if (!isCrossed)
            {
                // The next float up at least, so a huge distance still ends.
                above = std::max(below, std::nextafter(above, exit));
            }
        }
    }
    if (!isCrossed)
    {
        return false;
    }

    for (int i = 0; i < 24; ++i)
    {
        const float middle = (above + below) * 0.5f;
        (isBelowGround(middle) ? below : above) = middle;
    }
    outHit = ray.origin + ray.direction * above;
    outHit.x = std::clamp(outHit.x, m_config.origin.x, m_config.origin.x + getWorldWidth());
    outHit.z = std::clamp(outHit.z, m_config.origin.z, m_config.origin.z + getWorldDepth());
    outHit.y = getHeight(outHit.x, outHit.z);
    return true;
}

bool Terrain::contains(float worldX, float worldZ) const
{
    return m_initialized
        && worldX >= m_config.origin.x && worldX <= m_config.origin.x + getWorldWidth()
        && worldZ >= m_config.origin.z && worldZ <= m_config.origin.z + getWorldDepth();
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

std::string Terrain::configProblem(const TerrainConfig& config)
{
    // Phase 10.9 Slice 5 D8: hard caps on attacker-controllable JSON inputs.
    // `width * depth * sizeof(float)` on uncapped JSON requests up to ~320 GB
    // of heap when paired with width=depth=2^17 — instant OOM kill. The caps
    // align with the heightmap power-of-two-plus-one convention (8193 = 2^13+1)
    // and the CDLOD quadtree's practical depth.
    constexpr int kMaxDimension = 8193;
    constexpr int kMinDimension = 3;          // 2x2 grid + 1 (smallest valid heightmap)
    constexpr int kMaxGridResolution = 257;   // 2^8 + 1
    constexpr int kMinGridResolution = 3;
    constexpr int kMinLodLevels = 1;
    // raycast() steps one texel at a time and worldToTexel() divides by the
    // spacing, so a tiny, zero or negative spacing never ends or gives infinity.
    constexpr float kMinSpacing = 0.01f;

    const auto outOfRange = [](const char* name, auto value, auto low, auto high)
    {
        return std::string(name) + " is " + std::to_string(value) + ", outside ["
             + std::to_string(low) + ", " + std::to_string(high) + "]";
    };

    for (const auto& [name, value] : {std::pair{"width", config.width},
                                      std::pair{"depth", config.depth}})
    {
        if (value < kMinDimension || value > kMaxDimension)
        {
            return outOfRange(name, value, kMinDimension, kMaxDimension);
        }
    }
    if (config.gridResolution < kMinGridResolution
        || config.gridResolution > kMaxGridResolution)
    {
        return outOfRange("gridResolution", config.gridResolution,
                          kMinGridResolution, kMaxGridResolution);
    }
    if (config.maxLodLevels < kMinLodLevels || config.maxLodLevels > MAX_LOD_LEVELS)
    {
        return outOfRange("maxLodLevels", config.maxLodLevels, kMinLodLevels, MAX_LOD_LEVELS);
    }

    // The world position of the far edge, which overflows when the spacing or
    // the origin is absurdly large.
    const float farX = config.origin.x + static_cast<float>(config.width - 1) * config.spacingX;
    const float farZ = config.origin.z + static_cast<float>(config.depth - 1) * config.spacingZ;
    if (!(config.spacingX >= kMinSpacing) || !(config.spacingZ >= kMinSpacing)
        || !std::isfinite(farX) || !std::isfinite(farZ))
    {
        return "spacing is " + std::to_string(config.spacingX) + " by "
             + std::to_string(config.spacingZ) + "; it must be at least "
             + std::to_string(kMinSpacing) + " and the terrain's size finite";
    }
    if (!std::isfinite(config.heightScale))
    {
        return "heightScale is not a finite number";
    }
    if (!std::isfinite(config.baseLodDistance) || config.baseLodDistance <= 0.0f)
    {
        return "baseLodDistance is " + std::to_string(config.baseLodDistance)
             + "; it must be above 0";
    }
    return {};
}

namespace
{

/// Reads a scene file's terrain settings; an absent one keeps its default.
/// Returns what is wrong with them, or an empty string.
std::string readTerrainConfig(const nlohmann::json& j, TerrainConfig& config)
{
    if (!j.is_object())
    {
        return "the settings are not a table of values";
    }

    std::string problem;
    const auto read = [&j, &problem](const char* key, auto& out)
    {
        const auto it = j.find(key);
        if (it == j.end() || !problem.empty())
        {
            return;
        }
        bool ok = false;
        if constexpr (std::is_same_v<std::decay_t<decltype(out)>, float>)
        {
            ok = JsonNumber::toFloat(*it, out);
        }
        else
        {
            ok = JsonNumber::toInt(*it, out);
        }
        if (!ok)
        {
            problem = std::string(key) + " is not a usable number";
        }
    };
    read("width", config.width);
    read("depth", config.depth);
    read("spacingX", config.spacingX);
    read("spacingZ", config.spacingZ);
    read("heightScale", config.heightScale);
    read("gridResolution", config.gridResolution);
    read("maxLodLevels", config.maxLodLevels);
    read("baseLodDistance", config.baseLodDistance);
    if (!problem.empty())
    {
        return problem;
    }

    if (j.contains("origin"))
    {
        const auto& origin = j["origin"];
        if (!origin.is_array() || origin.size() != 3
            || !JsonNumber::toFloat(origin[0], config.origin.x)
            || !JsonNumber::toFloat(origin[1], config.origin.y)
            || !JsonNumber::toFloat(origin[2], config.origin.z))
        {
            return "origin is not a list of three usable numbers";
        }
    }
    return Terrain::configProblem(config);
}

} // namespace

bool Terrain::validateJsonConfig(const nlohmann::json& j)
{
    TerrainConfig config;
    const std::string problem = readTerrainConfig(j, config);
    if (!problem.empty())
    {
        Logger::error("Terrain: invalid settings: " + problem);
    }
    return problem.empty();
}

bool Terrain::deserializeSettings(const nlohmann::json& j)
{
    TerrainConfig config;
    const std::string problem = readTerrainConfig(j, config);
    if (!problem.empty())
    {
        Logger::error("Terrain: invalid settings: " + problem);
        return false;
    }
    return initialize(config);
}

/// Writes raw bytes to a terrain side file; `what` names it in the log.
static bool writeSideFile(const std::filesystem::path& path, const char* what,
                          std::string_view payload)
{
    const AtomicWrite::Status s = AtomicWrite::writeFile(path, payload);
    if (!AtomicWrite::wasWritten(s))
    {
        Logger::error(std::string("Terrain: ") + what + " save "
                      + AtomicWrite::describe(s) + " for " + path.string());
        return false;
    }
    Logger::info(std::string("Terrain: saved ") + what + " to " + path.string()
                 + " (" + std::to_string(payload.size()) + " bytes)");
    return true;
}

bool Terrain::writeHeightmapFile(const std::filesystem::path& path,
                                 const std::vector<float>& heights)
{
    return writeSideFile(path, "heightmap",
                         std::string_view(reinterpret_cast<const char*>(heights.data()),
                                          heights.size() * sizeof(float)));
}

bool Terrain::saveHeightmap(const std::filesystem::path& path) const
{
    if (!m_initialized)
    {
        Logger::error("Terrain: cannot save heightmap — not initialized");
        return false;
    }
    return writeHeightmapFile(path, m_heightData);
}

namespace
{

bool isFinite(float value)
{
    return std::isfinite(value);
}

bool isFinite(const glm::vec4& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y)
        && std::isfinite(value.z) && std::isfinite(value.w);
}

/// Puts @a replacement wherever a value read from @a path is NaN or infinite:
/// one would spread through the normals, the physics and the picture. Warns
/// when it replaced any, and returns how many.
template <typename T>
std::size_t replaceNonFinite(std::vector<T>& values, const T& replacement,
                             const std::filesystem::path& path)
{
    std::size_t replaced = 0;
    for (T& value : values)
    {
        if (!isFinite(value))
        {
            value = replacement;
            ++replaced;
        }
    }
    if (replaced > 0)
    {
        Logger::warning("Terrain: " + path.string() + " is damaged: "
                        + std::to_string(replaced) + " of " + std::to_string(values.size())
                        + " values were not numbers and were replaced");
    }
    return replaced;
}

} // anonymous namespace

bool Terrain::loadHeightmap(const std::filesystem::path& path, std::size_t* replacedValues)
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

    const std::size_t replaced = replaceNonFinite(m_heightData, 0.0f, path);
    if (replacedValues)
    {
        *replacedValues = replaced;
    }

    // Rebuild GPU textures and quadtree from loaded data
    updateHeightmapRegion(0, 0, m_config.width, m_config.depth);
    computeAllNormals();
    uploadNormalRegion(0, 0, m_config.width, m_config.depth);
    buildQuadtree();

    Logger::info("Terrain: loaded heightmap from " + path.string());
    return true;
}

bool Terrain::writeSplatmapFile(const std::filesystem::path& path,
                                const std::vector<glm::vec4>& splats)
{
    return writeSideFile(path, "splatmap",
                         std::string_view(reinterpret_cast<const char*>(splats.data()),
                                          splats.size() * sizeof(glm::vec4)));
}

bool Terrain::saveSplatmap(const std::filesystem::path& path) const
{
    if (!m_initialized)
    {
        Logger::error("Terrain: cannot save splatmap — not initialized");
        return false;
    }
    return writeSplatmapFile(path, m_splatData);
}

bool Terrain::loadSplatmap(const std::filesystem::path& path, std::size_t* replacedValues)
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
    const glm::vec4 grass(1.0f, 0.0f, 0.0f, 0.0f);
    const std::size_t replaced = replaceNonFinite(m_splatData, grass, path);
    if (replacedValues)
    {
        *replacedValues = replaced;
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
