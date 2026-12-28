// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_animated_model_save.cpp
/// @brief 3D_E-1425: an animated, textured .glb comes back from a save and
///        load, and from Play then Stop, with its clip and its image; and it
///        stands still in Edit mode.
///
/// The model is CesiumMan.glb: one skeleton, one clip, one image inside the
/// file. A load is given a new ResourceManager, as a new session has, so
/// nothing can come from the first one's caches.
#include "alloc_counter.h"
#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "animation/skeleton_animator.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "editor/play_snapshot.h"
#include "editor/scene_serializer.h"
#include "gl_test_fixture.h"
#include "physics/physics_world.h"
#include "renderer/material.h"
#include "renderer/texture.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "skeleton_test_helpers.h"
#include "test_helpers.h"
#include "utils/entity_serializer.h"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr float kFrame = 1.0f / 60.0f;
const char* const kMan = "models/CesiumMan.glb";

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    const std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

nlohmann::json savedEntities(const Scene& scene, const ResourceManager& resources)
{
    return nlohmann::json::parse(SceneSerializer::serializeToString(scene, resources))["entities"];
}

/// The first drawn mesh at or below @a entity.
MeshRenderer* findRenderer(Entity& entity)
{
    if (auto* renderer = entity.getComponent<MeshRenderer>())
    {
        return renderer;
    }
    for (const auto& child : entity.getChildren())
    {
        if (auto* renderer = findRenderer(*child))
        {
            return renderer;
        }
    }
    return nullptr;
}

std::vector<unsigned char> pixelsOf(const Texture& texture)
{
    std::vector<unsigned char> pixels(
        static_cast<size_t>(texture.getWidth()) * static_cast<size_t>(texture.getHeight()) * 4);
    glGetTextureImage(texture.getId(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      static_cast<GLsizei>(pixels.size()), pixels.data());
    return pixels;
}

/// The largest difference between any two matching numbers of two poses.
float poseDifference(const std::vector<glm::mat4>& a, const std::vector<glm::mat4>& b)
{
    if (a.size() != b.size() || a.empty())
    {
        return 1.0e9f;
    }
    float most = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
    {
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
            {
                most = std::max(most, std::abs(a[i][column][row] - b[i][column][row]));
            }
        }
    }
    return most;
}

class AnimatedModelSaveTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_dir = std::filesystem::temp_directory_path()
              / ("vestige_animated_save_" + Testing::vestigeTestStamp());
        std::filesystem::remove_all(m_dir);  // a run that was killed leaves its files
        std::filesystem::create_directories(m_dir);
        m_resources = newSession();
        m_scenes.createScene("Main");
        m_scenes.setActiveScene("Main");
    }

    void TearDown() override
    {
        if (!m_dir.empty())
        {
            std::filesystem::remove_all(m_dir);
        }
    }

    static std::unique_ptr<ResourceManager> newSession()
    {
        auto resources = std::make_unique<ResourceManager>();
        resources->setAssetRoot(assetDir());
        return resources;
    }

    Scene& scene() { return *m_scenes.getActiveScene(); }

    Entity& addMan()
    {
        return *m_resources->loadModel(kMan)->instantiate(scene(), nullptr, "Man");
    }

    /// The clip part way through, at settings no default matches.
    static AnimatorPlayback retimed(const SkeletonAnimator& animator)
    {
        AnimatorPlayback playback = animator.getPlayback();
        playback.time = 0.75f;
        playback.speed = 0.5f;
        playback.looping = false;
        playback.rootMotionBone = 3;
        return playback;
    }

    std::filesystem::path m_dir;
    std::unique_ptr<ResourceManager> m_resources;
    SceneManager m_scenes;
};

} // namespace

TEST_F(AnimatedModelSaveTest, SaveAndLoadKeepsTheClipPlayingAndTheImage)
{
    Entity& man = addMan();
    auto* animator = man.getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    const AnimatorPlayback playback = retimed(*animator);
    animator->setPlayback(playback);
    const auto image = findRenderer(man)->getMaterial()->getDiffuseTexture();
    ASSERT_NE(image, nullptr);
    EXPECT_EQ(m_resources->findTexturePath(image), std::string(kMan) + "#0");
    const std::vector<unsigned char> imageBefore = pixelsOf(*image);

    const auto file = m_dir / "man.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene(), file, *m_resources).success);

    const auto resources = newSession();
    Scene loaded("Loaded");
    ASSERT_TRUE(SceneSerializer::loadScene(loaded, file, *resources).success);
    Entity* back = loaded.findEntity("Man");
    ASSERT_NE(back, nullptr);
    auto* again = back->getComponent<SkeletonAnimator>();
    ASSERT_NE(again, nullptr) << "the animator was not saved";
    EXPECT_EQ(again->getModelPath(), kMan);
    EXPECT_EQ(again->getPlayback(), playback);
    EXPECT_TRUE(again->isPlaying());
    EXPECT_LT(poseDifference(again->getBoneMatrices(), animator->getBoneMatrices()), 1e-5f)
        << "the loaded model is not posed until it plays";

    // It goes on from there, as the one that was never saved does.
    const std::vector<glm::mat4> held = again->getBoneMatrices();
    for (int i = 0; i < 20; ++i)
    {
        scene().update(kFrame);
        loaded.update(kFrame);
    }
    EXPECT_NEAR(again->getCurrentTime(), 0.75f + 20 * kFrame * 0.5f, 1e-4f);
    EXPECT_GT(poseDifference(again->getBoneMatrices(), held), 1e-3f) << "the clip does not play";
    EXPECT_LT(poseDifference(again->getBoneMatrices(), animator->getBoneMatrices()), 1e-5f);

    // The mesh draws with these bones and the same picture.
    MeshRenderer* renderer = findRenderer(*back);
    ASSERT_NE(renderer, nullptr);
    const SceneRenderData drawn = loaded.collectRenderData();
    ASSERT_EQ(drawn.renderItems.size(), 1u);
    EXPECT_EQ(drawn.renderItems[0].boneMatrices, &again->getBoneMatrices());
    const auto imageAgain = renderer->getMaterial()->getDiffuseTexture();
    ASSERT_NE(imageAgain, nullptr) << "the image inside the .glb was lost";
    EXPECT_EQ(imageAgain->getWidth(), image->getWidth());
    EXPECT_EQ(pixelsOf(*imageAgain), imageBefore);
}

// 3D_E-1432: an image out of a .glb may be all a scene uses of it. The model
// stays, over its cache's limit, for as long as the image needs its name.
TEST_F(AnimatedModelSaveTest, AnImageInUseKeepsItsModel_1432)
{
    auto image = m_resources->loadModel(kMan)->m_textures.at(0);
    m_resources->setModelCacheLimit(0);
    EXPECT_EQ(m_resources->findTexturePath(image), std::string(kMan) + "#0");

    const std::shared_ptr<Texture> address(std::shared_ptr<void>(), image.get());
    image.reset();
    m_resources->setModelCacheLimit(0);
    EXPECT_EQ(m_resources->findTexturePath(address), "") << "unused, it makes room";
}

// Opening a scene and saving it untouched writes the same entities.
TEST_F(AnimatedModelSaveTest, SavingALoadedSceneWritesTheSameEntities)
{
    addMan();
    const auto file = m_dir / "man.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene(), file, *m_resources).success);
    const auto resources = newSession();
    Scene loaded("Loaded");
    ASSERT_TRUE(SceneSerializer::loadScene(loaded, file, *resources).success);
    EXPECT_EQ(savedEntities(loaded, *resources), savedEntities(scene(), *m_resources));
}

// A model file moved away for a while must not cost the scene its mesh, its
// material or its picture: opened and saved without it, it is as it was.
TEST_F(AnimatedModelSaveTest, AMissingModelFileLosesNothing)
{
    const auto model = m_dir / "man.glb";
    const auto elsewhere = m_dir / "elsewhere";
    const auto file = m_dir / "man.scene";
    std::filesystem::copy_file(assetDir() + "/" + kMan, model);
    const auto session = [this]
    {
        auto resources = std::make_unique<ResourceManager>();
        resources->setAssetRoot(m_dir);
        return resources;
    };
    auto resources = session();
    resources->loadModel("man.glb")->instantiate(scene(), nullptr, "Man");
    const nlohmann::json whole = savedEntities(scene(), *resources);
    ASSERT_TRUE(SceneSerializer::saveScene(scene(), file, *resources).success);

    std::filesystem::rename(model, elsewhere);
    resources = session();
    Scene without("Without");
    ASSERT_TRUE(SceneSerializer::loadScene(without, file, *resources).success);
    EXPECT_EQ(savedEntities(without, *resources), whole);
    without.update(kFrame, true);
    EXPECT_TRUE(without.collectRenderData().renderItems.empty());
    EXPECT_TRUE(without.collectColliders().empty());

    Entity* man = without.findEntity("Man");
    ASSERT_NE(findRenderer(*man), nullptr) << "the mesh was forgotten";
    const std::string key = findRenderer(*man)->getMissingMesh();
    EXPECT_EQ(key, "man.glb#0");
    const MeshRenderer* copy = findRenderer(*without.duplicateEntity(man->getId()));
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(copy->getMissingMesh(), key);

    const nlohmann::json before = savedEntities(without, *resources);
    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(without, *resources));
    ASSERT_TRUE(snapshot.restore(without, *resources));
    EXPECT_EQ(savedEntities(without, *resources), before) << "Play then Stop";
    ASSERT_TRUE(SceneSerializer::saveScene(without, file, *resources).success);

    std::filesystem::rename(elsewhere, model);
    resources = session();
    Scene back("Back");
    ASSERT_TRUE(SceneSerializer::loadScene(back, file, *resources).success);
    man = back.findEntity("Man");
    EXPECT_EQ(savedEntities(back, *resources)[0], whole[0]);
    ASSERT_NE(findRenderer(*man)->getMesh(), nullptr);
    EXPECT_EQ(findRenderer(*man)->getMaterial()->getDiffuseTexture()->getWidth(), 1024);
    EXPECT_TRUE(man->getComponent<SkeletonAnimator>()->isPlaying());
    EXPECT_EQ(back.collectRenderData().renderItems.size(), 2u) << "the model and its copy";

    MeshRenderer changed;
    changed.setMissingMesh(key);
    changed.setMesh(findRenderer(*man)->getMesh());
    EXPECT_EQ(changed.getMissingMesh(), "") << "another mesh was chosen";
}

// The same for an image file by itself, until the slot is given another image.
TEST_F(AnimatedModelSaveTest, AMissingImageKeepsItsPathUntilTheSlotChanges)
{
    nlohmann::json entity;
    entity["name"] = "Wall";
    entity["components"]["MeshRenderer"]["mesh"] = "__builtin_cube";
    entity["components"]["MeshRenderer"]["material"]["normalMap"] = "no/wall.png";
    Entity* wall = EntitySerializer::deserializeEntity(entity, scene(), *m_resources);
    const auto savedMaterial = [this, wall]
    {
        return EntitySerializer::serializeEntity(*wall, *m_resources)
            ["components"]["MeshRenderer"]["material"];
    };
    EXPECT_EQ(savedMaterial().value("normalMap", ""), "no/wall.png");
    Material& material = *wall->getComponent<MeshRenderer>()->getMaterial();
    material.setNormalMap(m_resources->getTextureByKey(std::string(kMan) + "#0"));
    EXPECT_EQ(savedMaterial().value("normalMap", ""), std::string(kMan) + "#0");
    material.setNormalMap(nullptr);
    EXPECT_FALSE(savedMaterial().contains("normalMap"));
}

// Edit holds the pose, Play runs the clip, Stop puts it back.
TEST_F(AnimatedModelSaveTest, PlayRunsTheClipAndStopPutsItBack)
{
    Entity& man = addMan();
    const uint32_t id = man.getId();
    man.getComponent<SkeletonAnimator>()->setPlayback(
        retimed(*man.getComponent<SkeletonAnimator>()));
    // Its first state is another setting of the clip: starting it would show.
    AnimState fast;
    fast.name = "fast";
    fast.clipIndex = 0;
    fast.playbackSpeed = 3.0f;
    man.addComponent<AnimationStateMachineComponent>()->states.push_back(fast);

    PhysicsWorld physics;
    EventBus bus;
    PlaySession session(m_scenes, *m_resources, physics);
    session.attach(bus);
    const auto animator = [this, id]
    {
        return scene().findEntityById(id)->getComponent<SkeletonAnimator>();
    };
    const auto run = [this]
    {
        for (int i = 0; i < 20; ++i)
        {
            m_scenes.update(kFrame);
        }
    };

    bus.publish(ScenePlaybackChangedEvent(false));
    const nlohmann::json before = savedEntities(scene(), *m_resources);
    const AnimatorPlayback playback = animator()->getPlayback();
    const std::vector<glm::mat4> pose = animator()->getBoneMatrices();
    const auto image = findRenderer(*scene().findEntityById(id))->getMaterial()->getDiffuseTexture();
    run();
    EXPECT_EQ(animator()->getPlayback(), playback) << "the clip ran in Edit mode";
    EXPECT_EQ(poseDifference(animator()->getBoneMatrices(), pose), 0.0f);
    EXPECT_EQ(poseDifference(animator()->getPrevBoneMatrices(), pose), 0.0f)
        << "a still model would smear";
    EXPECT_EQ(savedEntities(scene(), *m_resources), before);

    bus.publish(ScenePlaybackChangedEvent(true));
    run();
    EXPECT_FALSE(animator()->getPlayback() == playback) << "Play did not run the clip";
    EXPECT_GT(poseDifference(animator()->getBoneMatrices(), pose), 1e-3f);

    bus.publish(ScenePlaybackChangedEvent(false));
    ASSERT_NE(animator(), nullptr) << "Stop lost the animator";
    EXPECT_EQ(animator()->getPlayback(), playback);
    EXPECT_LT(poseDifference(animator()->getBoneMatrices(), pose), 1e-5f);
    EXPECT_EQ(findRenderer(*scene().findEntityById(id))->getMaterial()->getDiffuseTexture(), image);
    EXPECT_EQ(savedEntities(scene(), *m_resources), before);
}

// The renderer blurs by how far the bones moved since last frame. A model that
// was moving and is now held has not moved.
TEST_F(AnimatedModelSaveTest, AModelHeldAfterPlayingHasNotMoved)
{
    const auto* animator = addMan().getComponent<SkeletonAnimator>();
    for (int i = 0; i < 20; ++i)  // the clip's first moments are still
    {
        scene().update(kFrame);
    }
    ASSERT_GT(poseDifference(animator->getPrevBoneMatrices(), animator->getBoneMatrices()), 0.0f);
    scene().update(kFrame, true);
    EXPECT_EQ(poseDifference(animator->getPrevBoneMatrices(), animator->getBoneMatrices()), 0.0f);
}

// A model added in Edit mode, and a copy of it, stand in the clip's first pose.
TEST_F(AnimatedModelSaveTest, ANewModelAndItsCopyArePosedBeforeAnyUpdate)
{
    Entity& man = addMan();
    const auto& bones = man.getComponent<SkeletonAnimator>()->getBoneMatrices();
    EXPECT_GT(poseDifference(bones, std::vector<glm::mat4>(bones.size(), glm::mat4(1.0f))), 1e-3f)
        << "it stands in its modelled pose";

    Entity* copy = scene().duplicateEntity(man.getId());
    auto* animator = copy->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    EXPECT_EQ(animator->getModelPath(), kMan);
    EXPECT_EQ(poseDifference(animator->getBoneMatrices(), bones), 0.0f);
}

TEST_F(AnimatedModelSaveTest, HoldingAndPlayingAllocateNothing)
{
    addMan();
    scene().update(kFrame);
    scene().update(kFrame);
    for (const bool isEditing : {true, false})
    {
        const Vestige::Test::AllocationCounter counter;
        for (int i = 0; i < 10; ++i)
        {
            scene().update(kFrame, isEditing);
        }
        EXPECT_EQ(counter.count(), 0u) << (isEditing ? "Edit mode" : "Play");
    }
}

// A model names its image files to loadTexture() while it loads. One that
// names a part of itself must not start loading itself again, and an image
// that could not be read is the default texture, which no scene should save as
// that model's.
TEST_F(AnimatedModelSaveTest, AModelNamingItselfAsAnImageLoadsOnce)
{
    std::ofstream(m_dir / "self.gltf") << R"({
        "asset": {"version": "2.0"},
        "images": [{"uri": "self.gltf#0"}],
        "textures": [{"source": 0}],
        "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}]
    })";
    ResourceManager resources;
    resources.setAssetRoot(m_dir);
    const auto model = resources.loadModel("self.gltf");
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_textures.size(), 1u);
    EXPECT_EQ(model->m_textures[0], resources.getDefaultTexture());
    EXPECT_EQ(resources.findTexturePath(resources.getDefaultTexture()), "");
}

TEST_F(AnimatedModelSaveTest, AKeyThatNamesNoImageGivesTheDefaultTexture)
{
    const auto fallback = m_resources->getDefaultTexture();
    for (const char* key : {"models/CesiumMan.glb#7", "models/CesiumMan.glb#99999999999",
                            "models/none.glb#0"})
    {
        EXPECT_EQ(m_resources->getTextureByKey(key), fallback) << key;
    }
    EXPECT_NE(m_resources->getTextureByKey("models/CesiumMan.glb#0"), fallback);
}

// --- What a hand-edited or old scene file can hold. No model is loaded. ---

TEST(SkeletonAnimatorFile, HostileValuesAreMadeUsable)
{
    nlohmann::json entity;
    entity["name"] = "Hostile";
    entity["components"]["SkeletonAnimator"] = {
        {"model", "../../etc/passwd"}, {"clip", 7}, {"clipIndex", -40}, {"time", "soon"},
        {"speed", 1.0e300}, {"looping", "yes"}, {"playing", 1}, {"paused", nullptr},
        {"rootMotion", 99}, {"rootMotionBone", 100000}};
    Scene scene("Hostile");
    ResourceManager resources;
    Entity* e = nullptr;
    ASSERT_NO_THROW(e = EntitySerializer::deserializeEntity(entity, scene, resources));
    const auto* animator = e->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    EXPECT_EQ(animator->getModelPath(), "") << "a path outside the asset folder was kept";
    const AnimatorPlayback p = animator->getPlayback();
    EXPECT_EQ(p.clip, "");
    EXPECT_FLOAT_EQ(p.time, 0.0f);
    EXPECT_FLOAT_EQ(p.speed, 1.0f);
    EXPECT_TRUE(p.looping);
    EXPECT_FALSE(p.playing);
    EXPECT_FALSE(p.paused);
    EXPECT_EQ(p.rootMotionMode, RootMotionMode::APPLY_TO_TRANSFORM);
    EXPECT_EQ(p.rootMotionBone, Skeleton::MAX_JOINTS - 1);
    scene.update(kFrame);
}

// Each number just past the end of its range, both ways. With a clip named, the
// time, the clip's index and whether it plays are kept too.
TEST(SkeletonAnimatorFile, NumbersOutOfRangeAreClamped)
{
    Scene scene("Clamps");
    ResourceManager resources;
    const auto read = [&scene, &resources](nlohmann::json animator)
    {
        animator["model"] = "models/none.glb";
        animator["clip"] = "Walk";
        nlohmann::json entity;
        entity["name"] = "Man";
        entity["components"]["SkeletonAnimator"] = std::move(animator);
        return EntitySerializer::deserializeEntity(entity, scene, resources)
            ->getComponent<SkeletonAnimator>()->getPlayback();
    };

    const AnimatorPlayback low = read({{"clipIndex", -40}, {"time", -5}, {"speed", -101},
                                       {"rootMotion", -1}, {"rootMotionBone", -1}});
    EXPECT_EQ(low.clip, "Walk");
    EXPECT_EQ(low.clipIndex, -1);
    EXPECT_FLOAT_EQ(low.time, 0.0f);
    EXPECT_FLOAT_EQ(low.speed, -100.0f);
    EXPECT_EQ(low.rootMotionMode, RootMotionMode::IGNORE);
    EXPECT_EQ(low.rootMotionBone, 0);

    const AnimatorPlayback high = read({{"clipIndex", 70000}, {"time", 90000}, {"speed", 101},
                                        {"rootMotion", 2}, {"rootMotionBone", 128}});
    EXPECT_EQ(high.clipIndex, 65535);
    EXPECT_FLOAT_EQ(high.time, 86400.0f);
    EXPECT_FLOAT_EQ(high.speed, 100.0f);
    EXPECT_EQ(high.rootMotionMode, RootMotionMode::APPLY_TO_TRANSFORM);
    EXPECT_EQ(high.rootMotionBone, Skeleton::MAX_JOINTS - 1);

    AnimatorPlayback untouched;
    untouched.clip = "Walk";
    EXPECT_EQ(read({{"clipIndex", "2"}, {"time", "soon"}, {"speed", "fast"}, {"looping", 0},
                    {"playing", 1}, {"paused", "yes"}, {"rootMotion", "1"},
                    {"rootMotionBone", nullptr}}), untouched);
}

// Saving a scene whose model is missing today must not throw its settings away.
TEST(SkeletonAnimatorFile, AMissingModelKeepsItsSettings)
{
    nlohmann::json entity;
    entity["name"] = "Man";
    entity["components"]["SkeletonAnimator"] = {
        {"model", "models/none.glb"}, {"clip", "Walk"}, {"clipIndex", 2}, {"time", 0.5},
        {"speed", 1.5}, {"looping", false}, {"playing", true}, {"paused", true},
        {"rootMotion", 1}, {"rootMotionBone", 4}};
    entity["components"]["MeshRenderer"] = {
        {"mesh", "models/none.glb#0"}, {"material", {{"roughness", 0.25}}}};
    Scene scene("Missing");
    ResourceManager resources;
    Entity* e = EntitySerializer::deserializeEntity(entity, scene, resources);
    ASSERT_NE(e->getComponent<SkeletonAnimator>(), nullptr);
    EXPECT_FALSE(e->getComponent<SkeletonAnimator>()->isPlaying());
    scene.update(kFrame);
    const auto saved = EntitySerializer::serializeEntity(*e, resources);
    EXPECT_EQ(saved["components"]["SkeletonAnimator"], entity["components"]["SkeletonAnimator"]);
    ASSERT_TRUE(saved["components"].contains("MeshRenderer")) << "the mesh was forgotten";
    EXPECT_EQ(saved["components"]["MeshRenderer"]["mesh"], "models/none.glb#0");
    EXPECT_EQ(saved["components"]["MeshRenderer"]["material"]["roughness"], 0.25);

    // Its duplicate keeps them too.
    const Entity* copy = scene.duplicateEntity(e->getId());
    EXPECT_EQ(EntitySerializer::serializeEntity(*copy, resources)["components"],
              saved["components"]);
}

// Two clips may share a name; the index says which. When the model's clips
// were reordered, the name still finds the right one.
TEST(SkeletonAnimatorFile, AClipIsFoundByIndexThenByName)
{
    const auto clip = [](const char* name)
    {
        auto c = std::make_shared<AnimationClip>();
        c->m_name = name;
        return c;
    };
    SkeletonAnimator animator;
    animator.setModel("models/x.glb", Testing::makeJointChainSkeleton(1),
                      {clip("Walk"), clip("Run"), clip("Walk")});
    AnimatorPlayback p;
    p.playing = true;
    p.clip = "Walk";
    p.clipIndex = 2;
    animator.setPlayback(p);
    EXPECT_EQ(animator.getActiveClipIndex(), 2);
    p.clip = "Run";
    animator.setPlayback(p);
    EXPECT_EQ(animator.getActiveClipIndex(), 1);
    p.clip = "Jump";
    animator.setPlayback(p);
    EXPECT_EQ(animator.getActiveClipIndex(), -1);
    EXPECT_EQ(animator.getPlayback().clip, "Jump");
    animator.playIndex(0);
    EXPECT_EQ(animator.getPlayback().clip, "Walk") << "the missing clip outlived a new one";
}

// --- Edit mode, with made-up skeletons ---

namespace
{

/// An arm of two parts, bent a little by its clip, half pulled to a target.
/// The clip says nothing of the shoulder.
struct ReachingArm
{
    Scene scene{"Arm"};
    Entity* target = scene.createEntity("Target");
    Entity* entity = scene.createEntity("Arm");
    SkeletonAnimator* animator = entity->addComponent<SkeletonAnimator>();
    IKComponent* ik = entity->addComponent<IKComponent>();

    ReachingArm()
    {
        auto clip = std::make_shared<AnimationClip>();
        clip->m_name = "Bent";
        AnimationChannel elbow;
        elbow.jointIndex = 1;
        elbow.targetPath = AnimTargetPath::ROTATION;
        elbow.timestamps = {0.0f, 1.0f};
        elbow.values = {0.0f, 0.0f, 0.2588f, 0.9659f, 0.0f, 0.0f, 0.2588f, 0.9659f};
        clip->m_channels.push_back(elbow);
        clip->computeDuration();
        animator->setModel("arm.glb", Testing::makeJointChainSkeleton(3, glm::vec3(1, 0, 0)),
                           {clip});
        animator->playIndex(0);
        animator->applyPose();
        ik->startJoint = "joint_0";
        ik->midJoint = "joint_1";
        ik->endJoint = "joint_2";
        ik->targetEntityId = target->getId();
        ik->weight = 0.5f;
        target->transform.position = glm::vec3(0.5f, -1.0f, 0.0f);
    }

    void edit(int frames)
    {
        for (int i = 0; i < frames; ++i)
        {
            scene.update(kFrame, true);
        }
    }
    float moved() const
    {
        return poseDifference(animator->getBoneMatrices(), animator->getPrevBoneMatrices());
    }
};

} // namespace

// The author drags a target about and sees what Play will show.
TEST(SkeletonAnimatorEditMode, IkBendsTheHeldPoseTowardsAMovedTarget)
{
    ReachingArm arm;
    const std::vector<glm::mat4> straight = arm.animator->getBoneMatrices();
    ReachingArm playing;
    playing.scene.update(0.0f);

    arm.edit(1);
    const std::vector<glm::mat4> bent = arm.animator->getBoneMatrices();
    EXPECT_GT(poseDifference(bent, straight), 0.1f) << "the arm does not reach in Edit mode";
    EXPECT_LT(poseDifference(bent, playing.animator->getBoneMatrices()), 1e-5f);
    EXPECT_FLOAT_EQ(arm.animator->getCurrentTime(), 0.0f);
    arm.edit(10);
    EXPECT_LT(poseDifference(arm.animator->getBoneMatrices(), bent), 1e-6f)
        << "it bends further each frame";
    EXPECT_EQ(arm.moved(), 0.0f);

    arm.target->transform.position = glm::vec3(0.5f, 1.2f, 0.0f);
    arm.edit(1);
    EXPECT_GT(poseDifference(arm.animator->getBoneMatrices(), bent), 0.1f);
    EXPECT_LT(poseDifference(arm.animator->getPrevBoneMatrices(), bent), 1e-6f)
        << "the last frame's pose is not where the arm came from";
    arm.edit(1);
    EXPECT_EQ(arm.moved(), 0.0f);
    {
        const Vestige::Test::AllocationCounter counter;
        arm.edit(10);
        EXPECT_EQ(counter.count(), 0u);
    }

    arm.ik->setEnabled(false);
    arm.edit(1);
    EXPECT_LT(poseDifference(arm.animator->getBoneMatrices(), straight), 1e-6f)
        << "without IK the arm stays bent";
    arm.edit(1);
    EXPECT_EQ(arm.moved(), 0.0f);

    // Nothing left to do: no pose is computed again.
    const uint64_t poses = arm.animator->getPoseGeneration();
    arm.edit(10);
    EXPECT_EQ(arm.animator->getPoseGeneration(), poses);
}

// 3D_E-1430: the clip says nothing of the shoulder, so each frame must bend it
// from its bind pose and not from where IK left it.
TEST(SkeletonAnimatorPlay, PartWeightIkHoldsOneAngle_1430)
{
    ReachingArm arm;
    arm.scene.update(kFrame);
    const std::vector<glm::mat4> bent = arm.animator->getBoneMatrices();
    const Vestige::Test::AllocationCounter counter;
    for (int i = 0; i < 60; ++i)
    {
        arm.scene.update(kFrame);
    }
    EXPECT_EQ(counter.count(), 0u);
    EXPECT_LT(poseDifference(arm.animator->getBoneMatrices(), bent), 1e-4f);
}

// A light bake updates the scene once, by itself, to place everything. In Edit
// mode that must not start a state machine, which would change the clip.
TEST(SkeletonAnimatorEditMode, AnUpdateToPlaceThingsDoesNotStartTheScene)
{
    SceneManager scenes;
    EXPECT_FALSE(scenes.isEditing()) << "a game is not edited";
    scenes.setEditing(true);
    ReachingArm arm;
    AnimState fast;
    fast.name = "fast";
    fast.clipIndex = 0;
    fast.playbackSpeed = 3.0f;
    arm.entity->addComponent<AnimationStateMachineComponent>()->states.push_back(fast);
    AnimatorPlayback playback = arm.animator->getPlayback();
    playback.time = 0.25f;
    playback.speed = 0.5f;
    playback.looping = false;
    arm.animator->setPlayback(playback);
    arm.entity->transform.position = glm::vec3(4.0f, 0.0f, 0.0f);

    arm.scene.update(0.0f, scenes.isEditing());
    EXPECT_EQ(arm.entity->getWorldPosition().x, 4.0f);
    EXPECT_EQ(arm.animator->getPlayback(), playback);
}

TEST(SkeletonAnimatorFile, IsInTheAddComponentList)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    ResourceManager resources;
    ASSERT_TRUE(AddComponent::addByName("SkeletonAnimator", *e, resources));
    EXPECT_NE(e->getComponent<SkeletonAnimator>(), nullptr);
}
