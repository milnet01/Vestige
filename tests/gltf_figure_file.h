// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gltf_figure_file.h
/// @brief Writes small .glb files for tests, among them a jointed figure under
///        an armature node that scales and turns it.
#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace Vestige::Test
{

using nlohmann::json;

/// Builds a .glb a number list at a time.
class GlbWriter
{
public:
    json gltf = {{"asset", {{"version", "2.0"}}}, {"scene", 0},
                 {"bufferViews", json::array()}, {"accessors", json::array()},
                 {"materials", json::array({json::object()})}};

    /// @return The index of an accessor of these floats.
    int floats(const std::vector<float>& values, const std::string& type)
    {
        const std::size_t width = type == "SCALAR" ? 1 : type == "VEC3" ? 3
                                : type == "VEC4" ? 4 : 16;
        json accessor = {{"componentType", 5126}, {"type", type}, {"count", values.size() / width}};
        if (type == "VEC3")
        {
            accessor["min"] = {-1000.0f, -1000.0f, -1000.0f};
            accessor["max"] = {1000.0f, 1000.0f, 1000.0f};
        }
        return add(values.data(), values.size() * sizeof(float), accessor);
    }

    /// @return The index of an accessor of four bytes a vertex.
    int bytes4(const std::vector<std::uint8_t>& values)
    {
        return add(values.data(), values.size(),
                   {{"componentType", 5121}, {"type", "VEC4"}, {"count", values.size() / 4}});
    }

    void setScene(const json& nodes)
    {
        json scene;
        scene["nodes"] = nodes;
        gltf["scenes"] = json::array({scene});
    }

    /// The one animation of the file.
    void setClip(const std::string& name, const json& samplers, const json& channels)
    {
        const json clip = {{"name", name}, {"samplers", samplers}, {"channels", channels}};
        gltf["animations"] = json::array({clip});
    }

    void save(const std::filesystem::path& path)
    {
        gltf["buffers"] = json::array({json{{"byteLength", m_data.size()}}});
        std::string text = gltf.dump();
        text.resize((text.size() + 3) / 4 * 4, ' ');
        std::ofstream out(path, std::ios::binary);
        const auto word = [&out](std::size_t value)
        {
            const auto number = static_cast<std::uint32_t>(value);
            out.write(reinterpret_cast<const char*>(&number), sizeof number);
        };
        word(0x46546C67);
        word(2);
        word(12 + 8 + text.size() + 8 + m_data.size());
        word(text.size());
        word(0x4E4F534A);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        word(m_data.size());
        word(0x004E4942);
        out.write(m_data.data(), static_cast<std::streamsize>(m_data.size()));
    }

private:
    int add(const void* values, std::size_t size, json accessor)
    {
        gltf["bufferViews"].push_back(
            {{"buffer", 0}, {"byteOffset", m_data.size()}, {"byteLength", size}});
        const char* start = static_cast<const char*>(values);
        m_data.insert(m_data.end(), start, start + size);
        accessor["bufferView"] = gltf["bufferViews"].size() - 1;
        gltf["accessors"].push_back(accessor);
        return static_cast<int>(gltf["accessors"].size()) - 1;
    }

    std::vector<char> m_data;
};

/// One channel of an animation.
inline json channel(int sampler, int node, const std::string& path)
{
    const json target = {{"node", node}, {"path", path}};
    return {{"sampler", sampler}, {"target", target}};
}

inline std::vector<float> numbersOf(const std::vector<glm::mat4>& matrices)
{
    std::vector<float> numbers;
    for (const glm::mat4& matrix : matrices)
    {
        numbers.insert(numbers.end(), glm::value_ptr(matrix), glm::value_ptr(matrix) + 16);
    }
    return numbers;
}

// ---------------------------------------------------------------------------
// A figure modelled in centimetres and lying down, under an armature node that
// makes it metres and stands it up. Its two joints have a plain node between.
// ---------------------------------------------------------------------------

inline const glm::quat kStandUp = glm::angleAxis(glm::radians(90.0f), glm::vec3(1, 0, 0));

inline glm::mat4 armature()
{
    return glm::mat4_cast(kStandUp) * glm::scale(glm::mat4(1.0f), glm::vec3(0.01f));
}

/// Where glTF puts the two joints, above the armature node.
inline std::vector<glm::mat4> jointsAt(const glm::vec3& rootPlace, const glm::quat& armTurn)
{
    const glm::mat4 root = glm::translate(glm::mat4(1.0f), rootPlace);
    const glm::mat4 between = glm::translate(glm::mat4(1.0f), glm::vec3(0, 20, 0));
    return {root, root * between * glm::translate(glm::mat4(1.0f), glm::vec3(0, 80, 0))
                      * glm::mat4_cast(armTurn)};
}

inline const std::vector<glm::mat4> kBindJoints =
    jointsAt(glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));

/// The tip of the arm, as modelled.
inline const glm::vec3 kTip(0.0f, 150.0f, 0.0f);

enum class MeshPlace
{
    BELOW_THE_ARMATURE,
    BESIDE_THE_ARMATURE,
};

/// The figure. Its clip lasts a second: the root goes along a curve to x = 50
/// and the arm turns a quarter to the side.
inline GlbWriter figureFile(MeshPlace place)
{
    const bool below = place == MeshPlace::BELOW_THE_ARMATURE;
    // The exporter bakes the armature into the vertices of a mesh beside it.
    const glm::mat4 baked = below ? glm::mat4(1.0f) : armature();
    std::vector<float> positions;
    for (const glm::vec3& corner : {glm::vec3(0.0f), glm::vec3(10.0f, 0.0f, 0.0f), kTip})
    {
        const glm::vec3 vertex(baked * glm::vec4(corner, 1.0f));
        positions.insert(positions.end(), {vertex.x, vertex.y, vertex.z});
    }
    std::vector<glm::mat4> inverseBinds;
    for (const glm::mat4& joint : kBindJoints)
    {
        inverseBinds.push_back(glm::inverse(baked * joint));
    }

    GlbWriter file;
    const int position = file.floats(positions, "VEC3");
    const int joints = file.bytes4({0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0});
    const int weights = file.floats({1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}, "VEC4");
    const int inverses = file.floats(numbersOf(inverseBinds), "MAT4");
    const int times = file.floats({0, 1}, "SCALAR");
    const float half = glm::one_over_root_two<float>();
    const int turns = file.floats({0, 0, 0, 1, 0, 0, half, half}, "VEC4");
    // In-tangent, value, out-tangent of each key.
    const int moves = file.floats({0, 0, 0, 0, 0, 0, 0, 40, 0,
                                   0, 0, 0, 50, 0, 0, 0, 0, 0}, "VEC3");
    const int sizes = file.floats({1, 1, 1, 1, 1, 1}, "VEC3");
    json part;
    part["attributes"] = {{"POSITION", position}, {"JOINTS_0", joints}, {"WEIGHTS_0", weights}};
    part["material"] = 0;
    json mesh;
    mesh["primitives"] = json::array({part});
    file.gltf["meshes"] = json::array({mesh});
    const json skin = {{"joints", {1, 3}}, {"inverseBindMatrices", inverses}};
    file.gltf["skins"] = json::array({skin});
    file.gltf["nodes"] = {
        {{"name", "Armature"}, {"scale", {0.01f, 0.01f, 0.01f}},
         {"rotation", {kStandUp.x, kStandUp.y, kStandUp.z, kStandUp.w}},
         {"children", below ? json::array({1, 4}) : json::array({1})}},
        {{"name", "Root"}, {"children", json::array({2})}},
        {{"name", "Between"}, {"translation", {0, 20, 0}}, {"children", json::array({3})}},
        {{"name", "Arm"}, {"translation", {0, 80, 0}}},
        {{"name", "Figure"}, {"mesh", 0}, {"skin", 0}},
    };
    file.setScene(below ? json::array({0}) : json::array({0, 4}));
    file.setClip("Reach",
        {{{"input", times}, {"output", turns}},
         {{"input", times}, {"output", moves}, {"interpolation", "CUBICSPLINE"}},
         {{"input", times}, {"output", sizes}}},
        {channel(0, 3, "rotation"), channel(1, 1, "translation"), channel(2, 1, "scale")});
    return file;
}

} // namespace Vestige::Test
