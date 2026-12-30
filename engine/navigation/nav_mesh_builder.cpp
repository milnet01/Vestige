// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_mesh_builder.cpp
/// @brief NavMeshBuilder implementation — Recast navmesh generation.
#include "navigation/nav_mesh_builder.h"
#include "animation/motion_matching_component.h"
#include "core/logger.h"
#include "navigation/nav_agent_component.h"
#include "scene/scene.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "renderer/mesh.h"

#include <Recast.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>

#include <glad/gl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>

namespace Vestige
{

bool initNavMeshTakingData(dtNavMesh& navMesh, unsigned char* data, int dataSize)
{
    const dtStatus status = navMesh.init(data, dataSize, DT_TILE_FREE_DATA);
    if (dtStatusFailed(status))
    {
        dtFree(data);  // Detour never added the tile, so it never took the data
        return false;
    }
    return true;
}

void NavMeshDeleter::operator()(dtNavMesh* navMesh) const
{
    dtFreeNavMesh(navMesh);
}

NavMeshBuilder::NavMeshBuilder() = default;
NavMeshBuilder::~NavMeshBuilder() = default;

void NavMeshBuilder::clear()
{
    m_navMesh.reset();
    m_polyCount = 0;
    ++m_revision;
}

namespace
{

/// Puts back the vertex array and array buffer bindings it was made under.
class VertexBindingGuard
{
public:
    VertexBindingGuard()
    {
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vertexArray);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &m_arrayBuffer);
    }
    ~VertexBindingGuard()
    {
        glBindVertexArray(static_cast<GLuint>(m_vertexArray));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(m_arrayBuffer));
    }
    VertexBindingGuard(const VertexBindingGuard&) = delete;
    VertexBindingGuard& operator=(const VertexBindingGuard&) = delete;

private:
    GLint m_vertexArray = 0;
    GLint m_arrayBuffer = 0;
};

/// Reads a mesh's positions and indices back from the GPU. Leaves the vertex
/// array and array buffer bindings changed.
NavMeshGeometry::MeshData readMeshFromGpu(const Mesh& mesh)
{
    NavMeshGeometry::MeshData data;
    glBindVertexArray(mesh.getVao());

    GLint eboSize = 0;
    glGetBufferParameteriv(GL_ELEMENT_ARRAY_BUFFER, GL_BUFFER_SIZE, &eboSize);
    data.indices.resize(static_cast<size_t>(eboSize) / sizeof(uint32_t));
    glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, eboSize, data.indices.data());

    // The VBO bound to VAO attribute 0
    GLint vboBinding = 0;
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &vboBinding);
    GLint vboSize = 0;
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(vboBinding));
    glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &vboSize);
    std::vector<uint8_t> vboData(static_cast<size_t>(vboSize));
    glGetBufferSubData(GL_ARRAY_BUFFER, 0, vboSize, vboData.data());

    // The VBO holds Mesh's interleaved Vertex structs; take each one's
    // position from where Mesh::upload declares it. memcpy, because reading a
    // float through a cast byte pointer breaks strict aliasing.
    constexpr size_t VERTEX_STRIDE = sizeof(Vertex);
    constexpr size_t POSITION_OFFSET = offsetof(Vertex, position);
    data.positions.resize(static_cast<size_t>(vboSize) / VERTEX_STRIDE);
    for (size_t v = 0; v < data.positions.size(); ++v)
    {
        std::memcpy(&data.positions[v], vboData.data() + v * VERTEX_STRIDE + POSITION_OFFSET,
                    sizeof(glm::vec3));
    }
    return data;
}

/// One triangle list in world space, as Recast takes it.
struct TriangleSoup
{
    std::vector<float> vertices;
    std::vector<int> indices;
};

TriangleSoup placeInstances(const NavMeshGeometry& geometry)
{
    TriangleSoup soup;
    for (const NavMeshGeometry::Instance& instance : geometry.instances)
    {
        const NavMeshGeometry::MeshData& mesh = geometry.meshes[instance.mesh];
        const int baseVertex = static_cast<int>(soup.vertices.size() / 3);
        for (const glm::vec3& position : mesh.positions)
        {
            const glm::vec4 world = instance.world * glm::vec4(position, 1.0f);
            soup.vertices.insert(soup.vertices.end(), {world.x, world.y, world.z});
        }
        for (const uint32_t index : mesh.indices)
        {
            soup.indices.push_back(baseVertex + static_cast<int>(index));
        }
    }
    return soup;
}

template <auto FreeFunction>
struct RecastDeleter
{
    template <typename T>
    void operator()(T* p) const { FreeFunction(p); }
};
using HeightfieldPtr = std::unique_ptr<rcHeightfield, RecastDeleter<rcFreeHeightField>>;
using CompactHeightfieldPtr =
    std::unique_ptr<rcCompactHeightfield, RecastDeleter<rcFreeCompactHeightfield>>;
using ContourSetPtr = std::unique_ptr<rcContourSet, RecastDeleter<rcFreeContourSet>>;
using PolyMeshPtr = std::unique_ptr<rcPolyMesh, RecastDeleter<rcFreePolyMesh>>;
using PolyMeshDetailPtr = std::unique_ptr<rcPolyMeshDetail, RecastDeleter<rcFreePolyMeshDetail>>;

/// What stops Recast from using these settings; empty when nothing does.
/// Recast checks none of them: a zero cell size divides by zero, and a ratio
/// too large for an int overflows.
std::string settingsProblem(const NavMeshBuildConfig& config)
{
    for (const float value : {config.cellSize, config.cellHeight, config.agentHeight,
                              config.agentRadius, config.agentMaxClimb, config.agentMaxSlope,
                              config.regionMinSize, config.regionMergeSize, config.edgeMaxLen,
                              config.edgeMaxError, config.detailSampleDist,
                              config.detailSampleMaxError})
    {
        if (!std::isfinite(value) || value < 0.0f)
        {
            return "every setting must be a number, and none may be negative";
        }
    }
    if (config.cellSize <= 0.0f || config.cellHeight <= 0.0f)
    {
        return "the cell size and cell height must be above 0";
    }
    if (config.agentMaxSlope > 90.0f)
    {
        return "the agent's max slope must be at most 90 degrees";
    }
    if (config.vertsPerPoly < 3 || config.vertsPerPoly > DT_VERTS_PER_POLYGON)
    {
        return "the vertices per polygon must be 3 to " + std::to_string(DT_VERTS_PER_POLYGON);
    }
    // Recast takes the squares of the region sizes as ints.
    constexpr float MAX_REGION_SIZE = 46340.0f;
    if (config.regionMinSize > MAX_REGION_SIZE || config.regionMergeSize > MAX_REGION_SIZE)
    {
        return "the region sizes are too large";
    }

    // Recast erodes by comparing twice the radius with a one-byte distance.
    constexpr double MAX_RADIUS_CELLS = 127.0;
    constexpr double MAX_EDGE_CELLS = 1.0e9;  // held in an int
    const auto cells = [](float length, float cell)
    {
        return static_cast<double>(length) / static_cast<double>(cell);
    };
    if (cells(config.agentRadius, config.cellSize) > MAX_RADIUS_CELLS
        || cells(config.edgeMaxLen, config.cellSize) > MAX_EDGE_CELLS)
    {
        return "the cell size is too small for the agent radius or the edge max length";
    }
    if (cells(config.agentHeight, config.cellHeight) > RC_SPAN_MAX_HEIGHT
        || cells(config.agentMaxClimb, config.cellHeight) > RC_SPAN_MAX_HEIGHT)
    {
        return "the cell height is too small for the agent height or max climb";
    }
    return {};
}

/// What stops Recast from laying its grid over these points; empty when
/// nothing does.
std::string gridProblem(const NavMeshBuildConfig& config, const std::vector<float>& vertices,
                        const NavMeshBuildLimits& limits)
{
    static_assert(sizeof(rcSpan*) + sizeof(rcSpan) + sizeof(rcCompactCell)
                      == NavMeshBuildLimits::BYTES_PER_CELL,
                  "Recast's grid costs something else now: set BYTES_PER_CELL again");
    glm::dvec3 lo(std::numeric_limits<double>::max());
    glm::dvec3 hi(std::numeric_limits<double>::lowest());
    for (size_t i = 0; i + 2 < vertices.size(); i += 3)
    {
        const glm::dvec3 p(vertices[i], vertices[i + 1], vertices[i + 2]);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        {
            return "a mesh has a point whose position is not a number";
        }
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }

    constexpr double MAX_LAYERS = 1.0e9;  // Recast holds a height in an int
    const glm::dvec3 size = hi - lo;
    // Rounded as rcCalcGridSize does. At least 1, so a thin scene's length counts.
    const auto cellsAlong = [&config](double length)
    {
        return std::max(1.0, std::floor(length / static_cast<double>(config.cellSize) + 0.5));
    };
    if (cellsAlong(size.x) * cellsAlong(size.z) > static_cast<double>(limits.maxCells)
        || size.y / static_cast<double>(config.cellHeight) > MAX_LAYERS)
    {
        return "the scene is too large for the cell size (" + std::to_string(size.x) + " x "
            + std::to_string(size.y) + " x " + std::to_string(size.z)
            + " m): raise the cell size, or look for an object placed far away";
    }
    return {};
}

/// Recast flattens everything above its highest layer into that layer, so
/// ground up there would merge. Walls and backdrops may reach higher: they
/// block the ground below just the same. Empty when all the ground fits.
std::string heightProblem(const rcConfig& cfg, const TriangleSoup& soup,
                          const std::vector<unsigned char>& triangleAreas)
{
    double highest = 0.0;
    for (size_t corner = 0; corner < triangleAreas.size() * 3; ++corner)
    {
        if (triangleAreas[corner / 3] != RC_NULL_AREA)
        {
            const size_t vertex = static_cast<size_t>(soup.indices[corner]);
            const double height = static_cast<double>(soup.vertices[vertex * 3 + 1])
                                - static_cast<double>(cfg.bmin[1]);
            highest = std::max(highest, height);
        }
    }
    const double cellHeight = static_cast<double>(cfg.ch);
    if (highest / cellHeight < RC_SPAN_MAX_HEIGHT)
    {
        return {};
    }
    return "there is ground " + std::to_string(highest)
        + " m above the scene's lowest point, and this cell height reaches only "
        + std::to_string(cellHeight * RC_SPAN_MAX_HEIGHT)
        + " m: raise the cell height, or look for an object placed far above or below";
}

/// What stops Recast from numbering the walkable surfaces left after the
/// filters; empty when nothing does. Past either limit it wraps round without
/// an error, and the navmesh is wrong.
std::string walkableProblem(const rcHeightfield& solid, const NavMeshBuildLimits& limits)
{
    size_t walkableSpans = 0;
    int farthest = 0;
    for (int z = 0; z < solid.height; ++z)
    {
        for (int x = 0; x < solid.width; ++x)
        {
            for (const rcSpan* span = solid.spans[x + z * solid.width]; span; span = span->next)
            {
                if (span->area != RC_NULL_AREA)
                {
                    ++walkableSpans;
                    farthest = std::max({farthest, x + 1, z + 1});
                }
            }
        }
    }
    if (walkableSpans > limits.maxWalkableSpans)
    {
        return "the scene has too much ground for the cell size (" + std::to_string(walkableSpans)
            + " cells of it, at most " + std::to_string(limits.maxWalkableSpans)
            + "): raise the cell size";
    }
    if (static_cast<size_t>(farthest) > limits.maxWalkableCellsAcross)
    {
        return "there is ground " + std::to_string(farthest)
            + " cells from the scene's edge (at most "
            + std::to_string(limits.maxWalkableCellsAcross)
            + "): raise the cell size, or look for an object placed far away";
    }
    return {};
}

/// Only for what settingsProblem() and gridProblem() accept.
rcConfig recastConfig(const NavMeshBuildConfig& config, const std::vector<float>& vertices)
{
    rcConfig cfg = {};
    cfg.cs = config.cellSize;
    cfg.ch = config.cellHeight;
    cfg.walkableSlopeAngle = config.agentMaxSlope;
    cfg.walkableHeight = static_cast<int>(ceilf(config.agentHeight / config.cellHeight));
    cfg.walkableClimb = static_cast<int>(floorf(config.agentMaxClimb / config.cellHeight));
    cfg.walkableRadius = static_cast<int>(ceilf(config.agentRadius / config.cellSize));
    cfg.maxEdgeLen = static_cast<int>(config.edgeMaxLen / config.cellSize);
    cfg.maxSimplificationError = config.edgeMaxError;
    cfg.minRegionArea = static_cast<int>(config.regionMinSize * config.regionMinSize);
    cfg.mergeRegionArea = static_cast<int>(config.regionMergeSize * config.regionMergeSize);
    cfg.maxVertsPerPoly = config.vertsPerPoly;
    cfg.detailSampleDist = config.detailSampleDist < 0.9f ? 0 : config.cellSize * config.detailSampleDist;
    cfg.detailSampleMaxError = config.cellHeight * config.detailSampleMaxError;
    rcCalcBounds(vertices.data(), static_cast<int>(vertices.size() / 3), cfg.bmin, cfg.bmax);
    rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);
    return cfg;
}

/// Turns the polygon mesh into a Detour navmesh; null, with the reason logged,
/// when Detour will not take it.
std::unique_ptr<dtNavMesh, NavMeshDeleter> createDetourMesh(rcPolyMesh& pmesh,
                                                            const rcPolyMeshDetail& dmesh,
                                                            const NavMeshBuildConfig& config)
{
    for (int i = 0; i < pmesh.npolys; ++i)
    {
        pmesh.flags[i] = 1;  // All polygons walkable
    }

    dtNavMeshCreateParams params = {};
    params.verts = pmesh.verts;
    params.vertCount = pmesh.nverts;
    params.polys = pmesh.polys;
    params.polyAreas = pmesh.areas;
    params.polyFlags = pmesh.flags;
    params.polyCount = pmesh.npolys;
    params.nvp = pmesh.nvp;
    params.detailMeshes = dmesh.meshes;
    params.detailVerts = dmesh.verts;
    params.detailVertsCount = dmesh.nverts;
    params.detailTris = dmesh.tris;
    params.detailTriCount = dmesh.ntris;
    params.walkableHeight = config.agentHeight;
    params.walkableRadius = config.agentRadius;
    params.walkableClimb = config.agentMaxClimb;
    rcVcopy(params.bmin, pmesh.bmin);
    rcVcopy(params.bmax, pmesh.bmax);
    params.cs = config.cellSize;
    params.ch = config.cellHeight;
    params.buildBvTree = true;

    unsigned char* navData = nullptr;
    int navDataSize = 0;
    if (!dtCreateNavMeshData(&params, &navData, &navDataSize))
    {
        Logger::error("[NavMeshBuilder] Failed to create Detour navmesh data");
        return nullptr;
    }
    std::unique_ptr<dtNavMesh, NavMeshDeleter> navMesh(dtAllocNavMesh());
    if (!navMesh)
    {
        Logger::error("[NavMeshBuilder] Failed to allocate Detour navmesh");
        dtFree(navData);
        return nullptr;
    }
    if (!initNavMeshTakingData(*navMesh, navData, navDataSize))
    {
        Logger::error("[NavMeshBuilder] Failed to initialize Detour navmesh");
        return nullptr;
    }
    return navMesh;
}

NavMeshBuildResult buildRefused(const std::string& problem)
{
    Logger::error("[NavMeshBuilder] Not built: " + problem);
    return {};
}

NavMeshBuildResult buildFailed(const char* what)
{
    Logger::error(std::string("[NavMeshBuilder] Failed to ") + what);
    return {};
}

float millisecondsSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

/// Whether an entity walks about, or is worn or carried by one that does.
bool belongsToACharacter(const Entity& entity)
{
    for (const Entity* at = &entity; at; at = at->getParent())
    {
        if (at->hasComponent<NavAgentComponent>() || at->hasComponent<MotionMatchingComponent>())
        {
            return true;
        }
    }
    return false;
}

} // namespace

NavMeshGeometry collectNavMeshGeometry(Scene& scene)
{
    NavMeshGeometry geometry;
    std::unordered_map<const Mesh*, size_t> meshIndices;
    const VertexBindingGuard bindings;
    scene.forEachEntity([&](Entity& entity)
    {
        const auto* meshRenderer = entity.getComponent<MeshRenderer>();
        const Mesh* mesh = meshRenderer ? meshRenderer->getMesh().get() : nullptr;
        if (!mesh || mesh->getIndexCount() == 0 || mesh->getVao() == 0)
        {
            return;
        }
        // A character walks about: baked in, it would leave a hole where it
        // stood, and could not set out from there.
        if (belongsToACharacter(entity))
        {
            return;
        }
        // Reading back waits for the GPU, so a mesh many entities share is
        // read once.
        const auto [slot, isNew] = meshIndices.try_emplace(mesh, geometry.meshes.size());
        if (isNew)
        {
            geometry.meshes.push_back(readMeshFromGpu(*mesh));
        }
        geometry.instances.push_back({slot->second, entity.getWorldMatrix()});
    });
    return geometry;
}

NavMeshBuildResult buildNavMesh(const NavMeshGeometry& geometry,
                                const NavMeshBuildConfig& config,
                                NavMeshBuildProgress* progress,
                                const NavMeshBuildLimits& limits)
{
    const auto startTime = std::chrono::steady_clock::now();
    /// Counts a finished step; false when the build should stop.
    const auto stepDone = [progress]()
    {
        if (!progress)
        {
            return true;
        }
        const int done = ++progress->stepsDone;
        if (progress->onStep)
        {
            progress->onStep(done);
        }
        return !progress->cancelRequested.load();
    };

    if (const std::string problem = settingsProblem(config); !problem.empty())
    {
        return buildRefused(problem);
    }
    const TriangleSoup soup = placeInstances(geometry);
    if (soup.vertices.empty() || soup.indices.empty())
    {
        Logger::warning("[NavMeshBuilder] No geometry found in scene");
        return {};
    }
    const int nverts = static_cast<int>(soup.vertices.size() / 3);
    const int ntris = static_cast<int>(soup.indices.size() / 3);
    Logger::info("[NavMeshBuilder] Building navmesh from " +
                 std::to_string(nverts) + " vertices, " +
                 std::to_string(ntris) + " triangles");

    if (const std::string problem = gridProblem(config, soup.vertices, limits); !problem.empty())
    {
        return buildRefused(problem);
    }
    const rcConfig cfg = recastConfig(config, soup.vertices);
    rcContext ctx;

    std::vector<unsigned char> triAreas(static_cast<size_t>(ntris), 0);
    rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, soup.vertices.data(), nverts,
                            soup.indices.data(), ntris, triAreas.data());
    if (const std::string problem = heightProblem(cfg, soup, triAreas); !problem.empty())
    {
        return buildRefused(problem);
    }

    // Step 1: Voxelise the triangles
    HeightfieldPtr solid(rcAllocHeightfield());
    if (!solid || !rcCreateHeightfield(&ctx, *solid, cfg.width, cfg.height,
                                       cfg.bmin, cfg.bmax, cfg.cs, cfg.ch))
    {
        return buildFailed("create heightfield");
    }
    if (!rcRasterizeTriangles(&ctx, soup.vertices.data(), nverts, soup.indices.data(),
                              triAreas.data(), ntris, *solid, cfg.walkableClimb))
    {
        return buildFailed("rasterize triangles");
    }
    if (!stepDone()) return {};

    // Step 2: Filter walkable surfaces
    rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *solid);
    rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid);
    rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *solid);
    if (!stepDone()) return {};

    if (const std::string problem = walkableProblem(*solid, limits); !problem.empty())
    {
        return buildRefused(problem);
    }

    // Step 3: Build compact heightfield
    CompactHeightfieldPtr chf(rcAllocCompactHeightfield());
    if (!chf || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb,
                                           *solid, *chf))
    {
        return buildFailed("build compact heightfield");
    }
    solid.reset();
    if (!stepDone()) return {};

    // Step 4: Erode walkable area
    if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf))
    {
        return buildFailed("erode walkable area");
    }
    if (!stepDone()) return {};

    // Step 5: Build distance field
    if (!rcBuildDistanceField(&ctx, *chf))
    {
        return buildFailed("build distance field");
    }
    if (!stepDone()) return {};

    // Step 6: Build regions
    if (!rcBuildRegions(&ctx, *chf, 0, cfg.minRegionArea, cfg.mergeRegionArea))
    {
        return buildFailed("build regions");
    }
    if (!stepDone()) return {};

    // Step 7: Build contours
    ContourSetPtr cset(rcAllocContourSet());
    if (!cset || !rcBuildContours(&ctx, *chf, cfg.maxSimplificationError,
                                  cfg.maxEdgeLen, *cset))
    {
        return buildFailed("build contours");
    }
    if (!stepDone()) return {};

    // Step 8: Build poly mesh
    PolyMeshPtr pmesh(rcAllocPolyMesh());
    if (!pmesh || !rcBuildPolyMesh(&ctx, *cset, cfg.maxVertsPerPoly, *pmesh))
    {
        return buildFailed("build poly mesh");
    }
    if (!stepDone()) return {};

    // Step 9: Build detail mesh
    PolyMeshDetailPtr dmesh(rcAllocPolyMeshDetail());
    if (!dmesh || !rcBuildPolyMeshDetail(&ctx, *pmesh, *chf, cfg.detailSampleDist,
                                         cfg.detailSampleMaxError, *dmesh))
    {
        return buildFailed("build detail mesh");
    }
    if (!stepDone()) return {};

    // Step 10: Create Detour navmesh
    NavMeshBuildResult result;
    result.navMesh = createDetourMesh(*pmesh, *dmesh, config);
    if (!result.navMesh)
    {
        return {};
    }
    result.polyCount = pmesh->npolys;
    result.buildTimeMs = millisecondsSince(startTime);
    stepDone();
    Logger::info("[NavMeshBuilder] Built navmesh: " +
                 std::to_string(result.polyCount) + " polygons in " +
                 std::to_string(result.buildTimeMs) + " ms");
    return result;
}

bool NavMeshBuilder::buildFromScene(Scene& scene, const NavMeshBuildConfig& config)
{
    const auto startTime = std::chrono::steady_clock::now();
    NavMeshBuildResult result = buildNavMesh(collectNavMeshGeometry(scene), config);
    result.buildTimeMs = millisecondsSince(startTime);
    return install(std::move(result));
}

bool NavMeshBuilder::install(NavMeshBuildResult result)
{
    if (!result.navMesh)
    {
        return false;
    }
    m_navMesh = std::move(result.navMesh);
    m_polyCount = result.polyCount;
    m_lastBuildTimeMs = result.buildTimeMs;
    ++m_revision;
    return true;
}

void NavMeshBuilder::extractPolygonEdges(std::vector<glm::vec3>& outSegments,
                                          float yLift) const
{
    if (!m_navMesh) return;

    // Walk all tiles → all polygons → all edges. Each polygon edge becomes
    // two glm::vec3s appended to outSegments (start, end). Detour stores
    // vertex coordinates as 3 floats interleaved in tile->verts[].
    //
    // The const-qualified `getTile(int) const` overload is the public one —
    // route through a const* alias so we don't pick up the private
    // non-const overload.
    const dtNavMesh* mesh = m_navMesh.get();
    const int maxTiles = mesh->getMaxTiles();
    for (int t = 0; t < maxTiles; ++t)
    {
        const dtMeshTile* tile = mesh->getTile(t);
        if (!tile || !tile->header) continue;

        const int polyCount = tile->header->polyCount;
        for (int i = 0; i < polyCount; ++i)
        {
            const dtPoly& poly = tile->polys[i];
            // Skip off-mesh connections (poly type encodes them); those are
            // 2-vertex "links" between disjoint navmesh patches and aren't
            // useful for the polygon outline overlay.
            if (poly.getType() == DT_POLYTYPE_OFFMESH_CONNECTION) continue;

            const int vc = poly.vertCount;
            for (int e = 0; e < vc; ++e)
            {
                const unsigned short ia = poly.verts[e];
                const unsigned short ib = poly.verts[(e + 1) % vc];
                const float* va = &tile->verts[ia * 3];
                const float* vb = &tile->verts[ib * 3];
                outSegments.emplace_back(va[0], va[1] + yLift, va[2]);
                outSegments.emplace_back(vb[0], vb[1] + yLift, vb[2]);
            }
        }
    }
}

} // namespace Vestige
