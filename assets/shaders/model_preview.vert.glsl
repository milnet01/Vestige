// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file model_preview.vert.glsl
/// @brief Model viewer vertex shader — matches the engine Vertex struct layout.
///        Paired with material_preview.frag.glsl for the same PBR/Blinn-Phong output.
#version 450 core

// Matches Mesh VAO layout (engine/renderer/mesh.cpp):
// 0 = position, 1 = normal, 2 = color, 3 = texCoord, 4 = tangent, 5 = bitangent,
// 10 = joint indices, 11 = joint weights
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
// location 2 = color (unused in preview)
layout(location = 3) in vec2 a_texCoord;
layout(location = 10) in ivec4 a_boneIds;
layout(location = 11) in vec4 a_boneWeights;

// The pose of the clip being played (Skeleton::MAX_JOINTS matrices). Always
// bound: a declared block with no buffer behind it is undefined on some drivers.
layout(std430, binding = 2) readonly buffer BoneMatrices
{
    mat4 u_boneMatrices[];
};

// How far each blend shape moves each vertex: all shapes' positions, then all
// their normals (Mesh::uploadMorphTargets). Always bound, as above.
layout(std430, binding = 3) readonly buffer MorphDeltas
{
    vec4 u_morphDeltas[];
};

// Must match Mesh::MAX_MORPH_TARGETS on the C++ side.
const int MAX_MORPH_TARGETS = 64;
uniform int u_morphTargetCount;   // Shapes in u_morphDeltas
uniform int u_morphVertexCount;   // Vertices of each
uniform int u_morphActiveCount;   // Entries used in u_activeMorphs
uniform vec4 u_activeMorphs[MAX_MORPH_TARGETS];  // x = shape, y = weight

uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_projection;
uniform bool u_hasBones;

out vec3 v_worldPos;
out vec3 v_normal;
out vec2 v_texCoord;

/// Computes the cofactor matrix for correct non-uniform scale normal transform.
mat3 cofactorMatrix(mat3 m)
{
    mat3 c = mat3(cross(m[1], m[2]),
                  cross(m[2], m[0]),
                  cross(m[0], m[1]));
    // The determinant is negative for a mirrored object. Without its sign
    // every normal of a mirrored object would point inward.
    return dot(m[0], c[0]) < 0.0 ? -c : c;
}

void main()
{
    vec3 position = a_position;
    vec3 normal = a_normal;
    for (int i = 0; i < min(u_morphActiveCount, MAX_MORPH_TARGETS); ++i)
    {
        int first = int(u_activeMorphs[i].x) * u_morphVertexCount;
        int normals = u_morphTargetCount * u_morphVertexCount;
        position += u_activeMorphs[i].y * u_morphDeltas[first + gl_VertexID].xyz;
        normal += u_activeMorphs[i].y * u_morphDeltas[normals + first + gl_VertexID].xyz;
    }
    // A part with no weights belongs to no joint, so it stays as modelled.
    if (u_hasBones && dot(a_boneWeights, vec4(1.0)) > 0.0)
    {
        mat4 bone = a_boneWeights.x * u_boneMatrices[a_boneIds.x]
                  + a_boneWeights.y * u_boneMatrices[a_boneIds.y]
                  + a_boneWeights.z * u_boneMatrices[a_boneIds.z]
                  + a_boneWeights.w * u_boneMatrices[a_boneIds.w];
        position = vec3(bone * vec4(position, 1.0));
        normal = mat3(bone) * normal;
    }
    vec4 worldPos = u_model * vec4(position, 1.0);
    v_worldPos = worldPos.xyz;
    v_normal = normalize(cofactorMatrix(mat3(u_model)) * normal);
    v_texCoord = a_texCoord;
    gl_Position = u_projection * u_view * worldPos;
}
