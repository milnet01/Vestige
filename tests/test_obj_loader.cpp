// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_obj_loader.cpp
/// @brief Unit tests for the ObjLoader (Wavefront OBJ parsing).
#include "utils/obj_loader.h"
#include "core/logger.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Vestige;

// =============================================================================
// Helper — write an OBJ string to a temporary file and return its path.
// =============================================================================

/// @brief RAII wrapper that creates a temp OBJ file and removes it on destruction.
class TempObjFile
{
public:
    explicit TempObjFile(const std::string& content)
    {
        // Portable unique temp file (no POSIX mkstemp/fdopen): the system temp
        // dir + pid + test name + a counter. The counter alone is unique only
        // within one process, and the suite runs as parallel shards (3D_E-0707),
        // where two processes both wrote vestige_test_1.obj and one removed it
        // under the other.
        namespace fs = std::filesystem;
        static std::atomic<unsigned> counter{0};
        m_path = (fs::temp_directory_path() /
                  ("vestige_test_" + Vestige::Testing::vestigeTestStamp() + "_"
                   + std::to_string(counter.fetch_add(1)) + ".obj"))
                     .string();
        std::ofstream f(m_path, std::ios::binary);
        EXPECT_TRUE(f.good()) << "Failed to create temp OBJ file";
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    ~TempObjFile()
    {
        if (!m_path.empty())
        {
            std::remove(m_path.c_str());
        }
    }

    const std::string& path() const { return m_path; }

private:
    std::string m_path;
};

// =============================================================================
// ObjLoaderTest — Triangle parsing
// =============================================================================

TEST(ObjLoaderTest, LoadSimpleTriangle)
{
    const std::string objData =
        "# Simple triangle\n"
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "vn 0.0 0.0 1.0\n"
        "vt 0.0 0.0\n"
        "vt 1.0 0.0\n"
        "vt 0.0 1.0\n"
        "f 1/1/1 2/2/1 3/3/1\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    // Slice 18 Ts1: the size pin was redundant with `SharedVerticesAreDeduplicated
    // ViaIndices` (which tests size when dedup actually matters) — for a fully
    // unique input it tests only the test fixture, not the loader. Keep here
    // as `ASSERT_EQ` so the next vertex-data checks have valid indices.
    ASSERT_EQ(vertices.size(), 3u);
    ASSERT_EQ(indices.size(), 3u);

    // Verify positions
    EXPECT_FLOAT_EQ(vertices[0].position.x, 0.0f);
    EXPECT_FLOAT_EQ(vertices[0].position.y, 0.0f);
    EXPECT_FLOAT_EQ(vertices[0].position.z, 0.0f);

    EXPECT_FLOAT_EQ(vertices[1].position.x, 1.0f);
    EXPECT_FLOAT_EQ(vertices[1].position.y, 0.0f);

    EXPECT_FLOAT_EQ(vertices[2].position.x, 0.0f);
    EXPECT_FLOAT_EQ(vertices[2].position.y, 1.0f);

    // Verify normal was applied
    for (size_t i = 0; i < 3; i++)
    {
        EXPECT_FLOAT_EQ(vertices[i].normal.z, 1.0f);
    }

    // Verify tex coords
    EXPECT_FLOAT_EQ(vertices[0].texCoord.x, 0.0f);
    EXPECT_FLOAT_EQ(vertices[1].texCoord.x, 1.0f);
    EXPECT_FLOAT_EQ(vertices[2].texCoord.y, 1.0f);
}

// =============================================================================
// ObjLoaderTest — Quad parsing (triangulated to 2 triangles)
// =============================================================================

TEST(ObjLoaderTest, LoadQuadTriangulatesCorrectly)
{
    const std::string objData =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 1.0 1.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "vn 0.0 0.0 1.0\n"
        "f 1//1 2//1 3//1 4//1\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    // A quad should be split into 2 triangles = 6 indices
    EXPECT_EQ(indices.size(), 6u);
    // 4 unique vertices (each corner has a unique pos/norm combination)
    EXPECT_EQ(vertices.size(), 4u);
}

// =============================================================================
// ObjLoaderTest — Missing normals / texcoords
// =============================================================================

TEST(ObjLoaderTest, HandlesPositionOnlyFaces)
{
    const std::string objData =
        "v -1.0 0.0 0.0\n"
        "v  1.0 0.0 0.0\n"
        "v  0.0 1.0 0.0\n"
        "f 1 2 3\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    EXPECT_EQ(vertices.size(), 3u);
    EXPECT_EQ(indices.size(), 3u);

    // Positions should still be correct
    EXPECT_FLOAT_EQ(vertices[0].position.x, -1.0f);
    EXPECT_FLOAT_EQ(vertices[1].position.x, 1.0f);
    EXPECT_FLOAT_EQ(vertices[2].position.y, 1.0f);
}

// 3D_E-0874 lane 22: a face with no vn kept a zero normal, so it lit black and
// calculateTangents normalised the zero vector into NaN tangents.
TEST(ObjLoaderTest, FacesWithoutNormalsGetFaceNormalAndFiniteTangents)
{
    const std::string objData =
        "v -1.0 0.0 0.0\n"
        "v  1.0 0.0 0.0\n"
        "v  0.0 1.0 0.0\n"
        "f 1 2 3\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    ASSERT_TRUE(ObjLoader::load(file.path(), vertices, indices));
    ASSERT_EQ(vertices.size(), 3u);

    for (const Vertex& v : vertices)
    {
        // Counter-clockwise in the XY plane: the face points along +Z.
        EXPECT_NEAR(v.normal.x, 0.0f, 1e-6f);
        EXPECT_NEAR(v.normal.y, 0.0f, 1e-6f);
        EXPECT_NEAR(v.normal.z, 1.0f, 1e-6f);
        for (int c = 0; c < 3; ++c)
        {
            EXPECT_TRUE(std::isfinite(v.tangent[c]));
            EXPECT_TRUE(std::isfinite(v.bitangent[c]));
        }
    }
}

// A file mixing faces with and without vn: the given normals are kept, and only
// the missing ones are generated.
TEST(ObjLoaderTest, GivenNormalsAreKeptWhenOtherFacesLackThem)
{
    const std::string objData =
        "v -1.0 0.0 0.0\n"
        "v  1.0 0.0 0.0\n"
        "v  0.0 1.0 0.0\n"
        "v  0.0 0.0 5.0\n"
        "vn 1.0 0.0 0.0\n"
        "f 1//1 2//1 3//1\n"
        "f 1 2 4\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    ASSERT_TRUE(ObjLoader::load(file.path(), vertices, indices));
    ASSERT_EQ(indices.size(), 6u);

    // First face: its own vn, untouched.
    for (size_t i = 0; i < 3; ++i)
    {
        EXPECT_FLOAT_EQ(vertices[indices[i]].normal.x, 1.0f);
    }
    // Second face (-1,0,0),(1,0,0),(0,0,5): counter-clockwise seen from -Y.
    for (size_t i = 3; i < 6; ++i)
    {
        const glm::vec3 n = vertices[indices[i]].normal;
        EXPECT_NEAR(n.x, 0.0f, 1e-6f);
        EXPECT_NEAR(n.y, -1.0f, 1e-6f);
        EXPECT_NEAR(n.z, 0.0f, 1e-6f);
    }
}

TEST(ObjLoaderTest, HandlesMissingTexCoordWithNormal)
{
    // Format: v//vn (texcoord skipped)
    const std::string objData =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "vn 0.0 0.0 1.0\n"
        "f 1//1 2//1 3//1\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    EXPECT_EQ(vertices.size(), 3u);

    // Normal should be set
    for (size_t i = 0; i < 3; i++)
    {
        EXPECT_FLOAT_EQ(vertices[i].normal.z, 1.0f);
    }

    // TexCoord should default to (0,0) since none were specified
    for (size_t i = 0; i < 3; i++)
    {
        EXPECT_FLOAT_EQ(vertices[i].texCoord.x, 0.0f);
        EXPECT_FLOAT_EQ(vertices[i].texCoord.y, 0.0f);
    }
}

// =============================================================================
// ObjLoaderTest — Empty and malformed input
// =============================================================================

// Slice 18 Ts4: the three zero-output cases (empty file, comments
// only, vertices but no faces) all pass via the same root: parser
// returns false when zero faces produce zero output. Collapsed into a
// single table-driven test.
TEST(ObjLoaderTest, ZeroFaceInputsReturnFalseAndProduceNoOutput)
{
    struct Case { const char* data; const char* name; };
    const Case cases[] = {
        { "",                                                "empty"             },
        { "# This is a comment\n# Another comment\n",        "comments-only"     },
        { "v 0.0 0.0 0.0\nv 1.0 0.0 0.0\nv 0.0 1.0 0.0\n",   "vertices-no-faces" },
    };
    for (const Case& c : cases)
    {
        TempObjFile file(c.data);
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        EXPECT_FALSE(ObjLoader::load(file.path(), vertices, indices)) << c.name;
        EXPECT_TRUE(vertices.empty()) << c.name;
        EXPECT_TRUE(indices.empty()) << c.name;
    }
}

TEST(ObjLoaderTest, NonExistentFileReturnsFalse)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load("/tmp/does_not_exist_12345.obj", vertices, indices);

    EXPECT_FALSE(result);
}

TEST(ObjLoaderTest, FaceWithTooFewVerticesIsSkipped)
{
    // A face line with only 2 vertices should be skipped.
    // Include a valid triangle so the file is not completely empty.
    const std::string objData =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 1 2\n"
        "f 1 2 3\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    // Only the valid triangle should produce geometry
    EXPECT_EQ(vertices.size(), 3u);
    EXPECT_EQ(indices.size(), 3u);
}

// Slice 18 Ts4: `VerticesOnlyNoFacesReturnsFalse` rolled into
// `ZeroFaceInputsReturnFalseAndProduceNoOutput` above.

// =============================================================================
// ObjLoaderTest — Vertex deduplication
// =============================================================================

TEST(ObjLoaderTest, SharedVerticesAreDeduplicatedViaIndices)
{
    // Two triangles sharing an edge (vertices 1 and 2).
    // With identical tex/norm, shared vertices should be deduplicated.
    const std::string objData =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "v 1.0 1.0 0.0\n"
        "vn 0.0 0.0 1.0\n"
        "f 1//1 2//1 3//1\n"
        "f 2//1 4//1 3//1\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    // 6 indices for 2 triangles
    EXPECT_EQ(indices.size(), 6u);
    // Vertices 2 and 3 appear in both faces with the same norm,
    // so they should be deduplicated: 4 unique vertices
    EXPECT_EQ(vertices.size(), 4u);
}

// =============================================================================
// ObjLoaderTest — Pentagon fan triangulation
// =============================================================================

TEST(ObjLoaderTest, PentagonTriangulatesIntoThreeTriangles)
{
    const std::string objData =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 1.5 1.0 0.0\n"
        "v 0.5 1.5 0.0\n"
        "v -0.5 1.0 0.0\n"
        "f 1 2 3 4 5\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    // A 5-sided polygon should fan-triangulate into 3 triangles = 9 indices
    EXPECT_EQ(indices.size(), 9u);
    EXPECT_EQ(vertices.size(), 5u);
}

// =============================================================================
// ObjLoaderTest — Miscellaneous OBJ directives are ignored
// =============================================================================

TEST(ObjLoaderTest, IgnoresUnknownDirectives)
{
    const std::string objData =
        "mtllib material.mtl\n"
        "o MyObject\n"
        "g group1\n"
        "s 1\n"
        "usemtl SomeMaterial\n"
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 1 2 3\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    EXPECT_EQ(vertices.size(), 3u);
    EXPECT_EQ(indices.size(), 3u);
}

// =============================================================================
// Wavefront OBJ spec, Appendix B: "If the value is negative it is an index
// relative to the last vertex in the vertex list. For example, -1 refers to
// the most recent vertex." Applies to v, vt, and vn index lists independently.
// =============================================================================

TEST(ObjLoaderTest, OBJSpec_AppendixB_NegativeIndicesResolveRelativeToCurrentListEnd)
{
    // Three positions; f -3 -2 -1 must resolve to positions 1, 2, 3
    // (i.e. the three most-recently-declared vertices, in order).
    const std::string objData =
        "v -1.0 0.0 0.0\n"
        "v  1.0 0.0 0.0\n"
        "v  0.0 1.0 0.0\n"
        "f -3 -2 -1\n";

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    ASSERT_EQ(vertices.size(), 3u);
    ASSERT_EQ(indices.size(), 3u);

    // Indices are listed in face order; with no dedup conflict they should be 0,1,2.
    EXPECT_FLOAT_EQ(vertices[indices[0]].position.x, -1.0f);
    EXPECT_FLOAT_EQ(vertices[indices[0]].position.y,  0.0f);

    EXPECT_FLOAT_EQ(vertices[indices[1]].position.x,  1.0f);
    EXPECT_FLOAT_EQ(vertices[indices[1]].position.y,  0.0f);

    EXPECT_FLOAT_EQ(vertices[indices[2]].position.x,  0.0f);
    EXPECT_FLOAT_EQ(vertices[indices[2]].position.y,  1.0f);
}

TEST(ObjLoaderTest, OBJSpec_AppendixB_NegativeIndicesAreRelativeAtParseTime)
{
    // Negative indices must resolve against the *current* end of the list at
    // face-parse time, not the final size. Here we interleave v and f lines:
    // the second face's -1 must mean v #4, not v #6.
    const std::string objData =
        "v 0.0 0.0 0.0\n"   // v #1
        "v 1.0 0.0 0.0\n"   // v #2
        "v 0.0 1.0 0.0\n"   // v #3
        "f -3 -2 -1\n"      // triangle of v#1, v#2, v#3
        "v 2.0 0.0 0.0\n"   // v #4
        "v 2.0 1.0 0.0\n"   // v #5
        "v 1.5 0.5 0.0\n"   // v #6
        "f -3 -2 -1\n";     // triangle of v#4, v#5, v#6 (must NOT wrap to v#4..v#6 via final size)

    TempObjFile file(objData);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    ASSERT_TRUE(result);
    ASSERT_EQ(indices.size(), 6u);

    // First triangle — v#1, v#2, v#3
    EXPECT_FLOAT_EQ(vertices[indices[0]].position.x, 0.0f);
    EXPECT_FLOAT_EQ(vertices[indices[1]].position.x, 1.0f);
    EXPECT_FLOAT_EQ(vertices[indices[2]].position.y, 1.0f);

    // Second triangle — v#4, v#5, v#6
    EXPECT_FLOAT_EQ(vertices[indices[3]].position.x, 2.0f);
    EXPECT_FLOAT_EQ(vertices[indices[3]].position.y, 0.0f);
    EXPECT_FLOAT_EQ(vertices[indices[4]].position.x, 2.0f);
    EXPECT_FLOAT_EQ(vertices[indices[4]].position.y, 1.0f);
    EXPECT_FLOAT_EQ(vertices[indices[5]].position.x, 1.5f);
    EXPECT_FLOAT_EQ(vertices[indices[5]].position.y, 0.5f);
}

// =============================================================================
// Resource-exhaustion hardening: per-line read cap (CWE-400 "Uncontrolled
// Resource Consumption"). Malicious or corrupt OBJ files with pathological
// single-line lengths must be rejected, not read into unbounded memory.
// Cap is 1 MiB (= 1048576 bytes); matches the engine's standard parser budget.
// =============================================================================

TEST(ObjLoaderTest, CWE_400_OverLongSingleLineIsRejected)
{
    // Build a file with one line exceeding 1 MiB. Use a comment line so the
    // test is not checking any specific directive semantics — only the
    // per-line read limit. 1.5 MiB of 'x' characters after '#'.
    constexpr size_t kOneMiB = 1024u * 1024u;
    constexpr size_t kOverSize = kOneMiB + (kOneMiB / 2);

    std::string payload;
    payload.reserve(kOverSize + 64);
    payload.push_back('#');
    payload.append(kOverSize, 'x');
    payload.push_back('\n');
    // Append an otherwise-valid triangle; without the cap this OBJ would load.
    payload.append(
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 1 2 3\n");

    TempObjFile file(payload);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool result = ObjLoader::load(file.path(), vertices, indices);

    EXPECT_FALSE(result);
    EXPECT_TRUE(vertices.empty());
    EXPECT_TRUE(indices.empty());
}

// A path whose size cannot be read (a directory here; a pipe or device in
// practice) is refused instead of read with no size limit (C-711).
TEST(ObjLoaderTest, UnreadableFileSizeIsRefused)
{
    Logger::clearEntries();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    const std::string dir = std::filesystem::temp_directory_path().string();

    EXPECT_FALSE(ObjLoader::load(dir, vertices, indices));

    // Windows gives a directory a size, so there it is refused at the open.
#ifdef _WIN32
    const std::string expected = "Failed to open";
#else
    const std::string expected = "Cannot read the size";
#endif
    bool sawError = false;
    for (const auto& e : Logger::getEntries())
    {
        if (e.level == LogLevel::Error && e.message.find(expected) != std::string::npos)
        {
            sawError = true;
        }
    }
    EXPECT_TRUE(sawError) << expected;
}

// =============================================================================
// ObjLoaderTest — damaged files (3D_E-1291)
// =============================================================================

static size_t warningsWith(const std::string& text)
{
    size_t count = 0;
    for (const LogEntry& entry : Logger::getEntries())
    {
        count += entry.level == LogLevel::Warning && entry.message.find(text) != std::string::npos;
    }
    return count;
}

TEST(ObjLoaderTest, FacesNamingAVertexNotYetDefinedAreLeftOutWithOneWarning)
{
    // Vertex 4, which comes only after the faces, vertex -9 and a word: each
    // used to become a corner at the origin.
    TempObjFile file("v 5 0 0\nv 6 0 0\nv 5 1 0\n"
                     "f 1 2 3\nf 1 2 4\nf 1 2 -9\nf 1 2 x\nf 1 2 3 9\nv 6 1 0\n");
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Logger::clearEntries();

    ASSERT_TRUE(ObjLoader::load(file.path(), vertices, indices));

    EXPECT_EQ(vertices.size(), 3u);
    EXPECT_EQ(indices.size(), 3u);
    EXPECT_EQ(warningsWith("4 faces that use a vertex not defined before the face"), 1u);
}

TEST(ObjLoaderTest, MissingTextureAndNormalIndicesKeepTheFace)
{
    TempObjFile file("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0.5 0.25\nvn 1 0 0\n"
                     "f +1/1/1 2/7/1 3/1/7\n");
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    ASSERT_TRUE(ObjLoader::load(file.path(), vertices, indices));

    ASSERT_EQ(vertices.size(), 3u);
    EXPECT_EQ(vertices[0].texCoord, glm::vec2(0.5f, 0.25f));
    EXPECT_EQ(vertices[1].texCoord, glm::vec2(0.0f));
    EXPECT_EQ(vertices[1].normal, glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(vertices[2].normal, glm::vec3(0.0f, 0.0f, 1.0f)) << "worked out from the face";
}

// 3D_E-1606.
TEST(ObjLoaderTest, ALineEndingInABackslashGoesOnToTheNext)
{
    // Unix and Windows line ends, a continued vertex, and a comment that only
    // looks continued.
    TempObjFile file("# C:\\models\\\nv 0 0 0\nv 1 \\\n0 0\nv 1 1 0\nv 0 1 0\n"
                     "f 1 2 \\\r\n3 \\\n4\n");
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Logger::clearEntries();

    ASSERT_TRUE(ObjLoader::load(file.path(), vertices, indices));

    ASSERT_EQ(vertices.size(), 4u);
    EXPECT_EQ(indices.size(), 6u);
    EXPECT_EQ(vertices[1].position, glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(vertices[3].position, glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_EQ(warningsWith("OBJ"), 0u);

    // A backslash that ends the file, and a continued line past the cap.
    TempObjFile last("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3 \\");
    EXPECT_TRUE(ObjLoader::load(last.path(), vertices, indices));
    const std::string half(600u * 1024u, ' ');
    TempObjFile tooLong("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3" + half + "\\\n" + half + "\n");
    EXPECT_FALSE(ObjLoader::load(tooLong.path(), vertices, indices));
}

TEST(ObjLoaderTest, AFilePastTheVertexOrIndexLimitIsRefused)
{
    // Four vertices and six indices, from the last line of the file.
    TempObjFile file("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n");
    // Five texture coordinates and no faces before the last line.
    TempObjFile list("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0\nvt 0\nvt 0\nvt 0\nvt 0\nf 1 2 3\n");
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    EXPECT_TRUE(ObjLoader::load(file.path(), vertices, indices, ObjLoadLimits{4, 6}));
    EXPECT_FALSE(ObjLoader::load(file.path(), vertices, indices, ObjLoadLimits{3, 6}));
    EXPECT_TRUE(vertices.empty());
    EXPECT_FALSE(ObjLoader::load(file.path(), vertices, indices, ObjLoadLimits{4, 5}));
    EXPECT_TRUE(ObjLoader::load(list.path(), vertices, indices, ObjLoadLimits{4, 5}));
    EXPECT_FALSE(ObjLoader::load(list.path(), vertices, indices, ObjLoadLimits{4, 4}));
}

TEST(ObjLoaderTest, ShortVertexLinesReadTheRestAsZeroWithOneWarning)
{
    TempObjFile file("v 7 8 9\nv 1\nv 2 3\nvn 0 0 1\nvn 1\nf 1//1 2//2 3//1\n");
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Logger::clearEntries();

    ASSERT_TRUE(ObjLoader::load(file.path(), vertices, indices));

    ASSERT_EQ(vertices.size(), 3u);
    EXPECT_EQ(vertices[1].position, glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(vertices[1].normal, glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(vertices[2].position, glm::vec3(2.0f, 3.0f, 0.0f));
    EXPECT_EQ(warningsWith("3 v or vn lines"), 1u);
}
