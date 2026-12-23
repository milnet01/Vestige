// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_fracture.cpp
/// @brief Fracture cell geometry and the cutting of a mesh into pieces (review
/// 2026-12-03 batch 10: C-180, C-238, C-239, C-235, C-465).

#include "physics/breakable_component.h"
#include "physics/fracture.h"
#include "physics/fracture_pieces.h"

#include <gtest/gtest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>

using namespace Vestige;

namespace
{

// Cube of the given edge length centred at the origin, faces wound outward.
void makeUnitCube(std::vector<glm::vec3>& positions, std::vector<uint32_t>& indices,
                  float size = 1.0f)
{
    positions = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
        {0.5f,  0.5f, -0.5f}, {-0.5f,  0.5f, -0.5f},
        {-0.5f, -0.5f,  0.5f}, {0.5f, -0.5f,  0.5f},
        {0.5f,  0.5f,  0.5f}, {-0.5f,  0.5f,  0.5f}
    };
    indices = {
        0, 2, 1,  0, 3, 2,
        4, 5, 6,  4, 6, 7,
        0, 4, 7,  0, 7, 3,
        1, 2, 6,  1, 6, 5,
        3, 7, 6,  3, 6, 2,
        0, 1, 5,  0, 5, 4
    };
    for (glm::vec3& p : positions)
    {
        p *= size;
    }
}

// Octahedron |x| + |y| + |z| <= 1: a convex mesh that is not its bounding box.
void makeOctahedron(std::vector<glm::vec3>& positions, std::vector<uint32_t>& indices)
{
    positions = {
        {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
    };
    indices = {
        0, 2, 4,  2, 1, 4,  1, 3, 4,  3, 0, 4,
        2, 0, 5,  1, 2, 5,  3, 1, 5,  0, 3, 5
    };
}

std::vector<Vertex> verticesAt(const std::vector<glm::vec3>& positions)
{
    std::vector<Vertex> vertices(positions.size());
    for (size_t i = 0; i < positions.size(); ++i)
    {
        vertices[i].position = positions[i];
        vertices[i].normal = glm::normalize(positions[i]);
        vertices[i].color = glm::vec3(1.0f);
    }
    return vertices;
}

// Signed: positive when the triangles are wound outward.
float outwardVolume(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices)
{
    float volume = 0.0f;
    for (size_t t = 0; t + 2 < indices.size(); t += 3)
    {
        volume += glm::dot(vertices[indices[t]].position,
                           glm::cross(vertices[indices[t + 1]].position,
                                      vertices[indices[t + 2]].position)) / 6.0f;
    }
    return volume;
}

// Welds positions closer than 1e-4 so shared corners count once.
std::vector<int> weld(const std::vector<glm::vec3>& positions, size_t& uniqueCount,
                      float epsilon = 1e-4f)
{
    std::vector<glm::vec3> unique;
    std::vector<int> remap(positions.size(), -1);
    for (size_t i = 0; i < positions.size(); ++i)
    {
        for (size_t u = 0; u < unique.size(); ++u)
        {
            if (glm::distance(unique[u], positions[i]) < epsilon)
            {
                remap[i] = static_cast<int>(u);
                break;
            }
        }
        if (remap[i] < 0)
        {
            remap[i] = static_cast<int>(unique.size());
            unique.push_back(positions[i]);
        }
    }
    uniqueCount = unique.size();
    return remap;
}

// A closed surface uses every (welded) edge in exactly two triangles.
bool isWatertight(const FractureFragment& fragment, float weldEpsilon = 1e-4f)
{
    size_t uniqueCount = 0;
    std::vector<int> remap = weld(fragment.positions, uniqueCount, weldEpsilon);
    std::map<std::pair<int, int>, int> edgeUses;
    for (size_t t = 0; t + 2 < fragment.indices.size(); t += 3)
    {
        for (int e = 0; e < 3; ++e)
        {
            int a = remap[fragment.indices[t + static_cast<size_t>(e)]];
            int b = remap[fragment.indices[t + static_cast<size_t>((e + 1) % 3)]];
            if (a == b)
            {
                return false;  // a degenerate triangle is not a closed surface either
            }
            ++edgeUses[{std::min(a, b), std::max(a, b)}];
        }
    }
    for (const auto& [edge, uses] : edgeUses)
    {
        if (uses != 2)
        {
            return false;
        }
    }
    return !edgeUses.empty();
}

} // namespace

namespace
{

// A Voronoi cell of a cube cut by n-1 bisectors is a convex polyhedron with
// at most F = (n-1) + 6 faces, so at most 2F - 4 corners; its surface is
// closed and the cells fill the cube.
void expectClosedConvexCells(int fragmentCount, float size = 1.0f)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    makeUnitCube(positions, indices, size);
    const float weldEpsilon = 1e-4f * size;

    const size_t maxCorners = 2 * static_cast<size_t>((fragmentCount - 1) + 6) - 4;

    for (uint32_t seed : {1u, 7u, 42u, 99u})
    {
        auto result = Fracture::fractureConvex(
            positions, indices, fragmentCount, glm::vec3(0.2f, 0.1f, 0.0f) * size, seed);
        ASSERT_TRUE(result.success) << "seed " << seed;

        float totalVolume = 0.0f;
        for (size_t f = 0; f < result.fragments.size(); ++f)
        {
            const FractureFragment& fragment = result.fragments[f];
            size_t corners = 0;
            weld(fragment.positions, corners, weldEpsilon);
            EXPECT_LE(corners, maxCorners) << "seed " << seed << " fragment " << f;
            EXPECT_TRUE(isWatertight(fragment, weldEpsilon)) << "seed " << seed << " fragment " << f;
            EXPECT_GT(Fracture::computeVolume(fragment.positions, fragment.indices), 0.0f)
                << "seed " << seed << " fragment " << f << " is wound inward";
            totalVolume += fragment.volume;
        }
        const float volume = size * size * size;
        EXPECT_NEAR(totalVolume, volume, 1e-3f * volume) << "seed " << seed;
    }
}

} // namespace

// Second review lane 2026-12-17 (F2): the clip's tolerances were absolute
// (1e-5), too coarse for a tiny mesh and too fine for a large one, and a
// fragment needed a volume of 1e-4, so a 1 cm cube made no fragments.
TEST(FracturePolyhedron, LargeAndTinyMeshesMakeClosedCells_F2)
{
    expectClosedConvexCells(8, 100.0f);
    expectClosedConvexCells(8, 0.01f);
}

// F1: a face plane was taken from any triangle with a cross product over
// 1e-8, so a near-straight sliver gave a plane tilted by rounding: isConvex
// refused a convex mesh and the fracture cut off part of it. The sliver here
// lies on the cube's top edge, its middle corner 1e-7 inside.
TEST(FracturePolyhedron, SliverTriangleIsNotAFacePlane_F1)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    makeUnitCube(positions, indices);
    const uint32_t a = static_cast<uint32_t>(positions.size());
    positions.push_back(glm::vec3(-0.5f, 0.5f, 0.5f));
    positions.push_back(glm::vec3(0.0f, 0.5f - 1e-7f, 0.5f - 1e-6f));
    positions.push_back(glm::vec3(0.5f, 0.5f, 0.5f));
    indices.insert(indices.end(), {a, a + 1, a + 2});

    EXPECT_TRUE(Fracture::isConvex(positions, indices)) << "a convex mesh was refused";
    auto result = Fracture::fractureConvex(positions, indices, 4, glm::vec3(0.0f), 5);
    ASSERT_TRUE(result.success);
    float totalVolume = 0.0f;
    for (const FractureFragment& fragment : result.fragments)
    {
        totalVolume += fragment.volume;
    }
    EXPECT_NEAR(totalVolume, 1.0f, 1e-3f) << "the sliver's plane cut the cube";
}

// C-180 / C-238: on the old code even three fragments failed here, through
// both faults at once: the point-cloud clip left 38-97 corners per cell where
// 12 is the most a cell can have, and the face search, which only looked at
// triples among the first 30 points, left holes.
TEST(FracturePolyhedron, SmallFractureMakesClosedCells_C180_C238)
{
    expectClosedConvexCells(3);
}

// C-180: the clip treated each cell as a point cloud, adding a point for every
// pair across the plane, so points grew roughly quadratically per cut (eight
// fragments ran for over ten minutes). Clipping the polyhedron's faces keeps
// only real corners.
TEST(FracturePolyhedron, DefaultFractureMakesClosedCells_C180)
{
    expectClosedConvexCells(8);
}

// C-239: every face was flagged interior, including faces on the original
// surface. Only a face made by a cut between two cells is interior.
TEST(FracturePolyhedron, OnlyCutFacesAreInterior_C239)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    makeUnitCube(positions, indices);

    auto result = Fracture::fractureConvex(positions, indices, 3, glm::vec3(0.0f), 42);
    ASSERT_TRUE(result.success);

    int surfaceTriangles = 0;
    int cutTriangles = 0;
    for (const FractureFragment& fragment : result.fragments)
    {
        ASSERT_EQ(fragment.isInteriorFace.size(), fragment.indices.size());
        for (size_t t = 0; t + 2 < fragment.indices.size(); t += 3)
        {
            // On the cube's surface when all three corners share one face plane.
            bool onSurface = false;
            for (int axis = 0; axis < 3; ++axis)
            {
                for (float side : {-0.5f, 0.5f})
                {
                    bool all = true;
                    for (size_t k = 0; k < 3; ++k)
                    {
                        const glm::vec3& p = fragment.positions[fragment.indices[t + k]];
                        // 2e-3: a face left on the cell box (grown by 1 mm) is surface too.
                        all = all && std::abs(p[axis] - side) < 2e-3f;
                    }
                    onSurface = onSurface || all;
                }
            }
            (onSurface ? surfaceTriangles : cutTriangles)++;
            EXPECT_EQ(static_cast<bool>(fragment.isInteriorFace[t]), !onSurface)
                << "triangle " << t / 3 << (onSurface ? " on the surface is flagged interior"
                                                      : " made by a cut is not flagged interior");
        }
    }
    EXPECT_GT(surfaceTriangles, 0);
    EXPECT_GT(cutTriangles, 0);
}

// fractureConvex fractures the mesh, not its bounding box: pieces of an
// octahedron stay inside it and add up to its volume (4/3).
TEST(FracturePolyhedron, FragmentsStayInsideTheMesh)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    makeOctahedron(positions, indices);

    auto result = Fracture::fractureConvex(positions, indices, 3, glm::vec3(0.0f), 3);
    ASSERT_TRUE(result.success);

    float totalVolume = 0.0f;
    for (const FractureFragment& fragment : result.fragments)
    {
        for (const glm::vec3& p : fragment.positions)
        {
            EXPECT_LE(std::abs(p.x) + std::abs(p.y) + std::abs(p.z), 1.0f + 1e-4f);
        }
        totalVolume += fragment.volume;
    }
    EXPECT_NEAR(totalVolume, 4.0f / 3.0f, 1e-3f);
}

// Review lane 2026-12-17: seeds clamped onto the same point skipped each
// other's bisector, so their cells overlapped and the pieces held more
// volume than the mesh. Repeated seeds now make one cell.
TEST(FracturePolyhedron, RepeatedSeedsDoNotOverlap)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    makeUnitCube(positions, indices);
    AABB bounds;
    bounds.min = glm::vec3(-0.5f);
    bounds.max = glm::vec3(0.5f);

    // An impact far outside the corner clamps every seed whose random offset
    // points outward on all three axes onto that corner. Find a seed value
    // that repeats a point.
    const glm::vec3 impact(5.0f);
    const int fragmentCount = 20;
    uint32_t repeating = 0;
    bool found = false;
    for (uint32_t s = 0; s < 200 && !found; ++s)
    {
        auto seeds = Fracture::generateSeeds(bounds, fragmentCount, impact, s);
        for (size_t i = 0; i < seeds.size() && !found; ++i)
        {
            for (size_t j = i + 1; j < seeds.size() && !found; ++j)
            {
                if (glm::distance(seeds[i], seeds[j]) < 1e-4f)
                {
                    repeating = s;
                    found = true;
                }
            }
        }
    }
    ASSERT_TRUE(found) << "no seed value repeats a point";

    auto result = Fracture::fractureConvex(positions, indices, fragmentCount, impact, repeating);
    ASSERT_TRUE(result.success);
    float totalVolume = 0.0f;
    for (const FractureFragment& fragment : result.fragments)
    {
        totalVolume += fragment.volume;
    }
    EXPECT_NEAR(totalVolume, 1.0f, 1e-3f) << "cells overlap";
}

// C-235: a hit was not compared with breakImpulse.
TEST(BreakableFracture, ImpulseBelowTheThresholdDoesNotBreak_C235)
{
    BreakableComponent comp;
    comp.breakImpulse = 50.0f;
    EXPECT_FALSE(comp.breaksUnder(10.0f));
    EXPECT_FALSE(comp.breaksUnder(std::numeric_limits<float>::quiet_NaN()));
    EXPECT_TRUE(comp.breaksUnder(50.0f));
}

// C-465: std::hash<float> differs between standard libraries, so the seed
// differed between the Linux and Windows builds. It is FNV-1a over the float
// bit patterns (+0 and -0 alike), so this value holds on every platform.
TEST(BreakableFracture, SeedIsAFixedHashOfTheVertexBits_C465)
{
    EXPECT_EQ(fractureSeed({{0.0f, 0.0f, 0.0f}, {1.0f, -2.0f, 0.5f}}), 1375456453u);
    EXPECT_EQ(fractureSeed({{-0.0f, 0.0f, 0.0f}, {1.0f, -2.0f, 0.5f}}), 1375456453u);
}

// Review lane 2026-12-17: fractureConvex cuts a concave mesh down to the
// intersection of its faces' half-spaces, so a concave mesh is refused.
TEST(FracturePieces, SaysWhyAMeshCannotBeCut)
{
    std::vector<glm::vec3> positions;
    FractureSource source;
    EXPECT_EQ(cutIntoPieces(source).status, FractureStatus::NoMesh);

    makeOctahedron(positions, source.indices);
    source.vertices = verticesAt(positions);
    EXPECT_EQ(cutIntoPieces(source).status, FractureStatus::Ready);

    source.vertices[0].position = glm::vec3(-0.5f, 0.0f, 0.0f);  // push the +x tip in: a dent
    const FracturePieces dented = cutIntoPieces(source);
    EXPECT_EQ(dented.status, FractureStatus::NotConvex);
    EXPECT_TRUE(dented.pieces.empty());

    source.vertices = verticesAt(positions);
    source.linear = glm::mat3(glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 1.0f)));
    EXPECT_EQ(cutIntoPieces(source).status, FractureStatus::TooThin);

    source.linear = glm::mat3(1.0f);
    source.indices.resize(3 * (MAX_FRACTURE_TRIANGLES + 1), 0);
    EXPECT_EQ(cutIntoPieces(source).status, FractureStatus::TooManyTriangles);
}

// The pieces are the object at its real size: a cube scaled to 2 x 1 x 1 m
// (mirrored, which flips the winding) gives 2 cubic metres, wound outward.
TEST(FracturePieces, PiecesFillTheScaledObject)
{
    std::vector<glm::vec3> positions;
    FractureSource source;
    makeUnitCube(positions, source.indices);
    source.vertices = verticesAt(positions);
    source.linear = glm::mat3(glm::scale(glm::mat4(1.0f), glm::vec3(-2.0f, 1.0f, 1.0f)));

    const FracturePieces cut = cutIntoPieces(source);
    ASSERT_EQ(cut.status, FractureStatus::Ready);
    float volume = 0.0f;
    glm::vec3 low(1e9f);
    glm::vec3 high(-1e9f);
    for (const FracturePiece& piece : cut.pieces)
    {
        volume += piece.volume;
        EXPECT_GT(outwardVolume(piece.vertices, piece.indices), 0.0f) << "wound inward";
        EXPECT_TRUE(piece.insideIndices.empty());
        for (const Vertex& v : piece.vertices)
        {
            low = glm::min(low, piece.centroid + v.position);
            high = glm::max(high, piece.centroid + v.position);
        }
    }
    EXPECT_NEAR(volume, 2.0f, 1e-2f);
    EXPECT_NEAR(glm::distance(low, glm::vec3(-1.0f, -0.5f, -0.5f)), 0.0f, 1e-2f);
    EXPECT_NEAR(glm::distance(high, glm::vec3(1.0f, 0.5f, 0.5f)), 0.0f, 1e-2f);
}

// Modelling tools often leave a mesh far from its origin. Volumes summed from an
// origin 1000 m away are lost in single precision.
TEST(FracturePieces, AMeshFarFromItsOriginIsCutTheSame)
{
    std::vector<glm::vec3> positions;
    FractureSource source;
    makeUnitCube(positions, source.indices);
    source.vertices = verticesAt(positions);
    const FracturePieces here = cutIntoPieces(source);
    ASSERT_EQ(here.status, FractureStatus::Ready);

    const glm::vec3 offset(1000.0f, -1000.0f, 1000.0f);
    for (Vertex& vertex : source.vertices)
    {
        vertex.position += offset;
    }
    const FracturePieces away = cutIntoPieces(source);
    ASSERT_EQ(away.status, FractureStatus::Ready);
    ASSERT_EQ(away.pieces.size(), here.pieces.size());
    for (std::size_t i = 0; i < away.pieces.size(); ++i)
    {
        EXPECT_NEAR(away.pieces[i].volume, here.pieces[i].volume, 1e-4f) << "piece " << i;
        EXPECT_NEAR(glm::distance(away.pieces[i].centroid - offset, here.pieces[i].centroid), 0.0f,
                    1e-3f)
            << "piece " << i;
    }
}

// With a separate inside, the two meshes of a piece share out its surface:
// the inside one holds only cut faces, which are within the cube.
TEST(FracturePieces, CutFacesGoInTheirOwnMesh)
{
    std::vector<glm::vec3> positions;
    FractureSource source;
    makeUnitCube(positions, source.indices);
    source.vertices = verticesAt(positions);
    const FracturePieces whole = cutIntoPieces(source);
    source.separateInside = true;
    const FracturePieces split = cutIntoPieces(source);
    ASSERT_EQ(split.status, FractureStatus::Ready);
    ASSERT_EQ(split.pieces.size(), whole.pieces.size());
    for (std::size_t i = 0; i < split.pieces.size(); ++i)
    {
        const FracturePiece& piece = split.pieces[i];
        EXPECT_FALSE(piece.insideIndices.empty());
        EXPECT_EQ(piece.indices.size() + piece.insideIndices.size(),
                  whole.pieces[i].indices.size());
        for (std::size_t t = 0; t + 2 < piece.insideIndices.size(); t += 3)
        {
            glm::vec3 middle = piece.centroid;
            for (std::size_t k = 0; k < 3; ++k)
            {
                middle += piece.insideVertices[piece.insideIndices[t + k]].position / 3.0f;
            }
            const glm::vec3 size = glm::abs(middle);
            EXPECT_LT(std::max({size.x, size.y, size.z}), 0.499f)
                << "an outer face is in the inside mesh";
        }
    }
}
