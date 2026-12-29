// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_facial_animation_system.cpp
/// @brief 3D_E-1249, 3D_E-1250 — faces, through the engine's own path.
///
/// The model is the demo's own talking_head.glb: blend shapes, no skeleton, no
/// animation. The tests drive FacialAnimationSystem as Engine::run does, by
/// SystemRegistry::updateAll, and read the weights the scene hands the
/// renderer. The sound tests play on OpenAL's null device, so they are POSIX
/// only and skip where none opens.
#include "alloc_counter.h"
#include "animation/facial_animation_component.h"
#include "animation/animation_clip.h"
#include "animation/lip_sync_component.h"
#include "animation/skeleton.h"
#include "animation/skeleton_animator.h"
#include "audio/audio_source_component.h"
#include "audio_device_helpers.h"
#include "core/demo_talking_head.h"
#include "core/engine.h"
#include "core/system_events.h"
#include "core/system_registry.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "gl_test_fixture.h"
#include "physics/physics_world.h"
#include "renderer/camera.h"
#include "renderer/dynamic_mesh.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/audio_system.h"
#include "systems/facial_animation_system.h"
#include "utils/entity_serializer.h"

#include <AL/al.h>
#include <glad/gl.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr float kFrame = 1.0f / 60.0f;

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    const std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

/// Weight the scene hands the renderer for a named shape, or -1 when the
/// scene draws no mesh with that shape or hands over no weights for it.
float drawnWeight(const Scene& scene, const std::string& shape)
{
    const SceneRenderData data = scene.collectRenderData();
    for (const auto& item : data.renderItems)
    {
        const auto& names = item.mesh->getMorphTargetNames();
        const auto it = std::find(names.begin(), names.end(), shape);
        const auto index = static_cast<size_t>(it - names.begin());
        if (it != names.end() && item.morphWeights && item.morphSSBO != 0
            && index < item.morphWeights->size())
        {
            return (*item.morphWeights)[index];
        }
    }
    return -1.0f;
}

class FacialAnimationSystemTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_resources = std::make_unique<ResourceManager>();
        m_resources->setAssetRoot(assetDir());
        m_engine.getSceneManager().createScene("faces");
        m_engine.getSceneManager().setActiveScene("faces");
        LipSyncPlayer::setSandboxRoots({assetDir(), std::filesystem::temp_directory_path()});

        SystemRegistry& systems = m_engine.getSystemRegistry();
        m_audio = systems.registerSystem<AudioSystem>();
        m_faces = systems.registerSystem<FacialAnimationSystem>();
#ifndef _WIN32
        TestAudio::withNullAudioDriver([this]
        {
            return m_engine.getSystemRegistry().initializeAll(m_engine);
        });
#else
        systems.initializeAll(m_engine);
#endif
    }

    void TearDown() override
    {
        if (m_faces)
        {
            m_engine.getSystemRegistry().shutdownAll();
        }
        LipSyncPlayer::setSandboxRoots({});
        for (const auto& path : m_files)
        {
            std::filesystem::remove(path);
        }
    }

    Scene& scene() { return *m_engine.getSceneManager().getActiveScene(); }

    /// The model alone, as the editor's asset browser adds it.
    Entity& addHead()
    {
        const auto model = m_resources->loadModel("models/talking_head.glb");
        return *model->instantiate(scene(), nullptr, "Head");
    }

    void setPlaying(bool playing)
    {
        m_engine.getEventBus().publish(ScenePlaybackChangedEvent(playing));
    }

    void run(float seconds)
    {
        const int frames = static_cast<int>(std::lround(seconds / kFrame));
        for (int i = 0; i < frames; ++i)
        {
            scene().update(kFrame);
            m_engine.getSystemRegistry().updateAll(kFrame);
        }
    }

    std::string writeTrack(const std::string& name, const std::string& json)
    {
        const auto path = std::filesystem::temp_directory_path()
            / (Testing::vestigeTestStamp() + "_" + name);
        std::ofstream(path) << json;
        m_files.push_back(path);
        return path.string();
    }

    Engine m_engine;
    std::unique_ptr<ResourceManager> m_resources;
    AudioSystem* m_audio = nullptr;
    FacialAnimationSystem* m_faces = nullptr;
    std::vector<std::filesystem::path> m_files;
};

// A mouth open for a second, shut for a second; the face turns angry half way.
const char* const kTwoSecondTrack = R"({
    "metadata": {"duration": 2.0},
    "mouthCues": [
        {"start": 0.0, "end": 1.0, "value": "D"},
        {"start": 1.0, "end": 2.0, "value": "X"}
    ],
    "expressionCues": [{"start": 1.0, "value": "Angry"}]
})";

/// A cube with three shapes, each of which moves every vertex: "jawOpen",
/// "tongueOut", which its file, so to speak, shows 0.4 of the way out, and
/// "BodyFat", which is no part of a face's expression and fully on.
std::shared_ptr<Mesh> makeMaskMesh()
{
    auto mesh = std::make_shared<Mesh>(Mesh::createCube());
    MorphTargetData morphs;
    morphs.vertexCount = 24;
    morphs.targets.resize(3);
    morphs.targets[0].name = "jawOpen";
    morphs.targets[1].name = "tongueOut";
    morphs.targets[2].name = "BodyFat";
    for (auto& target : morphs.targets)
    {
        target.positionDeltas.assign(morphs.vertexCount, glm::vec3(1.0f));
    }
    morphs.defaultWeights = {0.0f, 0.4f, 1.0f};
    mesh->uploadMorphTargets(morphs);
    return mesh;
}

} // namespace

// Blender writes a shape that moves few vertices as a sparse accessor, and the
// shapes' names in the mesh's extras.
TEST_F(FacialAnimationSystemTest, ModelFileKeepsItsBlendShapesAndTheirNames)
{
    const auto model = m_resources->loadModel("models/talking_head.glb");
    ASSERT_NE(model, nullptr);
    std::map<std::string, float> farthest;  // how far each shape moves any vertex
    for (const auto& primitive : model->m_primitives)
    {
        const auto& names = primitive.mesh->getMorphTargetNames();
        const auto floatsPerTarget =
            static_cast<size_t>(primitive.mesh->getMorphVertexCount()) * 4;
        std::vector<float> deltas(names.size() * floatsPerTarget);  // the positions come first
        glGetNamedBufferSubData(primitive.mesh->getMorphSSBO(), 0,
                                static_cast<GLsizeiptr>(deltas.size() * sizeof(float)),
                                deltas.data());
        for (size_t i = 0; i < deltas.size(); ++i)
        {
            float& most = farthest[names[i / floatsPerTarget]];
            most = std::max(most, std::abs(deltas[i]));
        }
    }
    for (const char* name : {"jawOpen", "eyeWideLeft", "browInnerUp", "eyeLookUpRight", "tongueOut"})
    {
        EXPECT_GT(farthest[name], 0.001f) << name;
    }
}

// A model's file may set a shape part way on; nothing need animate it.
TEST_F(FacialAnimationSystemTest, MeshWithNothingAnimatingItShowsItsDefaultWeights)
{
    Entity* e = scene().createEntity("Mask");
    e->addComponent<MeshRenderer>(makeMaskMesh(), m_resources->createMaterial("mask"));
    run(kFrame);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.4f);

    e->addComponent<FacialAnimationComponent>();
    run(kFrame);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.0f) << "the face now decides it";
}

TEST_F(FacialAnimationSystemTest, ShapesThatAreNotOfAFaceKeepTheirWeight)
{
    Entity* e = scene().createEntity("Mask");
    e->addComponent<MeshRenderer>(makeMaskMesh(), m_resources->createMaterial("mask"));
    e->addComponent<FacialAnimationComponent>()->expression = Emotion::SURPRISED;
    run(kFrame);
    ASSERT_GT(drawnWeight(scene(), "jawOpen"), 0.1f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "BodyFat"), 1.0f) << "the model's own default";

    // As an animation moves it, before the face system runs.
    e->getComponent<SkeletonAnimator>()->setMorphWeight(2, 0.3f);
    run(kFrame);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "BodyFat"), 0.3f);
}

// 3D_E-1480: each mesh of a model has its own weights, so a face reaches its
// teeth and beard by the names of their shapes.
TEST_F(FacialAnimationSystemTest, AFaceMovesTheOtherMeshesOfItsModel_1480)
{
    Entity* root = scene().createEntity("Figure");
    Entity* mask = scene().createEntity("Mask");
    Entity* teeth = scene().createEntity("Teeth");
    ASSERT_TRUE(scene().reparentEntity(mask->getId(), root->getId()));
    ASSERT_TRUE(scene().reparentEntity(teeth->getId(), root->getId()));
    const auto maskMesh = makeMaskMesh();
    maskMesh->setMorphSet(1);
    mask->addComponent<MeshRenderer>(maskMesh, m_resources->createMaterial("mask"));

    // The teeth list a shape of their own first.
    auto teethMesh = std::make_shared<Mesh>(Mesh::createCube());
    MorphTargetData morphs;
    morphs.vertexCount = 24;
    morphs.targets.resize(2);
    morphs.targets[0].name = "Fangs";
    morphs.targets[1].name = "jawOpen";
    for (auto& target : morphs.targets)
    {
        target.positionDeltas.assign(morphs.vertexCount, glm::vec3(1.0f));
    }
    morphs.defaultWeights = {0.8f, 0.0f};
    teethMesh->uploadMorphTargets(morphs);
    teeth->addComponent<MeshRenderer>(teethMesh, m_resources->createMaterial("teeth"));

    auto* face = root->addComponent<FacialAnimationComponent>();
    face->expression = Emotion::SURPRISED;
    run(kFrame);
    const auto teethWeights = [this, &teethMesh]
    {
        const SceneRenderData data = scene().collectRenderData();
        for (const auto& item : data.renderItems)
        {
            if (item.mesh == teethMesh.get() && item.morphWeights)
            {
                return *item.morphWeights;
            }
        }
        return std::vector<float>{};
    };
    std::vector<float> weights = teethWeights();
    ASSERT_EQ(weights.size(), 2u);
    EXPECT_FLOAT_EQ(weights[0], 0.8f) << "no part of a face's expression";
    EXPECT_GT(weights[1], 0.1f);
    const SkeletonAnimator* animator = root->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    EXPECT_FLOAT_EQ(weights[1], animator->getMorphWeights(1).at(0)) << "as open as the mask's";

    face->setEnabled(false);
    run(kFrame);
    EXPECT_FLOAT_EQ(teethWeights().at(1), 0.0f);
}

// 3D_E-1480: a face's shapes are those of all its meshes, not of the first only.
TEST_F(FacialAnimationSystemTest, AShapeOnlyASecondMeshHasIsDriven_1480)
{
    Entity* root = scene().createEntity("Figure");
    const auto addPart = [&](const std::string& name, const std::shared_ptr<Mesh>& mesh,
                             std::uint64_t set)
    {
        mesh->setMorphSet(set);
        Entity* part = scene().createEntity(name);
        part->addComponent<MeshRenderer>(mesh, m_resources->createMaterial(name));
        EXPECT_TRUE(scene().reparentEntity(part->getId(), root->getId()));
    };
    auto skin = std::make_shared<Mesh>(Mesh::createCube());
    MorphTargetData morphs;
    morphs.vertexCount = 24;
    morphs.targets.resize(1);
    morphs.targets[0].name = "browInnerUp";
    morphs.targets[0].positionDeltas.assign(morphs.vertexCount, glm::vec3(1.0f));
    skin->uploadMorphTargets(morphs);
    addPart("Skin", skin, 11);
    auto* face = root->addComponent<FacialAnimationComponent>();
    face->expression = Emotion::SURPRISED;
    run(kFrame);
    EXPECT_GT(drawnWeight(scene(), "browInnerUp"), 0.1f);

    // The mouth is put on while the face is alive.
    addPart("Mouth", makeMaskMesh(), 22);
    run(kFrame);
    EXPECT_GT(drawnWeight(scene(), "browInnerUp"), 0.1f);
    EXPECT_GT(drawnWeight(scene(), "jawOpen"), 0.1f) << "the mouth does not open";
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.0f) << "the face decides it";
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "BodyFat"), 1.0f);

    face->setEnabled(false);
    run(kFrame);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.4f) << "back to the file's own";
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "browInnerUp"), 0.0f);
}

// 3D_E-1425: the animator the system adds to such a mesh is its own business:
// a scene does not save it. One the user adds is saved.
TEST_F(FacialAnimationSystemTest, AnAnimatorAddedForAFaceIsNotSaved)
{
    Entity* e = scene().createEntity("Mask");
    e->addComponent<MeshRenderer>(makeMaskMesh(), m_resources->createMaterial("mask"));
    e->addComponent<FacialAnimationComponent>()->expression = Emotion::SURPRISED;
    run(kFrame);
    ASSERT_NE(e->getComponent<SkeletonAnimator>(), nullptr);
    const auto hasSavedAnimator = [this](const Entity& entity)
    {
        return EntitySerializer::serializeEntity(entity, *m_resources)["components"]
            .contains("SkeletonAnimator");
    };
    Logger::clearEntries();
    EXPECT_FALSE(hasSavedAnimator(*e));
    for (const LogEntry& entry : Logger::getEntries())
    {
        EXPECT_EQ(entry.message.find("not registered"), std::string::npos) << entry.message;
    }
    EXPECT_FALSE(hasSavedAnimator(*scene().duplicateEntity(e->getId())));

    ASSERT_TRUE(AddComponent::addByName("SkeletonAnimator", *e, *m_resources));
    run(kFrame);
    EXPECT_TRUE(hasSavedAnimator(*e));
    EXPECT_GT(drawnWeight(scene(), "jawOpen"), 0.1f) << "and the face still uses it";
}

TEST_F(FacialAnimationSystemTest, FaceSwitchedOffOrRemovedGoesBackToTheModelsOwnLook)
{
    Entity* e = scene().createEntity("Mask");
    e->addComponent<MeshRenderer>(makeMaskMesh(), m_resources->createMaterial("mask"));
    auto* face = e->addComponent<FacialAnimationComponent>();
    face->expression = Emotion::SURPRISED;
    run(kFrame);
    ASSERT_GT(drawnWeight(scene(), "jawOpen"), 0.1f);

    face->setEnabled(false);
    run(kFrame);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "jawOpen"), 0.0f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.4f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "BodyFat"), 1.0f);

    face->setEnabled(true);
    run(kFrame);
    ASSERT_GT(drawnWeight(scene(), "jawOpen"), 0.1f);
    e->removeComponent<FacialAnimationComponent>();  // the last one in the scene
    run(kFrame);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "jawOpen"), 0.0f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.4f);
}

TEST_F(FacialAnimationSystemTest, ExpressionReachesTheRenderer)
{
    Entity& head = addHead();
    head.addComponent<FacialAnimationComponent>()->expression = Emotion::HAPPY;
    run(kFrame);
    EXPECT_NEAR(drawnWeight(scene(), "mouthSmileLeft"), 0.7f, 1e-4f);
    EXPECT_NEAR(drawnWeight(scene(), "browDownLeft"), 0.0f, 1e-4f);
    EXPECT_TRUE(head.getComponent<FacialAnimationComponent>()->hasFace());

    head.getComponent<FacialAnimationComponent>()->expression = Emotion::ANGRY;
    run(0.25f);
    const float halfWay = drawnWeight(scene(), "browDownLeft");
    EXPECT_GT(halfWay, 0.1f);
    EXPECT_LT(halfWay, 0.7f) << "a change of expression must take transitionSeconds";
    run(0.5f);
    EXPECT_NEAR(drawnWeight(scene(), "browDownLeft"), 0.8f, 1e-4f);
    EXPECT_NEAR(drawnWeight(scene(), "mouthSmileLeft"), 0.0f, 1e-4f);
}

TEST_F(FacialAnimationSystemTest, EditModeShowsTheExpressionAndHoldsStill)
{
    Entity& head = addHead();
    auto* face = head.addComponent<FacialAnimationComponent>();
    face->blinkMinSeconds = 0.3f;
    face->blinkMaxSeconds = 0.3f;
    face->gaze = FacialAnimationComponent::GazeMode::ENTITY;
    face->gazeTarget = "Target";
    scene().createEntity("Target")->transform.position = glm::vec3(1.0f, 0.3f, 1.5f);
    auto* lips = head.addComponent<LipSyncComponent>();
    lips->trackPath = writeTrack("vestige_face_edit.json", kTwoSecondTrack);

    const auto moves = [this](float seconds)
    {
        float most = 0.0f;
        for (float t = 0.0f; t < seconds; t += kFrame)
        {
            run(kFrame);
            for (const char* shape : {"eyeBlinkLeft", "eyeLookOutLeft", "eyeLookInLeft", "jawOpen"})
            {
                most = std::max(most, drawnWeight(scene(), shape));
            }
        }
        return most;
    };

    setPlaying(false);
    face->expression = Emotion::DISGUST;
    EXPECT_FLOAT_EQ(moves(0.9f), 0.0f) << "the face moved while the author was editing";
    EXPECT_NEAR(drawnWeight(scene(), "noseSneerLeft"), 0.8f, 1e-4f) << "shown at once";

    setPlaying(true);
    EXPECT_GT(moves(0.9f), 0.3f);
}

TEST_F(FacialAnimationSystemTest, EyesBlinkAndFollowAnEntity)
{
    Entity& head = addHead();
    auto* face = head.addComponent<FacialAnimationComponent>();
    face->eyeJitter = false;
    face->blinkMinSeconds = 0.5f;
    face->blinkMaxSeconds = 0.5f;
    face->eyePosition = glm::vec3(0.0f, 0.312f, 0.075f);
    face->gaze = FacialAnimationComponent::GazeMode::ENTITY;
    face->gazeTarget = "Target";
    Entity* target = scene().createEntity("Target");

    // The model faces +Z, so its own left is +X.
    target->transform.position = glm::vec3(0.5f, 0.312f, 1.075f);
    run(1.0f);
    EXPECT_GT(drawnWeight(scene(), "eyeLookOutLeft"), 0.5f);
    EXPECT_GT(drawnWeight(scene(), "eyeLookInRight"), 0.5f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "eyeLookInLeft"), 0.0f);
    EXPECT_NEAR(drawnWeight(scene(), "eyeLookUpLeft"), 0.0f, 0.02f);

    // Turned by its entity, the same target is now on its right, and above.
    head.transform.rotation.y = 50.0f;
    target->transform.position.y = 0.6f;
    run(1.0f);
    EXPECT_GT(drawnWeight(scene(), "eyeLookInLeft"), 0.3f);
    EXPECT_GT(drawnWeight(scene(), "eyeLookUpLeft"), 0.3f);

    // Behind the head: the eyes give up and look ahead.
    head.transform.rotation.y = 180.0f;
    run(1.0f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "eyeLookInLeft"), 0.0f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "eyeLookOutLeft"), 0.0f);

    float mostShut = 0.0f;
    for (int i = 0; i < 90; ++i)
    {
        run(kFrame);
        mostShut = std::max(mostShut, drawnWeight(scene(), "eyeBlinkLeft"));
    }
    EXPECT_GT(mostShut, 0.6f);

    scene().removeEntity(target->getId());
    run(kFrame);  // a target that is gone is not looked up through a stale pointer
}

// With the head turned by its joint, a target straight ahead of the body is off
// to one side for the eyes.
TEST_F(FacialAnimationSystemTest, EyesAllowForTheHeadJointsTurn)
{
    auto skeleton = std::make_shared<Skeleton>();
    skeleton->m_joints.resize(1);
    skeleton->m_joints[0].name = "head";
    skeleton->m_rootJoints = {0};
    skeleton->buildUpdateOrder();
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "turned";
    AnimationChannel turn;
    turn.jointIndex = 0;
    turn.targetPath = AnimTargetPath::ROTATION;
    turn.timestamps = {0.0f, 1.0f};
    const float half = glm::radians(15.0f);  // 30 degrees towards +X, the head's own left
    turn.values = {0.0f, std::sin(half), 0.0f, std::cos(half),
                   0.0f, std::sin(half), 0.0f, std::cos(half)};
    clip->m_channels.push_back(turn);
    clip->computeDuration();

    Entity& head = addHead();
    auto* animator = head.addComponent<SkeletonAnimator>();
    animator->setSkeleton(skeleton);
    animator->addClip(clip);
    animator->play("turned");
    auto* face = head.addComponent<FacialAnimationComponent>();
    face->eyeJitter = false;
    face->gaze = FacialAnimationComponent::GazeMode::ENTITY;
    face->gazeTarget = "Target";
    scene().createEntity("Target")->transform.position = glm::vec3(0.0f, 0.0f, 5.0f);
    run(1.0f);
    EXPECT_NEAR(drawnWeight(scene(), "eyeLookInLeft"), 0.0f, 0.02f);

    face->headJoint = "head";
    run(1.0f);
    EXPECT_GT(drawnWeight(scene(), "eyeLookInLeft"), 0.3f);
    EXPECT_GT(drawnWeight(scene(), "eyeLookOutRight"), 0.3f);
}

// Lip sync reads where each sound is after AudioSystem has updated it. Both
// systems run in one phase, where the order of registration decides, and
// Engine::initialize opens a window, so this reads its source instead.
TEST(FacialAnimationOrder, EngineRegistersFacesAfterAudio)
{
    const auto path = std::filesystem::path(VESTIGE_ROOT_CMAKELISTS).parent_path()
                      / "engine/core/engine.cpp";
    std::ifstream in(path);
    ASSERT_TRUE(in.is_open()) << path;
    const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const size_t audio = source.find("registerSystem<AudioSystem>");
    const size_t faces = source.find("registerSystem<FacialAnimationSystem>");
    ASSERT_NE(audio, std::string::npos);
    ASSERT_NE(faces, std::string::npos);
    EXPECT_LT(audio, faces);
    EXPECT_EQ(AudioSystem().getUpdatePhase(), FacialAnimationSystem().getUpdatePhase());
}

TEST_F(FacialAnimationSystemTest, TrackWithoutASoundPlaysOnItsOwnClock)
{
    Entity& head = addHead();
    head.addComponent<FacialAnimationComponent>()->blink = false;
    auto* lips = head.addComponent<LipSyncComponent>();
    lips->trackPath = writeTrack("vestige_face_track.json", kTwoSecondTrack);

    run(0.6f);
    EXPECT_GT(drawnWeight(scene(), "jawOpen"), 0.4f);
    EXPECT_FLOAT_EQ(drawnWeight(scene(), "browDownLeft"), 0.0f);
    run(1.2f);  // 1.8 s: the mouth is shut and the track's "Angry" has set in
    EXPECT_NEAR(drawnWeight(scene(), "jawOpen"), 0.0f, 0.01f);
    EXPECT_NEAR(drawnWeight(scene(), "browDownLeft"), 0.8f, 0.01f);
    run(1.0f);  // past the end: the component's own expression again, and no repeat
    EXPECT_NEAR(drawnWeight(scene(), "browDownLeft"), 0.0f, 0.01f);
    EXPECT_NEAR(drawnWeight(scene(), "jawOpen"), 0.0f, 0.01f);

    // A new path starts the new track; a bad one leaves the mouth at rest.
    lips->loop = true;
    lips->trackPath = writeTrack("vestige_face_track2.json", kTwoSecondTrack);
    run(2.6f);
    EXPECT_GT(drawnWeight(scene(), "jawOpen"), 0.4f) << "a looping track must come round";
    lips->trackPath = "/etc/hostname";
    run(0.5f);
    EXPECT_NEAR(drawnWeight(scene(), "jawOpen"), 0.0f, 0.01f);
}

#ifndef _WIN32
TEST_F(FacialAnimationSystemTest, MouthFollowsWhereTheSoundIsNotTheClock)
{
    if (!m_audio->isAvailable())
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    Entity& head = addHead();
    head.addComponent<FacialAnimationComponent>()->blink = false;
    head.addComponent<LipSyncComponent>()->trackPath =
        writeTrack("vestige_face_sound.json", kTwoSecondTrack);
    auto* sound = head.addComponent<AudioSourceComponent>();
    const auto wav = TestAudio::writeTestWav("vestige_face_sound.wav", 2.0f);
    m_files.push_back(wav);
    sound->clipPath = wav.string();
    sound->autoPlay = true;

    const auto jaw = [this] { return drawnWeight(scene(), "jawOpen"); };
    run(kFrame);
    const auto* tracked = m_audio->sourceTracker().find(head.getId());
    ASSERT_NE(tracked, nullptr);
    const ALuint source = tracked->source;

    // AudioSystem lets go of a source that does not play, so while this one is
    // held paused only the face system runs.
    const auto faceFrames = [this](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            m_faces->update(kFrame);
        }
    };
    alSourcePause(source);
    alSourcef(source, AL_SEC_OFFSET, 0.5f);
    ASSERT_NEAR(m_audio->playbackSeconds(head.getId()).value_or(-1.0f), 0.5f, 0.01f);
    faceFrames(150);
    EXPECT_GT(jaw(), 0.4f) << "the sound stands at its open vowel; 2.5 s of game time passed";

    alSourcef(source, AL_SEC_OFFSET, 1.5f);  // a seek
    faceFrames(60);
    EXPECT_NEAR(jaw(), 0.0f, 0.01f);
    EXPECT_NEAR(drawnWeight(scene(), "browDownLeft"), 0.8f, 0.01f);
    alSourcef(source, AL_SEC_OFFSET, 0.2f);  // as a loop comes round
    faceFrames(60);
    EXPECT_GT(jaw(), 0.4f);

    alSourceStop(source);
    run(0.5f);
    EXPECT_NEAR(jaw(), 0.0f, 0.01f) << "a stopped sound must leave the mouth at rest";
}

TEST_F(FacialAnimationSystemTest, LoudnessMovesTheMouthWithoutATrack)
{
    if (!m_audio->isAvailable())
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    Entity& head = addHead();
    head.addComponent<FacialAnimationComponent>()->blink = false;
    head.addComponent<LipSyncComponent>()->source = LipSyncComponent::Source::LOUDNESS;
    auto* sound = head.addComponent<AudioSourceComponent>();
    const auto wav = TestAudio::writeTestWav("vestige_face_loud.wav", 2.0f);
    m_files.push_back(wav);
    sound->clipPath = wav.string();
    sound->autoPlay = true;
    sound->loop = true;

    // The clip is decoded on a worker: wait for it in real time, long enough
    // for a busy machine.
    float widest = 0.0f;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (widest < 0.01f && std::chrono::steady_clock::now() < deadline)
    {
        run(kFrame);
        widest = drawnWeight(scene(), "jawOpen");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    EXPECT_GT(widest, 0.01f);

    sound->autoPlay = false;
    const auto* tracked = m_audio->sourceTracker().find(head.getId());
    ASSERT_NE(tracked, nullptr);
    alSourceStop(tracked->source);
    run(0.5f);
    EXPECT_NEAR(drawnWeight(scene(), "jawOpen"), 0.0f, 0.01f);
}
#endif

TEST_F(FacialAnimationSystemTest, BothAreInTheAddComponentListAndSurviveSaveAndLoad)
{
    ResourceManager& r = *m_resources;
    Entity* e = scene().createEntity("Face");
    ASSERT_TRUE(AddComponent::addByName("FacialAnimation", *e, r));
    ASSERT_TRUE(AddComponent::addByName("LipSync", *e, r));

    auto* face = e->getComponent<FacialAnimationComponent>();
    face->expression = Emotion::FEAR;
    face->intensity = 0.25f;
    face->transitionSeconds = 1.5f;
    face->blink = false;
    face->blinkMinSeconds = 3.0f;
    face->blinkMaxSeconds = 4.0f;
    face->eyeJitter = false;
    face->gaze = FacialAnimationComponent::GazeMode::ENTITY;
    face->gazeTarget = "Lamp";
    face->eyePosition = glm::vec3(0.125f, 0.25f, 0.5f);
    face->headJoint = "head";
    auto* lips = e->getComponent<LipSyncComponent>();
    lips->source = LipSyncComponent::Source::LOUDNESS;
    lips->trackPath = "audio/speech/talking_head.json";
    lips->loop = true;
    lips->strength = 0.625f;
    lips->smoothing = 0.4375f;

    const nlohmann::json saved = EntitySerializer::serializeEntity(*e, r);
    EXPECT_EQ(saved["components"], nlohmann::json::parse(R"({
        "FacialAnimation": {"expression": 5, "intensity": 0.25, "transitionSeconds": 1.5,
                            "blink": false, "blinkMinSeconds": 3.0, "blinkMaxSeconds": 4.0,
                            "eyeJitter": false, "gaze": 2, "gazeTarget": "Lamp",
                            "eyePosition": [0.125, 0.25, 0.5], "headJoint": "head"},
        "LipSync": {"source": 1, "trackPath": "audio/speech/talking_head.json", "loop": true,
                    "strength": 0.625, "smoothing": 0.4375}
    })"));
    Entity* back = EntitySerializer::deserializeEntity(saved, scene(), r);
    ASSERT_NE(back, nullptr);
    ASSERT_NE(back->getComponent<FacialAnimationComponent>(), nullptr);
    ASSERT_NE(back->getComponent<LipSyncComponent>(), nullptr);
    // Every field was read, or it would be written out as its default.
    EXPECT_EQ(EntitySerializer::serializeEntity(*back, r), saved);

    // A duplicated entity carries the settings too.
    const std::unique_ptr<Entity> copy = e->clone();
    EXPECT_EQ(EntitySerializer::serializeEntity(*copy, r)["components"], saved["components"]);
}

TEST_F(FacialAnimationSystemTest, HostileSceneValuesAreMadeUsable)
{
    const auto j = nlohmann::json::parse(R"({"name": "Bad", "components": {
        "FacialAnimation": {"expression": 99, "gaze": -3, "intensity": 1e30,
                            "blinkMinSeconds": -5, "blinkMaxSeconds": -9,
                            "eyePosition": [1e30, 0, "x"]},
        "LipSync": {"source": 7, "trackPath": "../../etc/passwd", "strength": -2, "smoothing": 0}
    }})");
    Entity* e = EntitySerializer::deserializeEntity(j, scene(), *m_resources);
    ASSERT_NE(e, nullptr);
    const auto* face = e->getComponent<FacialAnimationComponent>();
    ASSERT_NE(face, nullptr);
    EXPECT_EQ(face->expression, Emotion::NEUTRAL);
    EXPECT_EQ(face->gaze, FacialAnimationComponent::GazeMode::AHEAD);
    EXPECT_FLOAT_EQ(face->intensity, 1.0f);
    EXPECT_GE(face->blinkMinSeconds, FacialAnimationComponent::MIN_BLINK_WAIT);
    EXPECT_GE(face->blinkMaxSeconds, face->blinkMinSeconds);
    EXPECT_LE(face->eyePosition.x, 10000.0f);
    const auto* lips = e->getComponent<LipSyncComponent>();
    ASSERT_NE(lips, nullptr);
    EXPECT_EQ(lips->source, LipSyncComponent::Source::TRACK);
    EXPECT_TRUE(lips->trackPath.empty());
    EXPECT_FLOAT_EQ(lips->strength, 0.0f);
    EXPECT_GT(lips->smoothing, 0.0f);
}

// value() throws on another type, and nothing between a scene file and here
// catches it.
TEST_F(FacialAnimationSystemTest, TextFieldsThatAreNoStringsKeepTheirDefaults)
{
    for (const char* bad : {"5", "null", "{}"})
    {
        nlohmann::json j = {{"name", "Bad"}};
        const auto value = nlohmann::json::parse(bad);
        j["components"]["FacialAnimation"]["gazeTarget"] = value;
        j["components"]["FacialAnimation"]["headJoint"] = value;
        j["components"]["LipSync"]["trackPath"] = value;
        const Entity* e = nullptr;
        ASSERT_NO_THROW(e = EntitySerializer::deserializeEntity(j, scene(), *m_resources)) << bad;
        ASSERT_NE(e, nullptr) << bad;
        const auto* face = e->getComponent<FacialAnimationComponent>();
        const auto* lips = e->getComponent<LipSyncComponent>();
        ASSERT_NE(face, nullptr) << bad;
        ASSERT_NE(lips, nullptr) << bad;
        EXPECT_EQ(face->gazeTarget, FacialAnimationComponent().gazeTarget) << bad;
        EXPECT_EQ(face->headJoint, FacialAnimationComponent().headJoint) << bad;
        EXPECT_EQ(lips->trackPath, LipSyncComponent().trackPath) << bad;
    }
}

// A model's mesh is saved by its place in the model file. Without that the
// head came back from Play, or from a saved scene, with nothing to draw.
// An imported model poses its nodes by matrix, not by position, rotation and
// scale; CesiumMan's turns its Z-up body upright.
TEST_F(FacialAnimationSystemTest, ImportedNodesKeepTheirPoseAfterPlayAndStop)
{
    PhysicsWorld physics;
    PlaySession session(m_engine.getSceneManager(), *m_resources, physics);
    session.attach(m_engine.getEventBus());
    setPlaying(false);

    Model model;
    model.m_nodes.resize(1);
    model.m_nodes[0].name = "Z_UP";
    model.m_nodes[0].hasMatrix = true;
    model.m_nodes[0].matrix = glm::mat4(1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f,
                                        0.0f, 1.0f, 0.0f, 0.0f, 0.5f, 2.0f, 0.25f, 1.0f);
    model.m_rootNodes = {0};
    model.instantiate(scene(), nullptr, "Man");

    setPlaying(true);
    run(kFrame);
    setPlaying(false);

    const Entity* node = scene().findEntity("Z_UP");
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(node->transform.getLocalMatrix(), model.m_nodes[0].matrix);
}

// A model's mesh is saved as "path#index". A '#' elsewhere is part of a name.
TEST_F(FacialAnimationSystemTest, OnlyAModelPathWithAnIndexIsAModelMeshKey)
{
    const std::string head = "models/talking_head.glb";
    const auto model = m_resources->loadModel(head);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(m_resources->getMeshByKey(head + "#1"), model->m_primitives[1].mesh);
    for (const char* tail : {"#", "#x", "#-1", "#1x", "#9999", "#99999999999999999999"})
    {
        EXPECT_EQ(m_resources->getMeshByKey(head + tail), nullptr) << tail;
    }

    for (const char* name : {"vestige_pillar#2.obj", "vestige_pillar.obj#2"})
    {
        const auto path = std::filesystem::temp_directory_path()
            / (Testing::vestigeTestStamp() + "_" + name);
        std::ofstream(path) << "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n";
        m_files.push_back(path);
        EXPECT_NE(m_resources->getMeshByKey(path.string()), nullptr) << name;
    }
}

TEST_F(FacialAnimationSystemTest, PlayThenStopPutsTheFaceBackAndItStillWorks)
{
    PhysicsWorld physics;
    PlaySession session(m_engine.getSceneManager(), *m_resources, physics);
    session.attach(m_engine.getEventBus());
    setPlaying(false);

    addTalkingHeadDemo(scene(), *m_resources);
    const auto findHead = [this]() -> Entity*
    {
        Entity* found = nullptr;
        scene().forEachEntity([&found](Entity& e)
        {
            found = e.getComponent<FacialAnimationComponent>() ? &e : found;
        });
        return found;
    };
    Entity* head = findHead();
    ASSERT_NE(head, nullptr);
    const uint32_t id = head->getId();
    head->getComponent<FacialAnimationComponent>()->gaze = FacialAnimationComponent::GazeMode::AHEAD;
    head->getComponent<FacialAnimationComponent>()->expression = Emotion::HAPPY;
    run(kFrame);
    ASSERT_NEAR(drawnWeight(scene(), "mouthSmileLeft"), 0.7f, 1e-4f);

    setPlaying(true);
    run(0.5f);
    head->getComponent<FacialAnimationComponent>()->expression = Emotion::ANGRY;  // as a script may
    run(1.0f);
    setPlaying(false);

    head = findHead();
    ASSERT_NE(head, nullptr);
    EXPECT_EQ(head->getId(), id);
    EXPECT_EQ(head->getComponent<FacialAnimationComponent>()->expression, Emotion::HAPPY);
    ASSERT_NE(head->getComponent<LipSyncComponent>(), nullptr);
    run(kFrame);
    EXPECT_NEAR(drawnWeight(scene(), "mouthSmileLeft"), 0.7f, 1e-4f);
    EXPECT_NEAR(drawnWeight(scene(), "jawOpen"), 0.1f, 1e-4f) << "HAPPY's own jaw, no speech";
}

TEST_F(FacialAnimationSystemTest, NoFaceCostsNothingAndAFaceAllocatesNothing)
{
    for (int i = 0; i < 50; ++i)
    {
        scene().createEntity("Prop");
    }
    run(kFrame);
    ASSERT_EQ(FacialAnimationComponent::liveCount(), 0);
    {
        Vestige::Test::AllocationCounter allocations;
        for (int i = 0; i < 10; ++i)
        {
            m_faces->update(kFrame);
        }
        EXPECT_EQ(allocations.count(), 0u);
    }

    Entity& head = addHead();
    auto* face = head.addComponent<FacialAnimationComponent>();
    face->gaze = FacialAnimationComponent::GazeMode::ENTITY;
    face->gazeTarget = "Prop";
    auto* lips = head.addComponent<LipSyncComponent>();
    lips->trackPath = writeTrack("vestige_face_alloc.json", kTwoSecondTrack);
    lips->loop = true;
    EXPECT_EQ(FacialAnimationComponent::liveCount(), 1);
    run(0.1f);

    Vestige::Test::AllocationCounter allocations;
    for (int i = 0; i < 300; ++i)  // past two loops and two changes of expression
    {
        m_faces->update(kFrame);
    }
    EXPECT_EQ(allocations.count(), 0u);
}

namespace
{

/// Draws the head through the real Renderer and reads the picture back.
class FaceRenderTest : public FacialAnimationSystemTest
{
protected:
    static constexpr int kRes = 128;

    void SetUp() override
    {
        FacialAnimationSystemTest::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(assetDir()));
        m_renderer->initFramebuffers(256, 256, 1);
        glCreateTextures(GL_TEXTURE_2D, 1, &m_colour);
        glTextureStorage2D(m_colour, 1, GL_RGBA16F, kRes, kRes);
        glCreateRenderbuffers(1, &m_depth);
        glNamedRenderbufferStorage(m_depth, GL_DEPTH_COMPONENT32F, kRes, kRes);
        glCreateFramebuffers(1, &m_fbo);
        glNamedFramebufferTexture(m_fbo, GL_COLOR_ATTACHMENT0, m_colour, 0);
        glNamedFramebufferRenderbuffer(m_fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
    }

    void TearDown() override
    {
        if (m_fbo != 0) glDeleteFramebuffers(1, &m_fbo);
        if (m_depth != 0) glDeleteRenderbuffers(1, &m_depth);
        if (m_colour != 0) glDeleteTextures(1, &m_colour);
        m_renderer.reset();
        FacialAnimationSystemTest::TearDown();
    }

    std::vector<glm::vec4> picture(const Camera& camera,
                                   const std::vector<SceneRenderData::ClothRenderItem>& cloth = {})
    {
        SceneRenderData data = scene().collectRenderData();
        data.clothItems.insert(data.clothItems.end(), cloth.begin(), cloth.end());
        data.hasDirectionalLight = true;
        data.directionalLight.direction = glm::normalize(glm::vec3(-0.3f, -0.5f, -1.0f));
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, kRes, kRes);
        const float clearColour[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        const float clearDepth = 0.0f;  // reverse-Z: far is 0
        glClearNamedFramebufferfv(m_fbo, GL_COLOR, 0, clearColour);
        glClearNamedFramebufferfv(m_fbo, GL_DEPTH, 0, &clearDepth);
        m_renderer->renderScene(data, camera, 1.0f, glm::vec4(0.0f), /*geometryOnly=*/true);
        std::vector<glm::vec4> pixels(static_cast<size_t>(kRes * kRes));
        glGetTextureImage(m_colour, 0, GL_RGBA, GL_FLOAT,
                          static_cast<GLsizei>(pixels.size() * sizeof(glm::vec4)), pixels.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return pixels;
    }

    static int changed(const std::vector<glm::vec4>& a, const std::vector<glm::vec4>& b)
    {
        int count = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            count += glm::length(glm::vec3(a[i]) - glm::vec3(b[i])) > 0.05f ? 1 : 0;
        }
        return count;
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    GLuint m_colour = 0;
    GLuint m_depth = 0;
    GLuint m_fbo = 0;
};

} // namespace

// "surprised" uses shapes past the eighth, which the shader used to drop.
TEST_F(FaceRenderTest, AnExpressionChangesThePicture)
{
    Entity& head = addHead();
    auto* face = head.addComponent<FacialAnimationComponent>();
    setPlaying(false);
    const Camera camera(glm::vec3(0.0f, 0.3f, 0.45f), -90.0f, 0.0f);
    run(kFrame);
    const auto neutral = picture(camera);
    run(kFrame);
    EXPECT_EQ(changed(neutral, picture(camera)), 0) << "the same face must draw the same picture";

    face->expression = Emotion::SURPRISED;
    run(kFrame);
    EXPECT_GT(changed(neutral, picture(camera)), 150);
}

// The morph count of a face drawn first must not stay set for instanced props:
// it would pull their vertices about.
TEST_F(FaceRenderTest, InstancedPropsDrawnAfterAFaceKeepTheirShape)
{
    const auto cube = m_resources->getCubeMesh();
    const auto material = m_resources->createMaterial("prop");
    for (int i = 0; i < 40; ++i)
    {
        Entity* prop = scene().createEntity("Prop");
        prop->transform.position = glm::vec3(0.12f * static_cast<float>(i % 8) - 0.42f,
                                             0.12f * static_cast<float>(i / 8) + 3.0f, 0.0f);
        prop->transform.scale = glm::vec3(0.06f);
        prop->addComponent<MeshRenderer>(cube, material)->setBounds(cube->getLocalBounds());
    }
    const Camera camera(glm::vec3(0.0f, 3.25f, 0.9f), -90.0f, 0.0f);
    run(kFrame);
    const auto alone = picture(camera);

    // Small enough for a prop to hide, but in view, so it is drawn.
    const auto maskMesh = makeMaskMesh();
    Entity* mask = scene().createEntity("Mask");
    mask->transform.position = glm::vec3(0.06f, 3.24f, -0.1f);
    mask->transform.scale = glm::vec3(0.005f);
    mask->addComponent<MeshRenderer>(maskMesh, m_resources->createMaterial("mask"))
        ->setBounds(maskMesh->getLocalBounds());
    run(kFrame);
    ASSERT_FLOAT_EQ(drawnWeight(scene(), "tongueOut"), 0.4f);
    picture(camera);  // drawn before the mask, the props show a stale count a frame later
    EXPECT_EQ(changed(alone, picture(camera)), 0);
}

// Cloth is drawn after every other solid thing, with the same shader.
TEST_F(FaceRenderTest, ClothDrawnAfterAFaceKeepsItsShape)
{
    std::vector<Vertex> corners(4);
    for (size_t i = 0; i < corners.size(); ++i)
    {
        corners[i].position = glm::vec3(i % 2 == 0 ? -0.1f : 0.1f, i < 2 ? -0.1f : 0.1f, 0.0f);
        corners[i].normal = glm::vec3(0.0f, 0.0f, 1.0f);
        corners[i].color = glm::vec3(1.0f);
        corners[i].texCoord = glm::vec2(0.0f);
        corners[i].tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        corners[i].bitangent = glm::vec3(0.0f, 1.0f, 0.0f);
    }
    DynamicMesh sheet;
    sheet.create(corners, {0, 1, 3, 0, 3, 2});
    const auto material = m_resources->createMaterial("sheet");
    const std::vector<SceneRenderData::ClothRenderItem> cloth = {
        {&sheet, material.get(), glm::mat4(1.0f), sheet.getLocalBounds(), 0}};
    const Camera camera(glm::vec3(0.0f, 0.0f, 0.5f), -90.0f, 0.0f);
    run(kFrame);
    const auto alone = picture(camera, cloth);
    ASSERT_GT(changed(alone, picture(camera)), 150) << "the sheet is in the picture";

    // Small enough for the sheet to hide, but in view, so it is drawn.
    const auto maskMesh = makeMaskMesh();
    Entity* mask = scene().createEntity("Mask");
    mask->transform.position = glm::vec3(0.0f, 0.0f, -0.1f);
    mask->transform.scale = glm::vec3(0.005f);
    mask->addComponent<MeshRenderer>(maskMesh, m_resources->createMaterial("mask"))
        ->setBounds(maskMesh->getLocalBounds());
    run(kFrame);
    EXPECT_EQ(changed(alone, picture(camera, cloth)), 0);
}
