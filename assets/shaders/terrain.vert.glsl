// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain.vert.glsl
/// @brief CDLOD terrain vertex shader — heightmap displacement with per-vertex morphing and edge skirts.
#version 450 core

layout(location = 0) in vec3 a_gridPosAndSkirt;  // xy = grid pos (0..1), z = skirt flag (0 or 1)

// Per-node uniforms
uniform vec2 u_nodeOffset;      // World XZ offset of this node (top-left corner)
uniform float u_nodeScale;      // World size of this node (full extent)
uniform int u_lodLevel;

// Terrain uniforms
uniform sampler2D u_heightmap;
uniform float u_heightScale;
uniform vec2 u_terrainSize;     // Total terrain world size (XZ)
uniform vec2 u_terrainOrigin;   // World position of heightmap origin
uniform int u_gridResolution;

// LOD ranges for per-vertex morphing
uniform float u_lodRanges[10];  // Terrain::MAX_LOD_LEVELS

// Camera
uniform mat4 u_viewProjection;
uniform mat4 u_view;
uniform vec3 u_cameraPos;
uniform vec4 u_clipPlane;     // Water clip plane (0,0,0,0 = disabled)

// Outputs
out vec2 v_terrainUV;
out vec3 v_worldPos;
out float v_viewDepth;

// The texture position of a world position. Texel centres stand on the map's
// grid points, the first and last on its edges, as in Terrain::getHeight.
// terrain.vert.glsl and terrain_shadow.vert.glsl hold registered copies
// (tests/test_shader_copies_registry.cpp).
vec2 terrainTexelUV(vec2 worldXZ)
{
    vec2 size = vec2(textureSize(u_heightmap, 0));
    vec2 onMap = clamp((worldXZ - u_terrainOrigin) / u_terrainSize, vec2(0.0), vec2(1.0));
    return (onMap * (size - 1.0) + 0.5) / size;
}

void main()
{
    vec2 gridPos = a_gridPosAndSkirt.xy;
    float isSkirt = a_gridPosAndSkirt.z;

    // Scale grid position [0,1] to world space for this node
    vec2 worldXZ = u_nodeOffset + gridPos * u_nodeScale;

    // Pre-sample height at unmorphed position for 3D morph distance
    float preHeight = texture(u_heightmap, terrainTexelUV(worldXZ)).r * u_heightScale;

    // Per-vertex morph factor using 3D distance (better on steep terrain)
    float vertexDist = distance(u_cameraPos, vec3(worldXZ.x, preHeight, worldXZ.y));
    float lodRange = u_lodRanges[u_lodLevel];
    float prevRange = (u_lodLevel > 0) ? u_lodRanges[u_lodLevel - 1] : 0.0;
    float rangeSpan = lodRange - prevRange;
    float morphFactor = 0.0;
    if (rangeSpan > 0.0)
    {
        float t = (vertexDist - prevRange) / rangeSpan;
        // Morph starts at 50%, completes at 95% of range — safety margin
        // ensures full morph before LOD transition (node selection uses
        // closest-point-on-AABB which differs from per-vertex distance)
        morphFactor = clamp((t - 0.5) / 0.45, 0.0, 1.0);
    }

    // Vertex morphing: snap every-other vertex toward the coarser grid
    float step = u_nodeScale / float(u_gridResolution - 1);
    vec2 worldInGrid = (worldXZ - u_nodeOffset) / step;
    // Round to nearest integer to avoid fract() floating-point precision issues
    worldInGrid = floor(worldInGrid + 0.5);
    // mod(2) gives 1.0 for odd vertices (morph targets), 0.0 for even (anchors)
    vec2 morphOffset = mod(worldInGrid, 2.0) * step;
    worldXZ -= morphOffset * morphFactor;

    // A node of a map that is not square can reach past the map; fold that part
    // onto the edge, where it covers nothing.
    worldXZ = clamp(worldXZ, u_terrainOrigin, u_terrainOrigin + u_terrainSize);

    // Compute terrain UV for heightmap/normal/splat lookup
    v_terrainUV = terrainTexelUV(worldXZ);

    // Sample heightmap for vertical displacement
    float height = texture(u_heightmap, v_terrainUV).r * u_heightScale;

    // Skirt: push edge duplicates downward to fill gaps between LOD levels
    if (isSkirt > 0.5)
    {
        height -= u_nodeScale * 0.3;  // Drop proportional to node size
    }

    v_worldPos = vec3(worldXZ.x, height, worldXZ.y);
    v_viewDepth = -(u_view * vec4(v_worldPos, 1.0)).z;

    vec4 worldPosition = vec4(v_worldPos, 1.0);
    gl_Position = u_viewProjection * worldPosition;

    // Water clip plane for reflection/refraction passes
    gl_ClipDistance[0] = dot(worldPosition, u_clipPlane);
}
