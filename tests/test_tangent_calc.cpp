// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_tangent_calc.cpp
/// @brief Unit tests for tangent/bitangent calculation (normal mapping support).
#include "renderer/mesh.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/epsilon.hpp>

#include <cmath>

using namespace Vestige;

/// Helper: creates a simple right triangle in the XY plane with known UVs.
static void createSimpleTriangle(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices)
{
    vertices.clear();
    indices.clear();

    Vertex v0 = {};
    v0.position = glm::vec3(0.0f, 0.0f, 0.0f);
    v0.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v0.texCoord = glm::vec2(0.0f, 0.0f);

    Vertex v1 = {};
    v1.position = glm::vec3(1.0f, 0.0f, 0.0f);
    v1.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v1.texCoord = glm::vec2(1.0f, 0.0f);

    Vertex v2 = {};
    v2.position = glm::vec3(0.0f, 1.0f, 0.0f);
    v2.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v2.texCoord = glm::vec2(0.0f, 1.0f);

    vertices = {v0, v1, v2};
    indices = {0, 1, 2};
}

TEST(TangentCalcTest, TangentIsOrthogonalToNormal)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    createSimpleTriangle(vertices, indices);

    calculateTangents(vertices, indices);

    for (const auto& v : vertices)
    {
        float dot = glm::dot(v.tangent, v.normal);
        EXPECT_NEAR(dot, 0.0f, 1e-4f) << "Tangent should be orthogonal to normal";
    }
}

TEST(TangentCalcTest, BitangentIsOrthogonalToNormal)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    createSimpleTriangle(vertices, indices);

    calculateTangents(vertices, indices);

    for (const auto& v : vertices)
    {
        float dot = glm::dot(v.bitangent, v.normal);
        EXPECT_NEAR(dot, 0.0f, 1e-4f) << "Bitangent should be orthogonal to normal";
    }
}

TEST(TangentCalcTest, TangentIsOrthogonalToBitangent)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    createSimpleTriangle(vertices, indices);

    calculateTangents(vertices, indices);

    for (const auto& v : vertices)
    {
        float dot = glm::dot(v.tangent, v.bitangent);
        EXPECT_NEAR(dot, 0.0f, 1e-4f) << "Tangent should be orthogonal to bitangent";
    }
}

TEST(TangentCalcTest, TangentsAreNormalized)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    createSimpleTriangle(vertices, indices);

    calculateTangents(vertices, indices);

    for (const auto& v : vertices)
    {
        EXPECT_NEAR(glm::length(v.tangent), 1.0f, 1e-4f) << "Tangent should be unit length";
        EXPECT_NEAR(glm::length(v.bitangent), 1.0f, 1e-4f) << "Bitangent should be unit length";
    }
}

TEST(TangentCalcTest, CorrectDirection)
{
    // For a triangle in the XY plane with standard UV mapping,
    // tangent should align with +X (U direction) and bitangent with +Y (V direction)
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    createSimpleTriangle(vertices, indices);

    calculateTangents(vertices, indices);

    glm::vec3 expectedTangent(1.0f, 0.0f, 0.0f);
    glm::vec3 expectedBitangent(0.0f, 1.0f, 0.0f);

    for (const auto& v : vertices)
    {
        EXPECT_NEAR(glm::dot(v.tangent, expectedTangent), 1.0f, 1e-4f)
            << "Tangent should point along +X for standard UV mapping";
        EXPECT_NEAR(glm::dot(v.bitangent, expectedBitangent), 1.0f, 1e-4f)
            << "Bitangent should point along +Y for standard UV mapping";
    }
}

TEST(TangentCalcTest, DegenerateUVsFallback)
{
    // All vertices have the same UV — degenerate case
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    Vertex v0 = {};
    v0.position = glm::vec3(0.0f, 0.0f, 0.0f);
    v0.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v0.texCoord = glm::vec2(0.5f, 0.5f);

    Vertex v1 = v0;
    v1.position = glm::vec3(1.0f, 0.0f, 0.0f);

    Vertex v2 = v0;
    v2.position = glm::vec3(0.0f, 1.0f, 0.0f);

    vertices = {v0, v1, v2};
    indices = {0, 1, 2};

    calculateTangents(vertices, indices);

    // Should produce valid (non-zero, normalized) tangent/bitangent even with degenerate UVs
    for (const auto& v : vertices)
    {
        float tLen = glm::length(v.tangent);
        float bLen = glm::length(v.bitangent);
        EXPECT_GT(tLen, 0.5f) << "Tangent should be non-zero for degenerate UVs";
        EXPECT_GT(bLen, 0.5f) << "Bitangent should be non-zero for degenerate UVs";
    }
}

TEST(TangentCalcTest, EmptyMeshDoesNotCrash)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    EXPECT_NO_THROW(calculateTangents(vertices, indices));
}

TEST(TangentCalcTest, ZeroTangentAndZeroNormalStayFinite_C074)
{
    // Vertex 0 is unreferenced (zero tangent); vertex 1 has a zero normal.
    Vertex a = {};
    a.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    Vertex b = {};
    b.normal = glm::vec3(0.0f);
    std::vector<Vertex> vertices = {a, b};
    std::vector<uint32_t> indices;

    calculateTangents(vertices, indices);

    for (const auto& v : vertices)
    {
        EXPECT_TRUE(std::isfinite(v.tangent.x + v.tangent.y + v.tangent.z));
        EXPECT_TRUE(std::isfinite(v.bitangent.x + v.bitangent.y + v.bitangent.z));
        EXPECT_NEAR(glm::length(v.tangent), 1.0f, 1e-4f);
    }
    EXPECT_NEAR(glm::dot(vertices[0].tangent, a.normal), 0.0f, 1e-4f);

    // Triangle A: all UVs equal (degenerate) and a zero normal on its first vertex.
    // Triangle B: a normal along +X, parallel to the accumulated +X tangent.
    std::vector<Vertex> mesh;
    createSimpleTriangle(mesh, indices);
    for (auto& v : mesh)
    {
        v.texCoord = glm::vec2(0.5f);
    }
    mesh[0].normal = glm::vec3(0.0f);
    std::vector<Vertex> triB;
    std::vector<uint32_t> idxB;
    createSimpleTriangle(triB, idxB);
    triB[0].normal = glm::vec3(1.0f, 0.0f, 0.0f);
    mesh.insert(mesh.end(), triB.begin(), triB.end());
    indices = {0, 1, 2, 3, 4, 5};

    calculateTangents(mesh, indices);

    for (const auto& v : mesh)
    {
        for (int i = 0; i < 3; ++i)
        {
            EXPECT_TRUE(std::isfinite(v.tangent[i]));
            EXPECT_TRUE(std::isfinite(v.bitangent[i]));
        }
        EXPECT_NEAR(glm::length(v.tangent), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::length(v.bitangent), 1.0f, 1e-4f);
    }
}

TEST(TangentCalcTest, ADenseMeshGetsItsTangentsFromItsUVs_1648)
{
    // One quad of a 1024 x 1024 grid over the whole texture, U along +X. An
    // unusable UV gives this normal a tangent along +Y.
    constexpr float STEP = 1.0f / 1023.0f;
    std::vector<Vertex> vertices(4);
    for (int i = 0; i < 4; ++i)
    {
        const glm::vec2 uv(0.5f + STEP * static_cast<float>(i % 2),
                           0.5f + STEP * static_cast<float>(i / 2));
        vertices[static_cast<size_t>(i)].position = glm::vec3(uv, 0.0f);
        vertices[static_cast<size_t>(i)].normal = glm::vec3(0.0f, 0.0f, 1.0f);
        vertices[static_cast<size_t>(i)].texCoord = uv;
    }
    calculateTangents(vertices, {0, 1, 3, 0, 3, 2});

    for (const Vertex& v : vertices)
    {
        EXPECT_GT(glm::dot(v.tangent, glm::vec3(1.0f, 0.0f, 0.0f)), 0.999f);
        EXPECT_GT(glm::dot(v.bitangent, glm::vec3(0.0f, 1.0f, 0.0f)), 0.999f);
    }
}

TEST(TangentCalcTest, UVsInOneLineStillGetTheDefaultTangent_1648)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    createSimpleTriangle(vertices, indices);
    // On one line but for float rounding.
    vertices[0].texCoord = glm::vec2(0.1f, 0.1f);
    vertices[1].texCoord = glm::vec2(0.4f, 0.4f);
    vertices[2].texCoord = glm::vec2(0.7f, std::nextafter(0.7f, 1.0f));
    std::vector<Vertex> sameUV = vertices;
    for (Vertex& v : sameUV) v.texCoord = glm::vec2(0.5f);

    calculateTangents(vertices, indices);
    calculateTangents(sameUV, indices);
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        EXPECT_EQ(vertices[i].tangent, sameUV[i].tangent);
    }
}
