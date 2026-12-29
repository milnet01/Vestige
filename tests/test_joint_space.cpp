// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_joint_space.cpp
/// @brief IK, look-at and root motion of figures whose model file turns, scales
///        or moves the mesh, checked in the world, where the renderer draws.
#include "animation/animation_clip.h"
#include "animation/ik_component.h"
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "gl_test_fixture.h"
#include "gltf_figure_file.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/joint_space.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/entity_serializer.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

using namespace Vestige;
using namespace Vestige::Test;

namespace
{

enum class Figure
{
    CESIUM_MAN,          ///< Its file turns a Z-up body upright.
    RIGGED_FIGURE,       ///< So does this one's, with other joints.
    SCALED_ARMATURE,     ///< In centimetres, below a node that makes it metres.
    MESH_MOVED,          ///< CesiumMan with its mesh moved, turned, and at half size.
};

const char* nameOf(Figure figure)
{
    switch (figure)
    {
    case Figure::CESIUM_MAN:      return "CesiumMan";
    case Figure::RIGGED_FIGURE:   return "RiggedFigure";
    case Figure::SCALED_ARMATURE: return "a 0.01 armature";
    case Figure::MESH_MOVED:      return "a mesh with a place of its own";
    }
    return "";
}

class JointSpaceTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_assets.setAssetRoot(std::string(VESTIGE_SOURCE_ROOT) + "/assets");
        m_folder = std::filesystem::temp_directory_path()
            / ("vestige_joint_space_" + Testing::vestigeTestStamp());
        std::filesystem::create_directories(m_folder);
        m_files.setAssetRoot(m_folder.string());
        figureFile(MeshPlace::BELOW_THE_ARMATURE).save(m_folder / "figure.glb");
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

    std::shared_ptr<Model> modelOf(Figure figure)
    {
        switch (figure)
        {
        case Figure::RIGGED_FIGURE:   return m_assets.loadModel("models/RiggedFigure.glb");
        case Figure::SCALED_ARMATURE: return m_files.loadModel("figure.glb");
        default:                      return m_assets.loadModel("models/CesiumMan.glb");
        }
    }

    /// The figure, its clip paused at the start.
    Entity* add(Scene& scene, Figure figure)
    {
        const auto model = modelOf(figure);
        Entity* entity = model ? model->instantiate(scene, nullptr, "Figure") : nullptr;
        if (!entity)
        {
            return nullptr;
        }
        if (figure == Figure::MESH_MOVED)
        {
            Entity* mesh = findPosedMesh(*entity);
            const glm::mat4 moved = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 0.2f, -1.0f))
                * glm::rotate(glm::mat4(1.0f), glm::radians(30.0f), glm::vec3(0, 1, 0))
                * glm::scale(glm::mat4(1.0f), glm::vec3(0.5f));
            Entity* above = mesh->getParent();
            mesh->transform.setLocalMatrix(glm::inverse(above->getWorldMatrix()) * moved
                                           * above->getWorldMatrix()
                                           * mesh->transform.getLocalMatrix());
        }
        return entity;
    }

    /// Where the renderer is told to draw the figure's mesh.
    static glm::mat4 drawnPlace(const Scene& scene)
    {
        const SceneRenderData data = scene.collectRenderData();
        for (const auto& item : data.renderItems)
        {
            if (item.boneMatrices)
            {
                return item.worldMatrix;
            }
        }
        ADD_FAILURE() << "no skinned mesh is drawn";
        return glm::mat4(1.0f);
    }

    static glm::mat4 drawnJoint(const Scene& scene, const SkeletonAnimator& animator, int joint)
    {
        return drawnPlace(scene)
            * animator.getJointGlobalTransforms()[static_cast<std::size_t>(joint)];
    }

    ResourceManager m_assets;
    ResourceManager m_files;
    std::filesystem::path m_folder;
};

float angleBetween(const glm::vec3& a, const glm::vec3& b)
{
    return glm::degrees(std::acos(glm::clamp(glm::dot(glm::normalize(a), glm::normalize(b)),
                                             -1.0f, 1.0f)));
}

} // namespace

TEST_F(JointSpaceTest, AHandReachesItsTargetInTheWorld)
{
    for (const Figure kind : {Figure::CESIUM_MAN, Figure::RIGGED_FIGURE, Figure::MESH_MOVED})
    {
        SCOPED_TRACE(nameOf(kind));
        Scene scene("Reach");
        Entity* figure = add(scene, kind);
        ASSERT_NE(figure, nullptr);
        figure->transform.position = glm::vec3(3.0f, 0.5f, -2.0f);
        figure->transform.rotation.y = 40.0f;
        figure->transform.scale = glm::vec3(1.5f);
        auto* animator = figure->getComponent<SkeletonAnimator>();
        ASSERT_NE(animator, nullptr);
        const Skeleton& skeleton = *animator->getSkeleton();
        const int hand = skeleton.findJoint(
            kind == Figure::RIGGED_FIGURE ? "arm_joint_L_3" : "Skeleton_arm_joint_L__2_");
        ASSERT_GE(hand, 0);
        const int elbow = skeleton.m_joints[static_cast<std::size_t>(hand)].parentIndex;
        const int shoulder = skeleton.m_joints[static_cast<std::size_t>(elbow)].parentIndex;
        scene.update(0.0f);
        const glm::vec3 from(drawnJoint(scene, *animator, shoulder)[3]);
        const glm::vec3 to(drawnJoint(scene, *animator, hand)[3]);

        auto* ik = figure->addComponent<IKComponent>();
        ik->startJoint = skeleton.m_joints[static_cast<std::size_t>(shoulder)].name;
        ik->midJoint = skeleton.m_joints[static_cast<std::size_t>(elbow)].name;
        ik->endJoint = skeleton.m_joints[static_cast<std::size_t>(hand)].name;
        ik->targetPosition = from + 0.7f * glm::distance(from, to)
            * glm::normalize(glm::vec3(0.3f, 0.6f, 0.7f));
        scene.update(0.0f);
        const glm::vec3 reached(drawnJoint(scene, *animator, hand)[3]);
        EXPECT_LT(glm::distance(reached, ik->targetPosition), 2e-3f)
            << "the hand is at " << reached.x << ", " << reached.y << ", " << reached.z;

        // The elbow points where the figure's own up is.
        ik->poleVector = glm::vec3(0.0f, 1.0f, 0.0f);
        scene.update(0.0f);
        const glm::vec3 along = glm::normalize(ik->targetPosition - from);
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 bend = glm::vec3(drawnJoint(scene, *animator, elbow)[3]) - from;
        EXPECT_LT(angleBetween(bend - along * glm::dot(bend, along),
                               up - along * glm::dot(up, along)), 1.0f);
    }
}

TEST_F(JointSpaceTest, AHeadTurnsToItsTargetInTheWorld)
{
    for (const Figure kind : {Figure::CESIUM_MAN, Figure::RIGGED_FIGURE, Figure::SCALED_ARMATURE,
                              Figure::MESH_MOVED})
    {
        SCOPED_TRACE(nameOf(kind));
        Scene scene("Look");
        Entity* figure = add(scene, kind);
        ASSERT_NE(figure, nullptr);
        figure->transform.position = glm::vec3(-1.0f, 0.0f, 4.0f);
        figure->transform.rotation.y = -70.0f;
        auto* animator = figure->getComponent<SkeletonAnimator>();
        ASSERT_NE(animator, nullptr);
        const Skeleton& skeleton = *animator->getSkeleton();
        const int head = skeleton.findJoint(kind == Figure::RIGGED_FIGURE ? "neck_joint_2"
            : kind == Figure::SCALED_ARMATURE ? "Arm" : "Skeleton_neck_joint_2");
        ASSERT_GE(head, 0);
        auto* ik = figure->addComponent<IKComponent>();
        ik->mode = IKComponent::Mode::LOOK_AT;
        ik->startJoint = skeleton.m_joints[static_cast<std::size_t>(head)].name;
        ik->maxAngleDeg = 180.0f;
        scene.update(0.0f);
        ik->targetPosition = glm::vec3(drawnJoint(scene, *animator, head)[3])
            + glm::vec3(-2.0f, 0.8f, 1.5f);
        scene.update(0.0f);

        // The way the figure's front goes with the head, from rest to now.
        const glm::mat4 now = drawnJoint(scene, *animator, head);
        const glm::mat4 rest = drawnPlace(scene) * jointBindInModelSpace(skeleton, head);
        const glm::vec3 front(figure->getWorldMatrix()[2]);
        const glm::vec3 looks = glm::mat3(now) * glm::inverse(glm::mat3(rest)) * front;
        EXPECT_LT(angleBetween(looks, ik->targetPosition - glm::vec3(now[3])), 1.0f);
    }
}

// Root motion takes what goes over the ground out of the pose, and reports it in
// metres ahead, whichever way the file holds the skeleton.
TEST_F(JointSpaceTest, RootMotionIsAlongTheFiguresOwnGround)
{
    for (const Figure kind : {Figure::CESIUM_MAN, Figure::RIGGED_FIGURE, Figure::SCALED_ARMATURE,
                              Figure::MESH_MOVED})
    {
        SCOPED_TRACE(nameOf(kind));
        Scene scene("Walk");
        Entity* figure = add(scene, kind);
        ASSERT_NE(figure, nullptr);
        auto* animator = figure->getComponent<SkeletonAnimator>();
        ASSERT_NE(animator, nullptr);
        ASSERT_LT(animator->getSkeleton()->m_joints[0].parentIndex, 0);
        scene.update(0.0f);
        const glm::mat4 place = drawnPlace(scene);
        const glm::mat3 toJoints = glm::inverse(glm::mat3(place));

        // A metre ahead, a tenth up, and a quarter turn to the left in a second.
        const glm::mat4 bind = jointBindInModelSpace(*animator->getSkeleton(), 0);
        const glm::vec3 start(bind[3]);
        const glm::vec3 end = start + toJoints * glm::vec3(0.0f, 0.1f, 1.0f);
        const glm::quat bindTurn = jointRotation(bind);
        const glm::vec3 up = glm::normalize(toJoints * glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::quat endTurn = glm::angleAxis(glm::half_pi<float>(), up) * bindTurn;
        auto clip = std::make_shared<AnimationClip>();
        clip->m_name = "Walk";
        AnimationChannel moves;
        moves.jointIndex = 0;
        moves.timestamps = {0.0f, 1.0f};
        moves.values = {start.x, start.y, start.z, end.x, end.y, end.z};
        AnimationChannel turns;
        turns.jointIndex = 0;
        turns.targetPath = AnimTargetPath::ROTATION;
        turns.timestamps = {0.0f, 1.0f};
        turns.values = {bindTurn.x, bindTurn.y, bindTurn.z, bindTurn.w,
                        endTurn.x, endTurn.y, endTurn.z, endTurn.w};
        clip->m_channels = {moves, turns};
        clip->computeDuration();
        animator->addClip(clip);
        animator->play("Walk");
        EXPECT_NEAR(animator->getClipTravelSpeed(), 1.0f, 1e-3f);
        animator->setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
        scene.update(0.0f);
        scene.update(0.5f);

        const glm::vec3 delta = animator->getRootMotionDeltaPosition();
        EXPECT_LT(glm::distance(delta, glm::vec3(0.0f, 0.05f, 0.5f)), 1e-3f)
            << delta.x << ", " << delta.y << ", " << delta.z;
        EXPECT_NEAR(glm::degrees(glm::angle(animator->getRootMotionDeltaRotation())), 45.0f, 0.1f);

        const glm::mat4 root = drawnJoint(scene, *animator, 0);
        const glm::vec3 stays(place[3].x, (place * glm::vec4(start, 1.0f)).y + 0.05f, place[3].z);
        EXPECT_LT(glm::distance(glm::vec3(root[3]), stays), 1e-3f)
            << root[3].x << ", " << root[3].y << ", " << root[3].z;
        const glm::mat4 rest = place * bind;
        for (int axis = 0; axis < 3; ++axis)
        {
            EXPECT_LT(angleBetween(glm::vec3(root[axis]), glm::vec3(rest[axis])), 0.2f)
                << "the turn is still in the pose, axis " << axis;
        }
    }
}

// A scene file gives the animator its pose before it has the mesh.
TEST_F(JointSpaceTest, ALoadedFigureStandsInEditModeAsItWasSaved)
{
    Scene scene("Saved");
    Entity* figure = add(scene, Figure::CESIUM_MAN);
    ASSERT_NE(figure, nullptr);
    auto* animator = figure->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    animator->setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator->applyPose();
    scene.update(0.0f, true);
    const glm::vec3 hips(drawnJoint(scene, *animator, 0)[3]);
    ASSERT_GT(hips.y, 0.5f);

    const json saved = EntitySerializer::serializeEntity(*figure, m_assets);
    Scene later("Loaded");
    Entity* loaded = EntitySerializer::deserializeEntity(saved, later, m_assets);
    ASSERT_NE(loaded, nullptr);
    later.update(0.0f, true);
    later.update(0.0f, true);
    const auto* again = loaded->getComponent<SkeletonAnimator>();
    ASSERT_NE(again, nullptr);
    EXPECT_LT(glm::distance(glm::vec3(drawnJoint(later, *again, 0)[3]), hips), 1e-4f);
    const uint64_t poses = again->getPoseGeneration();
    later.update(0.0f, true);
    EXPECT_EQ(again->getPoseGeneration(), poses) << "it poses again each frame";
}

/// The hips of a figure in its own space.
glm::vec3 hipsInFigure(const Entity& figure)
{
    const auto* animator = figure.getComponent<SkeletonAnimator>();
    return glm::vec3((jointSpaceToCharacter(figure) * animator->getJointGlobalTransforms()[0])[3]);
}

/// Steps the scene as a game does, and expects the figure to stand as asked.
void expectItStandsInAGame(Scene& scene, const Entity& figure, const glm::vec3& hips)
{
    const auto* animator = figure.getComponent<SkeletonAnimator>();
    scene.update(1.0f / 60.0f);
    EXPECT_LT(glm::distance(hipsInFigure(figure), hips), 1e-4f);
    EXPECT_EQ(animator->getPrevBoneMatrices(), animator->getBoneMatrices())
        << "standing up counts as motion";
    const uint64_t poses = animator->getPoseGeneration();
    scene.update(1.0f / 60.0f);
    EXPECT_EQ(animator->getPoseGeneration(), poses) << "it poses again each frame";
}

// A game that loads a scene never updates it as the editor does.
TEST_F(JointSpaceTest, AHeldFigureStandsInAGameAsItWasSaved)
{
    for (const bool paused : {true, false})
    {
        SCOPED_TRACE(paused ? "paused" : "stopped at the clip's end");
        Scene scene("Saved");
        Entity* figure = add(scene, Figure::CESIUM_MAN);
        ASSERT_NE(figure, nullptr);
        auto* animator = figure->getComponent<SkeletonAnimator>();
        ASSERT_NE(animator, nullptr);
        animator->setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
        animator->setLooping(false);
        scene.update(paused ? 0.5f : 60.0f);
        animator->setPaused(paused);
        ASSERT_EQ(animator->isPlaying(), paused);
        const glm::vec3 hips = hipsInFigure(*figure);
        ASSERT_GT(hips.y, 0.5f);

        const json saved = EntitySerializer::serializeEntity(*figure, m_assets);
        Scene later("Loaded");
        Entity* loaded = EntitySerializer::deserializeEntity(saved, later, m_assets);
        ASSERT_NE(loaded, nullptr);
        expectItStandsInAGame(later, *loaded, hips);
    }
}

TEST_F(JointSpaceTest, ACopyOfAStoppedFigureStandsInAGame)
{
    Scene scene("Copied");
    Entity* figure = add(scene, Figure::CESIUM_MAN);
    ASSERT_NE(figure, nullptr);
    auto* animator = figure->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    animator->setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator->setLooping(false);
    animator->applyPose();
    const glm::vec3 hips = hipsInFigure(*figure);  // a copy starts its clip over
    ASSERT_GT(hips.y, 0.5f);
    scene.update(60.0f);
    ASSERT_FALSE(animator->isPlaying());

    Entity* copy = scene.duplicateEntity(figure->getId());
    ASSERT_NE(copy, nullptr);
    expectItStandsInAGame(scene, *copy, hips);
}

TEST_F(JointSpaceTest, AHeldFigureWithoutARootMotionBoneIsPosedOnce)
{
    Scene scene("No bone");
    Entity* figure = add(scene, Figure::CESIUM_MAN);
    ASSERT_NE(figure, nullptr);
    auto* animator = figure->getComponent<SkeletonAnimator>();
    ASSERT_NE(animator, nullptr);
    animator->setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator->setRootMotionBone(-1);
    for (const bool inEditor : {true, false})
    {
        SCOPED_TRACE(inEditor ? "in the editor" : "in a game");
        animator->setPaused(true);
        scene.update(0.0f, inEditor);
        const uint64_t poses = animator->getPoseGeneration();
        scene.update(0.0f, inEditor);
        EXPECT_EQ(animator->getPoseGeneration(), poses);
    }
}
