// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file obj_loader.cpp
/// @brief OBJ file loader implementation.
#include "utils/obj_loader.h"
#include "profiler/run_inputs.h"
#include "core/logger.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace Vestige
{

/// @brief Hash function for vertex deduplication.
struct VertexKey
{
    int posIndex;
    int texIndex;
    int normIndex;

    bool operator==(const VertexKey& other) const
    {
        return posIndex == other.posIndex
            && texIndex == other.texIndex
            && normIndex == other.normIndex;
    }
};

struct VertexKeyHash
{
    size_t operator()(const VertexKey& key) const
    {
        // Phase 10.9 Slice 5 D6: boost::hash_combine-style combiner.
        // The previous `h1 ^ (h2 << 16) ^ (h3 << 32)` was undefined
        // behaviour on 32-bit `size_t` (the `<< 32` shift exceeds the
        // type's bit width), and even on 64-bit it wasted entropy by
        // overlapping the three hash bits in only the top 16 / 32 bits.
        // The combiner below is the canonical Boost formula:
        //
        //   seed ^= h + 0x9e3779b9 + (seed << 6) + (seed >> 2);
        //
        // 0x9e3779b9 is the fractional part of the golden ratio scaled
        // to 32 bits — the standard mixing constant used because it
        // distributes input entropy across all output bits.
        auto combine = [](size_t seed, size_t h) {
            return seed ^ (h + 0x9e3779b9u + (seed << 6) + (seed >> 2));
        };
        size_t seed = std::hash<int>()(key.posIndex);
        seed = combine(seed, std::hash<int>()(key.texIndex));
        seed = combine(seed, std::hash<int>()(key.normIndex));
        return seed;
    }
};

// Per-line read cap — rejects malformed / adversarial OBJs that would otherwise
// grow a single std::string unboundedly. CWE-400 Uncontrolled Resource Consumption.
static constexpr size_t kMaxLineBytes = 1024u * 1024u;  // 1 MiB

enum class LineStatus { Ok, Eof, TooLong };

static LineStatus readBoundedLine(std::istream& in, std::string& line, size_t maxBytes)
{
    line.clear();
    int ch = in.get();
    if (ch == std::char_traits<char>::eof())
    {
        return LineStatus::Eof;
    }
    do
    {
        if (ch == '\n')
        {
            return LineStatus::Ok;
        }
        if (line.size() >= maxBytes)
        {
            return LineStatus::TooLong;
        }
        line.push_back(static_cast<char>(ch));
    } while ((ch = in.get()) != std::char_traits<char>::eof());
    return LineStatus::Ok;  // final line without trailing newline
}

/// @brief Resolves an OBJ index string to a 0-based array index.
/// Per Wavefront OBJ spec Appendix B: positive values are 1-based; negative
/// values are relative to the current end of the list at face-parse time
/// (e.g. -1 is the most recent vertex). Zero and malformed input → -1 (invalid).
static int resolveObjIndex(const std::string& s, size_t listSize)
{
    if (s.empty())
    {
        return -1;
    }
    int raw = 0;
    try
    {
        raw = std::stoi(s);
    }
    catch (const std::exception&)
    {
        return -1;
    }
    if (raw > 0)
    {
        return raw - 1;
    }
    if (raw < 0)
    {
        return static_cast<int>(listSize) + raw;
    }
    return -1;
}

/// @brief Parses a face vertex token like "1/2/3", "1//3", "1", or "-3/-2/-1".
static VertexKey parseFaceVertex(const std::string& token,
                                 size_t numPositions,
                                 size_t numTexCoords,
                                 size_t numNormals)
{
    VertexKey key = {-1, -1, -1};

    std::istringstream stream(token);
    std::string part;

    if (std::getline(stream, part, '/'))
    {
        key.posIndex = resolveObjIndex(part, numPositions);
    }
    if (std::getline(stream, part, '/'))
    {
        key.texIndex = resolveObjIndex(part, numTexCoords);
    }
    if (std::getline(stream, part, '/'))
    {
        key.normIndex = resolveObjIndex(part, numNormals);
    }

    return key;
}

/// @brief Gives each vertex flagged in @p missing a normal: the area-weighted
/// sum of the faces that use it, so a vertex shared by several faces comes out
/// smooth. A vertex whose faces all have zero area gets +Y, never a zero vector,
/// which calculateTangents would normalise into NaN.
static void fillMissingNormals(std::vector<Vertex>& vertices,
                               const std::vector<uint32_t>& indices,
                               const std::vector<bool>& missing)
{
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const std::array<uint32_t, 3> tri = {indices[i], indices[i + 1], indices[i + 2]};
        const glm::vec3 faceNormal = glm::cross(
            vertices[tri[1]].position - vertices[tri[0]].position,
            vertices[tri[2]].position - vertices[tri[0]].position);
        for (uint32_t v : tri)
        {
            if (missing[v])
            {
                vertices[v].normal += faceNormal;
            }
        }
    }

    for (size_t v = 0; v < vertices.size(); ++v)
    {
        if (!missing[v])
        {
            continue;
        }
        const float length = glm::length(vertices[v].normal);
        vertices[v].normal = (length > 1e-12f) ? vertices[v].normal / length
                                               : glm::vec3(0.0f, 1.0f, 0.0f);
    }
}

bool ObjLoader::load(const std::string& filePath,
                     std::vector<Vertex>& outVertices,
                     std::vector<uint32_t>& outIndices)
{
    // Validate file size (reject files > 256 MB to prevent OOM)
    {
        std::error_code ec;
        auto fileSize = std::filesystem::file_size(filePath, ec);
        if (ec)
        {
            Logger::error("Cannot read the size of OBJ file: " + filePath);
            return false;
        }
        if (fileSize > 256 * 1024 * 1024)
        {
            Logger::error("OBJ file too large (" + std::to_string(fileSize / (1024 * 1024))
                + " MB): " + filePath);
            return false;
        }
    }

    noteRunInput(filePath);
    std::ifstream file(filePath);
    if (!file.is_open())
    {
        Logger::error("Failed to open OBJ file: " + filePath);
        return false;
    }

    std::vector<glm::vec3> positions;
    std::vector<glm::vec2> texCoords;
    std::vector<glm::vec3> normals;

    // Map to deduplicate vertices with identical pos/tex/norm combinations
    std::unordered_map<VertexKey, uint32_t, VertexKeyHash> vertexMap;

    // One flag per output vertex: true where its face token named no usable vn.
    std::vector<bool> missingNormal;

    outVertices.clear();
    outIndices.clear();

    // Phase 10.9 Slice 5 D4: track multi-material directives so we can emit
    // a single end-of-load warning. Vestige's OBJ loader does not split a
    // mesh by `usemtl` boundaries — every triangle lands in one buffer
    // regardless of the active material name. Silently dropping the
    // material grouping (the prior behaviour) misled importers of
    // multi-material OBJs into thinking the file had loaded faithfully.
    bool sawUsemtl = false;
    bool sawMtllib = false;

    std::string line;
    int lineNumber = 0;

    for (;;)
    {
        LineStatus status = readBoundedLine(file, line, kMaxLineBytes);
        if (status == LineStatus::Eof)
        {
            break;
        }
        lineNumber++;
        if (status == LineStatus::TooLong)
        {
            Logger::error("OBJ line " + std::to_string(lineNumber)
                + " exceeds " + std::to_string(kMaxLineBytes)
                + "-byte cap: " + filePath);
            outVertices.clear();
            outIndices.clear();
            return false;
        }

        // Skip empty lines and comments
        if (line.empty() || line[0] == '#')
        {
            continue;
        }

        std::istringstream stream(line);
        std::string prefix;
        stream >> prefix;

        if (prefix == "v")
        {
            // Vertex position
            glm::vec3 pos;
            stream >> pos.x >> pos.y >> pos.z;
            positions.push_back(pos);
        }
        else if (prefix == "vt")
        {
            // Texture coordinate
            glm::vec2 tex;
            stream >> tex.x >> tex.y;
            texCoords.push_back(tex);
        }
        else if (prefix == "vn")
        {
            // Vertex normal
            glm::vec3 norm;
            stream >> norm.x >> norm.y >> norm.z;
            normals.push_back(norm);
        }
        else if (prefix == "f")
        {
            // Face — collect all vertex tokens (supports triangles and quads)
            std::vector<std::string> tokens;
            std::string token;
            while (stream >> token)
            {
                tokens.push_back(token);
            }

            if (tokens.size() < 3)
            {
                Logger::warning("OBJ line " + std::to_string(lineNumber)
                    + ": face with fewer than 3 vertices, skipping");
                continue;
            }

            // Triangulate: fan from first vertex (works for convex polygons)
            for (size_t i = 1; i + 1 < tokens.size(); i++)
            {
                VertexKey keys[3] = {
                    parseFaceVertex(tokens[0],     positions.size(), texCoords.size(), normals.size()),
                    parseFaceVertex(tokens[i],     positions.size(), texCoords.size(), normals.size()),
                    parseFaceVertex(tokens[i + 1], positions.size(), texCoords.size(), normals.size())
                };

                for (const auto& key : keys)
                {
                    auto it = vertexMap.find(key);
                    if (it != vertexMap.end())
                    {
                        outIndices.push_back(it->second);
                    }
                    else
                    {
                        Vertex vertex = {};
                        vertex.color = glm::vec3(0.8f);  // Default grey

                        if (key.posIndex >= 0 && key.posIndex < static_cast<int>(positions.size()))
                        {
                            vertex.position = positions.at(static_cast<size_t>(key.posIndex));
                        }

                        if (key.texIndex >= 0 && key.texIndex < static_cast<int>(texCoords.size()))
                        {
                            vertex.texCoord = texCoords.at(static_cast<size_t>(key.texIndex));
                        }

                        const bool hasNormal = key.normIndex >= 0
                            && key.normIndex < static_cast<int>(normals.size());
                        if (hasNormal)
                        {
                            vertex.normal = normals.at(static_cast<size_t>(key.normIndex));
                        }

                        auto index = static_cast<uint32_t>(outVertices.size());
                        vertexMap[key] = index;
                        outVertices.push_back(vertex);
                        missingNormal.push_back(!hasNormal);
                        outIndices.push_back(index);
                    }
                }
            }
        }
        else if (prefix == "usemtl")
        {
            sawUsemtl = true;
        }
        else if (prefix == "mtllib")
        {
            sawMtllib = true;
        }
        // Ignore: o, g, s (object/group/smoothing-group — purely informational)
    }

    if (outVertices.empty())
    {
        Logger::error("OBJ file contained no geometry: " + filePath);
        return false;
    }

    // D4: declare MTL non-support explicitly. One log per load — not per
    // line — so a 50-material OBJ doesn't drown the console.
    if (sawUsemtl || sawMtllib)
    {
        Logger::warning("OBJ MTL not supported — multi-material file '"
            + filePath + "' loads as a single material. "
            "(MTL parser is not yet implemented; see ROADMAP Phase 10.9 D4.)");
    }

    // A face with no vn would light black and give NaN tangents (3D_E-0874).
    fillMissingNormals(outVertices, outIndices, missingNormal);

    // Compute tangent/bitangent vectors for normal mapping
    calculateTangents(outVertices, outIndices);

    Logger::info("OBJ loaded: " + filePath + " ("
        + std::to_string(outVertices.size()) + " vertices, "
        + std::to_string(outIndices.size() / 3) + " triangles)");

    return true;
}

bool ObjLoader::loadMesh(const std::string& filePath, Mesh& outMesh)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    if (!load(filePath, vertices, indices))
    {
        return false;
    }

    outMesh.upload(vertices, indices);
    return true;
}

} // namespace Vestige
