// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gltf_animation_loading.cpp
/// @brief What the glTF loader makes of a skeleton under transformed nodes, and
///        of clips that move blend shapes, drawn as the scene hands them over.
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "core/logger.h"
#include "gl_test_fixture.h"
#include "gltf_figure_file.h"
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
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using namespace Vestige::Test;

namespace
{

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

    Entity* load(GlbWriter& file, Scene& scene, const std::string& name = "model.glb")
    {
        file.save(m_folder / name);
        const std::shared_ptr<Model> model = m_resources.loadModel(name);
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

// ---------------------------------------------------------------------------
// Several skinned meshes, each below a node of its own
// ---------------------------------------------------------------------------

// Where a skinned mesh's node is says nothing of where the mesh is drawn: that
// is where the joints are.
TEST_F(GltfAnimationTest, EverySkinnedMeshIsDrawnWhereItsJointsAre_1482)
{
    GlbWriter file = figureFile(MeshPlace::BELOW_THE_ARMATURE);
    json& nodes = file.gltf["nodes"];
    // The hair comes before the body in the file, has the second skin, and hangs
    // elsewhere. So do the shoes, with the first skin.
    nodes.push_back(nodes[4]);
    nodes[4] = {{"name", "Hair"}, {"mesh", 0}, {"skin", 1}, {"translation", {7, 0, 0}},
                {"rotation", {0, 1, 0, 0}}, {"children", json::array({6})}};
    nodes.push_back({{"name", "Lamp"}, {"translation", {0, 2, 0}}});
    nodes.push_back({{"name", "Shoes"}, {"mesh", 0}, {"skin", 0}, {"translation", {0, 0, 50}},
                     {"scale", {3, 3, 3}}});
    nodes[0]["children"] = json::array({1, 5, 7});
    file.setScene({0, 4});
    file.gltf["skins"].push_back(file.gltf["skins"][0]);
    Entity* figure = load(file);
    ASSERT_NE(figure, nullptr);
    auto* animator = figure->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    animator->playIndex(0);
    animator->setCurrentTime(0.5f);
    m_scene.update(0.0f);

    const glm::vec3 right = rightTip(jointsAt(
        glm::vec3(25, 5, 0), glm::angleAxis(glm::radians(45.0f), glm::vec3(0, 0, 1))));
    const SceneRenderData data = m_scene.collectRenderData();
    ASSERT_EQ(data.renderItems.size(), 3u);
    for (std::size_t i = 0; i < data.renderItems.size(); ++i)
    {
        const auto& item = data.renderItems[i];
        ASSERT_NE(item.boneMatrices, nullptr);
        expectSamePlace(
            glm::vec3(item.worldMatrix * (*item.boneMatrices)[1] * glm::vec4(kTip, 1.0f)), right,
            "mesh " + std::to_string(i));
    }
    const Entity* lamp = figure->findDescendant("Lamp");
    ASSERT_NE(lamp, nullptr);
    expectSamePlace(lamp->getWorldPosition(), glm::vec3(7, 2, 0), "what hangs from the hair's node");

    // The box round the model, which the Model Viewer shows, holds one figure.
    const AABB box = m_resources.loadModel("model.glb")->getBounds();
    GlbWriter alone = figureFile(MeshPlace::BELOW_THE_ARMATURE);
    Scene other("Other");
    ASSERT_NE(load(alone, other, "alone.glb"), nullptr);
    const AABB boxAlone = m_resources.loadModel("alone.glb")->getBounds();
    expectSamePlace(box.min, boxAlone.min, "the box's near corner");
    expectSamePlace(box.max, boxAlone.max, "the box's far corner");
}

// ---------------------------------------------------------------------------
// Meshes of two files below one animator
// ---------------------------------------------------------------------------

TEST_F(GltfAnimationTest, AMeshOfAnotherFileKeepsItsOwnBlendShapeWeights_1480)
{
    GlbWriter head = facesFile(false);
    Entity* figure = load(head, m_scene, "head.glb");
    ASSERT_NE(figure, nullptr);
    GlbWriter beardFile = facesFile(false);
    beardFile.gltf.erase("animations");
    beardFile.gltf["meshes"][1]["weights"] = {0.9f, 0.1f};
    beardFile.save(m_folder / "beard.glb");
    const auto beard = m_resources.loadModel("beard.glb");
    ASSERT_NE(beard, nullptr);
    beard->instantiate(m_scene, figure, "Beard");
    auto* animator = figure->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    animator->setCurrentTime(0.5f);
    m_scene.update(0.0f);
    expectHalfWay(m_scene);

    const SceneRenderData data = m_scene.collectRenderData();
    const Mesh* beardMesh = beard->m_primitives.at(1).mesh.get();
    const auto drawn = std::find_if(data.renderItems.begin(), data.renderItems.end(),
                                    [beardMesh](const auto& item) { return item.mesh == beardMesh; });
    ASSERT_NE(drawn, data.renderItems.end());
    ASSERT_NE(drawn->morphWeights, nullptr);
    EXPECT_EQ(*drawn->morphWeights, (std::vector<float>{0.9f, 0.1f}))
        << "the head's clip moves the beard";

    // Loaded afresh, a file's meshes still fit clips and scenes loaded before.
    const std::uint64_t before = beardMesh->getMorphSet();
    m_resources.clearAll();
    const auto again = m_resources.loadModel("beard.glb");
    ASSERT_NE(again, nullptr);
    EXPECT_EQ(again->m_primitives.at(1).mesh->getMorphSet(), before);
}

// ---------------------------------------------------------------------------
// glTF's default material
// ---------------------------------------------------------------------------

TEST_F(GltfAnimationTest, AMeshWithoutAMaterialIsDrawnInTheDefaultOne)
{
    for (const bool fileHasOne : {false, true})
    {
        SCOPED_TRACE(fileHasOne ? "one mesh of three has none" : "no materials in the file");
        Scene scene("Bare");
        GlbWriter file = facesFile(false);
        if (fileHasOne)
        {
            file.gltf["materials"][0]["pbrMetallicRoughness"]["roughnessFactor"] = 0.25f;
            file.gltf["meshes"][1]["primitives"][0].erase("material");
        }
        else
        {
            file.gltf.erase("materials");
            for (json& mesh : file.gltf["meshes"])
            {
                mesh["primitives"][0].erase("material");
            }
        }
        ASSERT_NE(load(file, scene, fileHasOne ? "one.glb" : "none.glb"), nullptr);
        const SceneRenderData data = scene.collectRenderData();
        ASSERT_EQ(data.renderItems.size(), 4u) << "a mesh without a material is not drawn";
        for (const auto& item : data.renderItems)
        {
            const bool isDefault = !fileHasOne || item.morphTargetCount == 2;
            EXPECT_EQ(item.material->getAlbedo(), glm::vec3(1.0f));
            EXPECT_FLOAT_EQ(item.material->getMetallic(), 1.0f);
            EXPECT_FLOAT_EQ(item.material->getRoughness(), isDefault ? 1.0f : 0.25f);
        }
    }
}
