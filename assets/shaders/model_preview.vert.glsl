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
    // A part with no weights belongs to no joint, so it stays as modelled.
    if (u_hasBones && dot(a_boneWeights, vec4(1.0)) > 0.0)
    {
        mat4 bone = a_boneWeights.x * u_boneMatrices[a_boneIds.x]
                  + a_boneWeights.y * u_boneMatrices[a_boneIds.y]
                  + a_boneWeights.z * u_boneMatrices[a_boneIds.z]
                  + a_boneWeights.w * u_boneMatrices[a_boneIds.w];
        position = vec3(bone * vec4(a_position, 1.0));
        normal = mat3(bone) * a_normal;
    }
    vec4 worldPos = u_model * vec4(position, 1.0);
    v_worldPos = worldPos.xyz;
    v_normal = normalize(cofactorMatrix(mat3(u_model)) * normal);
    v_texCoord = a_texCoord;
    gl_Position = u_projection * u_view * worldPos;
}
