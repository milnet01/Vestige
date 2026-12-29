// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mesh.h
/// @brief Vertex data and GPU buffer management for 3D geometry.
#pragma once

#include "utils/aabb.h"
#include "animation/morph_target.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

struct MeshRecipe;

/// @brief A single vertex with position, normal, color, texture coordinate, tangent, and bone data.
struct Vertex
{
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;
    glm::vec2 texCoord;
    glm::vec3 tangent;
    glm::vec3 bitangent;
    glm::ivec4 boneIds = glm::ivec4(0);      ///< Joint indices (up to 4 per vertex)
    glm::vec4 boneWeights = glm::vec4(0.0f);  ///< Corresponding blend weights (sum to 1.0)
};

/// @brief Computes tangent and bitangent vectors for normal mapping.
/// Uses per-triangle edge/UV math with Gram-Schmidt orthogonalization.
/// @param vertices The vertex data (modified in-place).
/// @param indices The index data (triangles).
void calculateTangents(std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);

/// @brief Manages vertex/index data and OpenGL buffer objects for a piece of geometry.
class Mesh
{
public:
    Mesh();
    ~Mesh();

    // Non-copyable (owns GPU resources)
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    // Movable
    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;

    /// @brief Uploads vertex and index data to the GPU.
    /// @param vertices The vertex data.
    /// @param indices The index data (triangles).
    void upload(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);

    /// @brief Binds the vertex array for rendering.
    void bind() const;

    /// @brief Unbinds the vertex array.
    static void unbind();

    /// @brief Gets the number of indices (for glDrawElements).
    uint32_t getIndexCount() const;

    /// @brief Identifies the geometry last uploaded: unique for each upload()
    ///        in this process, 0 before the first. A cache keyed on it sees a
    ///        re-upload, or a new mesh at a freed one's address, as a change.
    uint64_t getContentId() const { return m_contentId; }

    /// @brief Configures instance attribute slots (locations 6-9) for instanced rendering.
    /// @param instanceVbo Handle to a VBO containing per-instance mat4 matrices.
    /// @param offset Byte offset of the first instance's matrix in it.
    void setupInstanceAttributes(GLuint instanceVbo, GLintptr offset = 0) const;

    /// @brief Configures PREVIOUS-frame instance attribute slots (locations 12-15)
    ///        for motion vectors (Slice R1). Parallel stream to setupInstanceAttributes.
    /// @param prevInstanceVbo Handle to a VBO containing per-instance previous mat4 matrices.
    /// @param offset Byte offset of the first instance's matrix in it.
    void setupPrevInstanceAttributes(GLuint prevInstanceVbo, GLintptr offset = 0) const;

    /// @brief Gets the VAO handle.
    GLuint getVao() const;

    /// @brief Gets the local-space bounding box computed during upload().
    /// Returns a zero-sized AABB if no geometry has been uploaded.
    const AABB& getLocalBounds() const;

    /// @brief Records the ProceduralMeshBuilder recipe this mesh was built
    ///        from, so a saved scene can rebuild it (3D_E-0967).
    void setRecipe(std::shared_ptr<const MeshRecipe> recipe);

    /// @brief The recipe this mesh was built from; nullptr when it has none.
    const MeshRecipe* getRecipe() const;

    // --- Morph targets ---

    /// @brief Most morph targets a mesh keeps; later ones are dropped with a
    ///        warning. Above the 52 shapes of an ARKit face. Must match the
    ///        array size in scene.vert.glsl.
    static constexpr int MAX_MORPH_TARGETS = 64;

    /// @brief Uploads morph target deltas to a GPU SSBO for shader-based deformation.
    /// Layout: [target0_pos_vert0..N, target1_pos_vert0..N, ..., target0_nor_vert0..N, ...]
    /// Each element is vec4 (xyz = delta, w = 0).
    /// @param data Morph target data (position and normal deltas per target).
    void uploadMorphTargets(const MorphTargetData& data);

    /// @brief Gets the morph target SSBO handle (0 if no morph targets).
    GLuint getMorphSSBO() const;

    /// @brief Gets the number of morph targets uploaded.
    int getMorphTargetCount() const;

    /// @brief Gets the vertex count used for morph target indexing.
    int getMorphVertexCount() const;

    /// @brief Name of each uploaded morph target, in weight order. Empty when
    ///        the mesh has none.
    const std::vector<std::string>& getMorphTargetNames() const { return m_morphTargetNames; }

    /// @brief The weights the mesh is drawn with when nothing animates it.
    ///        Empty when they are all zero.
    const std::vector<float>& getMorphDefaultWeights() const { return m_morphDefaultWeights; }

    /// @brief Which of an animator's sets of blend shape weights moves this
    ///        mesh. Each mesh of a model file has its own, unlike that of any
    ///        mesh of another file; the parts of one mesh share it. 0 for a mesh
    ///        built in code.
    uint64_t getMorphSet() const { return m_morphSet; }
    void setMorphSet(uint64_t morphSet) { m_morphSet = morphSet; }

    /// @brief Whether joints move any of its vertices.
    bool isSkinned() const { return m_isSkinned; }

    /// @brief Reads the vertices and triangle indices back from the GPU. Waits
    ///        for the GPU, so keep it to load time and editing. Both come back
    ///        empty when nothing was uploaded.
    void readGeometry(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices) const;

    /// @brief Creates a unit cube mesh (1x1x1, centered at origin).
    /// @return A mesh containing a colored cube.
    static Mesh createCube();

    /// @brief Creates a ground plane mesh.
    /// @param size Half-size of the plane.
    /// @return A mesh containing a flat ground plane.
    static Mesh createPlane(float size = 10.0f);

    /// @brief Creates a UV sphere mesh (diameter 1m, centered at origin).
    /// @param sectors Number of longitude slices (default 32).
    /// @param stacks Number of latitude rings (default 16).
    /// @return A mesh containing a UV sphere.
    static Mesh createSphere(uint32_t sectors = 32, uint32_t stacks = 16);

    /// @brief Creates a capped cylinder mesh (diameter 1m, height 1m, centered at origin).
    /// @param sectors Number of circumference segments (default 32).
    /// @return A mesh containing a capped cylinder.
    static Mesh createCylinder(uint32_t sectors = 32);

    /// @brief Creates a capped cone mesh (base diameter 1m, height 1m, centered at origin).
    /// @param sectors Number of circumference segments (default 32).
    /// @param stacks Number of height segments on the side surface (default 4).
    /// @return A mesh containing a capped cone.
    static Mesh createCone(uint32_t sectors = 32, uint32_t stacks = 4);

    /// @brief Creates a wedge (triangular prism / ramp) mesh (1x1x1 bounding box).
    /// @return A mesh containing a wedge shape.
    static Mesh createWedge();

private:
    void cleanup();

    GLuint m_vao;  // Vertex Array Object
    GLuint m_vbo;  // Vertex Buffer Object
    GLuint m_ebo;  // Element Buffer Object (indices)
    uint32_t m_indexCount;
    AABB m_localBounds;  // Computed from vertex positions during upload()

    // Morph target GPU data
    GLuint m_morphSSBO = 0;
    int m_morphTargetCount = 0;
    int m_morphVertexCount = 0;
    uint64_t m_morphSet = 0;
    bool m_isSkinned = false;
    std::vector<std::string> m_morphTargetNames;
    std::vector<float> m_morphDefaultWeights;

    std::shared_ptr<const MeshRecipe> m_recipe;

    uint64_t m_contentId = 0;  ///< See getContentId()
};

} // namespace Vestige
