// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gltf_animation_loading.cpp
/// @brief What the glTF loader makes of a skeleton under transformed nodes, and
///        of clips that move blend shapes, drawn as the scene hands them over.
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "core/logger.h"
#include "gl_test_fixture.h"
#include "renderer/mesh.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/entity_serializer.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;
using nlohmann::json;

namespace
{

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
json channel(int sampler, int node, const std::string& path)
{
    const json target = {{"node", node}, {"path", path}};
    return {{"sampler", sampler}, {"target", target}};
}

std::vector<float> numbersOf(const std::vector<glm::mat4>& matrices)
{
    std::vector<float> numbers;
    for (const glm::mat4& matrix : matrices)
    {
        numbers.insert(numbers.end(), glm::value_ptr(matrix), glm::value_ptr(matrix) + 16);
    }
    return numbers;
}

class GltfAnimationTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_folder = std::filesystem::temp_directory_path()
            / ("vestige_gltf_animation_" + Testing::vestigeTestStamp());
        std::filesystem::create_directories(m_folder);
        m_resources.setAssetRoot(m_folder.string());
        Logger::clearEntries();
    }

    void TearDown() override
    {
        if (!m_folder.empty())
        {
            std::error_code ignored;
            std::filesystem::remove_all(m_folder, ignored);
        }
        GLTestFixture::TearDown();
    }

    Entity* load(GlbWriter& file) { return load(file, m_scene); }

    Entity* load(GlbWriter& file, Scene& scene)
    {
        file.save(m_folder / "model.glb");
        const std::shared_ptr<Model> model = m_resources.loadModel("model.glb");
        return model ? model->instantiate(scene, nullptr, "Model") : nullptr;
    }

    static bool logHolds(const std::string& text)
    {
        const auto& entries = Logger::getEntries();
        return std::any_of(entries.begin(), entries.end(), [&text](const LogEntry& entry)
        {
            return entry.message.find(text) != std::string::npos;
        });
    }

    std::filesystem::path m_folder;
    ResourceManager m_resources;
    Scene m_scene{"Models"};
};

// ---------------------------------------------------------------------------
// A figure modelled in centimetres and lying down, under an armature node that
// makes it metres and stands it up. Its two joints have a plain node between.
// ---------------------------------------------------------------------------

const glm::quat kStandUp = glm::angleAxis(glm::radians(90.0f), glm::vec3(1, 0, 0));

glm::mat4 armature()
{
    return glm::mat4_cast(kStandUp) * glm::scale(glm::mat4(1.0f), glm::vec3(0.01f));
}

/// Where glTF puts the two joints, above the armature node.
std::vector<glm::mat4> jointsAt(const glm::vec3& rootPlace, const glm::quat& armTurn)
{
    const glm::mat4 root = glm::translate(glm::mat4(1.0f), rootPlace);
    const glm::mat4 between = glm::translate(glm::mat4(1.0f), glm::vec3(0, 20, 0));
    return {root, root * between * glm::translate(glm::mat4(1.0f), glm::vec3(0, 80, 0))
                      * glm::mat4_cast(armTurn)};
}

const std::vector<glm::mat4> kBindJoints =
    jointsAt(glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));

/// The tip of the arm, as modelled.
const glm::vec3 kTip(0.0f, 150.0f, 0.0f);

enum class MeshPlace
{
    BELOW_THE_ARMATURE,
    BESIDE_THE_ARMATURE,
};

/// The figure. Its clip lasts a second: the root goes along a curve to x = 50
/// and the arm turns a quarter to the side.
GlbWriter figureFile(MeshPlace place)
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

/// Where the scene hands the renderer the tip of the arm, in the world.
glm::vec3 drawnTip(const Scene& scene, MeshPlace place)
{
    const SceneRenderData data = scene.collectRenderData();
    if (data.renderItems.size() != 1 || !data.renderItems[0].boneMatrices)
    {
        ADD_FAILURE() << "no skinned mesh is drawn";
        return glm::vec3(0.0f);
    }
    const auto& item = data.renderItems[0];
    const glm::mat4 baked = place == MeshPlace::BELOW_THE_ARMATURE ? glm::mat4(1.0f) : armature();
    return glm::vec3(item.worldMatrix * (*item.boneMatrices)[1] * baked * glm::vec4(kTip, 1.0f));
}

/// Where glTF says it is, with the joints there.
glm::vec3 rightTip(const std::vector<glm::mat4>& joints)
{
    return glm::vec3(armature() * joints[1] * glm::inverse(kBindJoints[1]) * glm::vec4(kTip, 1.0f));
}

/// Holds the difference to a tenth of a millimetre.
void expectSamePlace(const glm::vec3& actual, const glm::vec3& expected, const std::string& what)
{
    EXPECT_LT(glm::distance(actual, expected), 1e-4f)
        << what << ": at " << actual.x << ", " << actual.y << ", " << actual.z << ", not "
        << expected.x << ", " << expected.y << ", " << expected.z;
}

} // namespace

// 3D_E-1482: the nodes above a skeleton scale and turn it once, whatever poses it.
TEST_F(GltfAnimationTest, AFigureUnderAScaledArmatureHasOneSize_1482)
{
    for (const MeshPlace place : {MeshPlace::BELOW_THE_ARMATURE, MeshPlace::BESIDE_THE_ARMATURE})
    {
        SCOPED_TRACE(place == MeshPlace::BELOW_THE_ARMATURE ? "mesh below the armature"
                                                            : "mesh beside the armature");
        Scene scene("Figures");
        m_resources.clearAll();
        GlbWriter file = figureFile(place);
        Entity* figure = load(file, scene);
        ASSERT_NE(figure, nullptr);
        auto* animator = figure->getComponent<SkeletonAnimator>();
        ASSERT_NE(animator, nullptr);
        ASSERT_EQ(animator->getSkeleton()->m_joints[1].parentIndex, 0)
            << "a plain node between two joints does not part them";
        scene.update(0.0f);
        animator->stop();
        animator->applyPose();
        const glm::vec3 still = rightTip(kBindJoints);
        expectSamePlace(drawnTip(scene, place), still, "no clip");

        // A ragdoll and a cut take the skin's bind pose for the joints' places.
        std::vector<glm::mat4> bind;
        bindPoseInMeshSpace(*animator->getSkeleton(), bind);
        const std::vector<glm::mat4> joints = animator->getJointGlobalTransforms();
        ASSERT_EQ(bind.size(), joints.size());
        for (std::size_t i = 0; i < bind.size(); ++i)
        {
            EXPECT_LT(glm::distance(bind[i][3], joints[i][3]), 1e-3f) << "joint " << i;
            EXPECT_NEAR(glm::length(bind[i][0]), glm::length(joints[i][0]), 1e-4f) << "joint " << i;
        }
        bindPoseInModelSpace(*animator->getSkeleton(), bind);
        animator->setJointGlobalTransforms(bind);
        expectSamePlace(drawnTip(scene, place), still, "a ragdoll's joints");

        ASSERT_GT(animator->getClipCount(), 0);
        animator->playIndex(0);
        animator->setCurrentTime(0.0f);
        animator->update(0.0f);
        expectSamePlace(drawnTip(scene, place), still, "the clip's first pose");

        // Half way the curve is at x = 25, and its tangent has lifted it by 5.
        animator->setCurrentTime(0.5f);
        animator->update(0.0f);
        const glm::vec3 turned = rightTip(jointsAt(
            glm::vec3(25, 5, 0), glm::angleAxis(glm::radians(45.0f), glm::vec3(0, 0, 1))));
        expectSamePlace(drawnTip(scene, place), turned, "half way through the clip");
    }
}

// ---------------------------------------------------------------------------
// Two meshes with blend shapes, each with its own weights in the clip
// ---------------------------------------------------------------------------

namespace
{

/// A crate without blend shapes, then a head with two and teeth with one. The
/// clip takes the head's from 0 to 1 and 0.5, the teeth's from 0.2 to 0.6.
GlbWriter facesFile(bool withSkeleton)
{
    GlbWriter file;
    const int position = file.floats({0, 0, 0, 1, 0, 0, 0, 1, 0}, "VEC3");
    const int moved = file.floats({0, 0, 1, 0, 0, 1, 0, 0, 1}, "VEC3");
    const int times = file.floats({0, 1}, "SCALAR");
    const int head = file.floats({0, 0, 1, 0.5f}, "SCALAR");
    const int teeth = file.floats({0.2f, 0.6f}, "SCALAR");
    const int moves = file.floats({0, 0, 0, 1, 0, 0}, "VEC3");
    const auto mesh = [&](const std::string& name, int shapes)
    {
        json part;
        part["attributes"]["POSITION"] = position;
        part["material"] = 0;
        for (int i = 0; i < shapes; ++i)
        {
            json target;
            target["POSITION"] = moved;
            part["targets"].push_back(target);
        }
        return json{{"name", name}, {"primitives", json::array({part})}};
    };
    file.gltf["meshes"] = {mesh("Crate", 0), mesh("Head", 2), mesh("Teeth", 1)};
    file.gltf["nodes"] = {{{"name", "Crate"}, {"mesh", 0}}, {{"name", "Head"}, {"mesh", 1}},
                          {{"name", "Teeth"}, {"mesh", 2}}, {{"name", "Joint"}, {"mesh", 0}}};
    file.setScene({0, 1, 2, 3});
    if (withSkeleton)
    {
        json skin;
        skin["joints"] = json::array({3});
        file.gltf["skins"] = json::array({skin});
    }
    file.setClip("Talk",
        {{{"input", times}, {"output", head}}, {{"input", times}, {"output", teeth}},
         {{"input", times}, {"output", moves}}},
        {channel(0, 1, "weights"), channel(1, 2, "weights"), channel(2, 0, "translation")});
    return file;
}

/// The weights the scene hands the renderer for the mesh with that many shapes.
std::vector<float> drawnWeights(const Scene& scene, int shapes)
{
    const SceneRenderData data = scene.collectRenderData();
    for (const auto& item : data.renderItems)
    {
        if (item.morphTargetCount == shapes && item.morphWeights)
        {
            EXPECT_TRUE(!item.prevMorphWeights
                        || item.prevMorphWeights->size() == item.morphWeights->size());
            return *item.morphWeights;
        }
    }
    return {};
}

void expectHalfWay(const Scene& scene)
{
    const std::vector<float> head = drawnWeights(scene, 2);
    const std::vector<float> teeth = drawnWeights(scene, 1);
    ASSERT_EQ(head.size(), 2u);
    ASSERT_EQ(teeth.size(), 1u);
    EXPECT_NEAR(head[0], 0.5f, 1e-4f);
    EXPECT_NEAR(head[1], 0.25f, 1e-4f);
    EXPECT_NEAR(teeth[0], 0.4f, 1e-4f);
}

} // namespace

TEST_F(GltfAnimationTest, EachMeshShowsItsOwnBlendShapeWeights_1480)
{
    GlbWriter file = facesFile(true);
    Entity* model = load(file);
    ASSERT_NE(model, nullptr);
    auto* animator = model->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    animator->playIndex(0);
    animator->setCurrentTime(0.25f);
    animator->update(0.25f);
    expectHalfWay(m_scene);

    // A fade from the head's and teeth's weights to rest takes each its own way.
    auto rest = std::make_shared<AnimationClip>();
    rest->m_name = "Rest";
    animator->addClip(rest);
    animator->crossfadeTo("Rest", 1.0f);
    animator->setPaused(false);
    animator->update(0.0f);
    expectHalfWay(m_scene);
    animator->update(0.99f);
    EXPECT_LT(drawnWeights(m_scene, 2).at(0), 0.02f);
    EXPECT_LT(drawnWeights(m_scene, 1).at(0), 0.02f);
}

TEST_F(GltfAnimationTest, ABlendShapeClipPlaysWithoutASkeleton_1426)
{
    GlbWriter file = facesFile(false);
    Entity* model = load(file);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(logHolds("1 animation channel(s) move a node that is no joint of a skeleton"));
    auto* animator = model->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr) << "a model with clips can play them";
    EXPECT_FALSE(animator->hasBones());
    animator->setPlayback({"Talk", 0, 0.25f, 1.0f, true, true});
    animator->update(0.25f);
    expectHalfWay(m_scene);

    // It is saved, loaded, copied and shown standing still like any other.
    const Entity* copy = m_scene.duplicateEntity(model->getId());
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(copy->getComponent<SkeletonAnimator>()->getActiveClipIndex(), 0);
    const json saved = EntitySerializer::serializeEntity(*model, m_resources);
    Scene later("Later");
    Entity* loaded = EntitySerializer::deserializeEntity(saved, later, m_resources);
    ASSERT_NE(loaded, nullptr);
    loaded->getComponent<SkeletonAnimator>()->updateInEditor(0.1f);
    expectHalfWay(later);
}
