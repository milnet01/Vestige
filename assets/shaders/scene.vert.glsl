// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene.vert.glsl
/// @brief Main scene vertex shader — transforms geometry with instancing, MDI, TBN matrix, and TAA jitter support.
/// A bare "§N" below is docs/phases/phase_10_rendering_design.md.
#version 450 core
#extension GL_ARB_shader_draw_parameters : enable

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 color;
layout(location = 3) in vec2 texCoord;
layout(location = 4) in vec3 tangent;
layout(location = 5) in vec3 bitangent;

// Bone vertex attributes (locations 10-11)
layout(location = 10) in ivec4 boneIds;
layout(location = 11) in vec4 boneWeights;

// Per-instance model matrix (locations 6-9, one vec4 column each) — legacy instancing
layout(location = 6) in vec4 instanceModelCol0;
layout(location = 7) in vec4 instanceModelCol1;
layout(location = 8) in vec4 instanceModelCol2;
layout(location = 9) in vec4 instanceModelCol3;

// Per-instance PREVIOUS-frame model matrix (locations 12-15) — legacy instancing,
// for motion vectors (Slice R1). Parallel stream to locations 6-9.
layout(location = 12) in vec4 instancePrevModelCol0;
layout(location = 13) in vec4 instancePrevModelCol1;
layout(location = 14) in vec4 instancePrevModelCol2;
layout(location = 15) in vec4 instancePrevModelCol3;

// MDI per-instance model matrices (accessed via gl_BaseInstanceARB + gl_InstanceID)
layout(std430, binding = 0) buffer ModelMatrices
{
    mat4 u_modelMatrices[];
};

// MDI per-instance PREVIOUS-frame model matrices (binding 4), in lock-step with
// binding 0 — for motion vectors (Slice R1). Indexed identically to the model SSBO.
layout(std430, binding = 4) buffer PrevModelMatrices
{
    mat4 u_prevModelMatrices[];
};

// Bone matrices for skeletal animation (binding 2)
layout(std430, binding = 2) buffer BoneMatrices
{
    mat4 u_boneMatrices[];
};

// Previous-frame bone matrices (binding 7) — in lock-step with binding 2, for
// animated motion vectors (Slice R2). Binding 7 is otherwise unused; a dummy SSBO
// keeps it bound for every scene draw (Mesa requires all declared SSBOs bound).
layout(std430, binding = 7) buffer PrevBoneMatrices
{
    mat4 u_prevBoneMatrices[];
};

// Morph target deltas (binding 3)
// Layout: [pos deltas: target0_vert0..N, target1_vert0..N, ...]
//         [nor deltas: target0_vert0..N, target1_vert0..N, ...]
// Each element is vec4 (xyz = delta, w = 0).
layout(std430, binding = 3) buffer MorphDeltas
{
    vec4 u_morphDeltas[];
};

uniform mat4 u_model;
uniform mat4 u_prevModel;          // Previous-frame model (per-entity path) — motion vectors (R1)
uniform mat4 u_view;
uniform mat4 u_projection;
// View-projections for motion vectors, both without the TAA jitter: with it, motion
// would include the change in jitter and a still picture would move.
uniform mat4 u_motionViewProjection; // This frame's
uniform mat4 u_prevViewProjection;   // The previous frame's
uniform bool u_useInstancing;
uniform bool u_useMDI;
uniform bool u_hasBones;      // True for skinned meshes — enables bone transform
uniform mat3 u_normalMatrix;  // Precomputed on CPU for non-instanced path
uniform vec4 u_clipPlane;     // Water clip plane (0,0,0,0 = disabled)

// Morph target uniforms
// Must match Mesh::MAX_MORPH_TARGETS on the C++ side.
const int MAX_MORPH_TARGETS = 64;

uniform int u_morphTargetCount;                 // Targets in u_morphDeltas (its normals start after them)
uniform int u_morphVertexCount;                 // Vertex count for SSBO indexing
uniform int u_morphActiveCount;                 // Entries used in u_activeMorphs; 0 = not morphed
// One entry per target with a weight this frame or last, so a face with 50
// shapes and five in use costs five steps:
// x = target index, y = weight, z = previous-frame weight (motion, R2)
uniform vec4 u_activeMorphs[MAX_MORPH_TARGETS];

// Normalize `v`; fall back to `fallback` when length is too small for the
// division to be numerically meaningful. Prevents NaN/Inf propagation into
// the TBN basis when a mesh has degenerate tangents or a skinning / morph
// combination collapses a vector to zero.
// TODO: revisit safeNormalize epsilon via Formula Workbench once reference
// data is available (currently using the conventional 1e-6 guard).
vec3 safeNormalize(vec3 v, vec3 fallback)
{
    float lenSq = dot(v, v);
    return (lenSq > 1e-12) ? (v * inversesqrt(lenSq)) : fallback;
}

out vec3 v_fragPosition;
out vec3 v_normal;
out vec3 v_color;
out vec2 v_texCoord;
out float v_viewDepth;
out mat3 v_TBN;

// Motion-vector clip positions (Slice R1). Computed from the RAW base object-space
// position (pre-skin / pre-morph), matching the deleted per-object overlay — so
// skinned/morph meshes get byte-identical rigid-body motion (R2 adds animated-pose
// motion). The fragment shader perspective-divides these to currUV - prevUV.
out vec4 v_currentClip_motion;
out vec4 v_prevClip_motion;

/// Compute the cofactor matrix, equivalent to transpose(inverse(m)) * abs(det(m)).
/// Since we normalize the result, the scaling cancels out.
/// 3 cross products — much cheaper than inverse() on the GPU.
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
    mat4 model;
    mat4 prevModel;   // Previous-frame model, selected from the SAME source as `model`
    mat3 normalMatrix;

    if (u_useMDI)
    {
        // MDI path: model matrix from SSBO indexed by gl_BaseInstanceARB + gl_InstanceID
        model = u_modelMatrices[gl_BaseInstanceARB + gl_InstanceID];
        prevModel = u_prevModelMatrices[gl_BaseInstanceARB + gl_InstanceID];
        normalMatrix = cofactorMatrix(mat3(model));
    }
    else if (u_useInstancing)
    {
        model = mat4(instanceModelCol0, instanceModelCol1,
                     instanceModelCol2, instanceModelCol3);
        prevModel = mat4(instancePrevModelCol0, instancePrevModelCol1,
                         instancePrevModelCol2, instancePrevModelCol3);
        normalMatrix = cofactorMatrix(mat3(model));
    }
    else
    {
        model = u_model;
        prevModel = u_prevModel;
        normalMatrix = u_normalMatrix;
    }

    // Morph/skin indexing — hoisted above both the forward morph block and the
    // previous-pose motion block (§9.3) so the latter indexes u_morphDeltas
    // identically. `tc` addresses the normal-delta region and must match the
    // engine-side upload count exactly, so it stays unclamped. `loopCount` bounds
    // the iteration so a corrupt / out-of-range uniform can never drive a loop past
    // the u_activeMorphs[] array size.
    int vid = gl_VertexID;
    int vc = u_morphVertexCount;
    int tc = u_morphTargetCount;
    int loopCount = min(u_morphActiveCount, MAX_MORPH_TARGETS);

    // --- Morph target deformation (before bone skinning) ---
    vec3 morphedPos = position;
    vec3 morphedNor = normal;

    for (int i = 0; i < loopCount; i++)
    {
        int target = int(u_activeMorphs[i].x);
        float w = u_activeMorphs[i].y;
        // Position delta: buffer[target * vertCount + vertexID]
        morphedPos += w * u_morphDeltas[target * vc + vid].xyz;
        // Normal delta: buffer[targetCount * vertCount + target * vertCount + vertexID]
        morphedNor += w * u_morphDeltas[tc * vc + target * vc + vid].xyz;
    }

    // --- Skeletal animation skinning ---
    vec3 skinnedPos;
    vec3 skinnedNormal;
    vec3 skinnedTangent;
    vec3 skinnedBitangent;

    if (u_hasBones)
    {
        mat4 boneTransform = boneWeights.x * u_boneMatrices[boneIds.x]
                           + boneWeights.y * u_boneMatrices[boneIds.y]
                           + boneWeights.z * u_boneMatrices[boneIds.z]
                           + boneWeights.w * u_boneMatrices[boneIds.w];

        skinnedPos       = vec3(boneTransform * vec4(morphedPos, 1.0));
        mat3 boneMat3    = mat3(boneTransform);
        skinnedNormal    = boneMat3 * morphedNor;
        skinnedTangent   = boneMat3 * tangent;
        skinnedBitangent = boneMat3 * bitangent;
    }
    else
    {
        skinnedPos       = morphedPos;
        skinnedNormal    = morphedNor;
        skinnedTangent   = tangent;
        skinnedBitangent = bitangent;
    }

    vec4 worldPosition = model * vec4(skinnedPos, 1.0);
    gl_Position = u_projection * u_view * worldPosition;

    // Water clip plane for reflection/refraction passes
    gl_ClipDistance[0] = dot(worldPosition, u_clipPlane);

    v_fragPosition = vec3(worldPosition);
    v_normal = normalMatrix * skinnedNormal;

    // Compute TBN matrix for normal mapping. Fall back to world-axis basis
    // vectors when any of the skinned/morphed inputs collapse to zero, so a
    // zero-length tangent never produces NaN lighting.
    vec3 T = safeNormalize(normalMatrix * skinnedTangent,   vec3(1.0, 0.0, 0.0));
    vec3 B = safeNormalize(normalMatrix * skinnedBitangent, vec3(0.0, 1.0, 0.0));
    vec3 N = safeNormalize(normalMatrix * skinnedNormal,    vec3(0.0, 0.0, 1.0));
    v_TBN = mat3(T, B, N);

    v_color = color;
    v_texCoord = texCoord;
    v_viewDepth = -(u_view * worldPosition).z;

    // --- Motion vectors (Slice R1 + R2) ---
    // Current term = the skinned/morphed shaded position (gl_Position without the
    // TAA jitter). For non-skinned, non-morph meshes this equals R1's base-position term.
    v_currentClip_motion = u_motionViewProjection * worldPosition;

    // Previous term = the PREVIOUS-frame skinned/morphed position, reprojected by
    // last frame's view-projection and model. Mirrors the forward morph + skin blocks
    // but indexes the previous bone palette / morph weights (positions only — motion
    // needs no normals). Absent prev data ⇒ prev buffers equal current ⇒ zero pose
    // motion (the CPU seeds prev = current; a dummy SSBO keeps binding 7 live).
    vec3 prevMorphedPos = position;
    for (int i = 0; i < loopCount; i++)
    {
        prevMorphedPos += u_activeMorphs[i].z * u_morphDeltas[int(u_activeMorphs[i].x) * vc + vid].xyz;
    }
    vec3 prevSkinnedPos = prevMorphedPos;
    if (u_hasBones)
    {
        mat4 pbt = boneWeights.x * u_prevBoneMatrices[boneIds.x]
                 + boneWeights.y * u_prevBoneMatrices[boneIds.y]
                 + boneWeights.z * u_prevBoneMatrices[boneIds.z]
                 + boneWeights.w * u_prevBoneMatrices[boneIds.w];
        prevSkinnedPos = vec3(pbt * vec4(prevMorphedPos, 1.0));
    }
    v_prevClip_motion = u_prevViewProjection * (prevModel * vec4(prevSkinnedPos, 1.0));
}
