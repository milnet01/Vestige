// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_animation_components.cpp
/// @brief 3D_E-1054: IK, animation state machines, rigid bodies and joints can be
///        added in the editor, are saved, and are stepped at runtime.
#include <gtest/gtest.h>

#include "animation/animation_clip.h"
#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "animation/skeleton.h"
#include "animation/skeleton_animator.h"
#include "editor/panels/add_component.h"
#include "physics/joint_component.h"
#include "physics/physics_scene_sync.h"
#include "physics/rigid_body.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "utils/entity_serializer.h"
#include "physics_test_helpers.h"
#include "skeleton_test_helpers.h"

#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

using namespace Vestige;

namespace
{

std::shared_ptr<AnimationClip> holdClip(float duration)
{
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "hold";
    AnimationChannel ch;
    ch.jointIndex = 0;
    ch.targetPath = AnimTargetPath::TRANSLATION;
    ch.interpolation = AnimInterpolation::LINEAR;
    ch.timestamps = {0.0f, duration};
    ch.values = {0, 0, 0, 0, 0, 0};
    clip->m_channels.push_back(ch);
    clip->computeDuration();
    return clip;
}

bool listed(const Entity& e, const ResourceManager& r, const std::string& name)
{
    const auto names = AddComponent::addableNames(e, r);
    return std::find(names.begin(), names.end(), name) != names.end();
}

}

TEST(PhysicsAnimationComponents, AllFourAreInTheAddComponentList)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    ResourceManager r;
    for (const char* n : {"RigidBody", "Joint", "IK", "AnimationStateMachine"})
    {
        EXPECT_TRUE(listed(*e, r, n)) << n;
    }
}

TEST(PhysicsAnimationComponents, SurviveASaveAndLoad)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    ResourceManager r;
    ASSERT_TRUE(AddComponent::addByName("RigidBody", *e, r));
    ASSERT_TRUE(AddComponent::addByName("Joint", *e, r));
    ASSERT_TRUE(AddComponent::addByName("IK", *e, r));
    ASSERT_TRUE(AddComponent::addByName("AnimationStateMachine", *e, r));
    e->getComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC;
    e->getComponent<RigidBody>()->mass = 7.0f;
    e->getComponent<JointComponent>()->connectedEntityId =
        e->addChild(std::make_unique<Entity>("Other"))->getId();
    e->getComponent<IKComponent>()->endJoint = "hand";
    e->getComponent<AnimationStateMachineComponent>()->states.push_back({"idle", 0, 1.0f, true});

    const nlohmann::json j = EntitySerializer::serializeEntity(*e, r);
    Scene out("Out");
    Entity* back = EntitySerializer::deserializeEntity(j, out, r);
    ASSERT_NE(back, nullptr);
    ASSERT_NE(back->getComponent<RigidBody>(), nullptr);
    EXPECT_EQ(back->getComponent<RigidBody>()->motionType, BodyMotionType::DYNAMIC);
    EXPECT_FLOAT_EQ(back->getComponent<RigidBody>()->mass, 7.0f);
    ASSERT_NE(back->getComponent<JointComponent>(), nullptr);
    EXPECT_EQ(back->getComponent<JointComponent>()->connectedEntityId,
              back->getChildren()[0]->getId());
    ASSERT_NE(back->getComponent<IKComponent>(), nullptr);
    EXPECT_EQ(back->getComponent<IKComponent>()->endJoint, "hand");
    ASSERT_NE(back->getComponent<AnimationStateMachineComponent>(), nullptr);
    EXPECT_EQ(back->getComponent<AnimationStateMachineComponent>()->states.size(), 1u);
}

TEST(PhysicsAnimationComponents, StateMachineComponentStartsAndDrivesTheAnimator)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    auto* animator = e->addComponent<SkeletonAnimator>();
    animator->setSkeleton(Testing::makeJointChainSkeleton(1));
    animator->addClip(holdClip(2.0f));
    auto* sm = e->addComponent<AnimationStateMachineComponent>();
    sm->states.push_back({"idle", 0, 1.0f, true});

    EXPECT_FALSE(animator->isPlaying());
    scene.update(0.016f);
    EXPECT_TRUE(sm->machine().isRunning());
    EXPECT_EQ(sm->machine().getCurrentStateName(), "idle");
    EXPECT_TRUE(animator->isPlaying());
}

TEST(PhysicsAnimationComponents, IkMovesTheEndJointToTheTarget)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    auto* animator = e->addComponent<SkeletonAnimator>();
    auto skel = Testing::makeJointChainSkeleton(3, glm::vec3(0.0f, 1.0f, 0.0f));
    skel->m_joints[0].name = "hip";
    skel->m_joints[1].name = "knee";
    skel->m_joints[2].name = "foot";
    skel->buildUpdateOrder();
    animator->setSkeleton(skel);
    animator->addClip(holdClip(2.0f));
    animator->playIndex(0);

    scene.update(0.016f);
    const glm::vec3 before(animator->getJointGlobalTransforms()[2][3]);
    EXPECT_NEAR(before.y, 2.0f, 1e-3f);  // straight leg, no IK yet

    auto* ik = e->addComponent<IKComponent>();
    ik->startJoint = "hip";
    ik->midJoint = "knee";
    ik->endJoint = "foot";
    ik->targetPosition = glm::vec3(1.0f, 1.0f, 0.0f);
    scene.update(0.016f);
    const glm::vec3 after(animator->getJointGlobalTransforms()[2][3]);
    EXPECT_LT(glm::length(after - ik->targetPosition), 1e-3f);
}

namespace
{

/// A limb below a body joint, turned a different way at every joint.
struct TwistedLimb
{
    Scene scene{"Limb"};
    Entity* entity = scene.createEntity("Limb");
    SkeletonAnimator* animator = entity->addComponent<SkeletonAnimator>();
    IKComponent* ik = entity->addComponent<IKComponent>();

    /// @param bodyScale, hipScale The scale of the body joint and of the first limb joint.
    TwistedLimb(const glm::vec3& bodyScale, const glm::vec3& hipScale)
    {
        const char* names[] = {"body", "hip", "knee", "foot"};
        const glm::vec3 places[] = {{0, 1, 0}, {0.2f, 0, 0}, {0, 1, 0.1f}, {0, 1, -0.1f}};
        const glm::vec3 scales[] = {bodyScale, hipScale, glm::vec3(1.0f), glm::vec3(1.0f)};
        auto skeleton = std::make_shared<Skeleton>();
        glm::mat4 global(1.0f);
        for (int i = 0; i < 4; ++i)
        {
            Joint joint;
            joint.name = names[i];
            joint.parentIndex = i - 1;
            const float angle = 0.3f + 0.4f * static_cast<float>(i);
            joint.localBindTransform = glm::translate(glm::mat4(1.0f), places[i])
                * glm::rotate(glm::mat4(1.0f), angle, glm::normalize(glm::vec3(1, 2, i)))
                * glm::scale(glm::mat4(1.0f), scales[i]);
            global = global * joint.localBindTransform;
            joint.inverseBindMatrix = glm::inverse(global);
            skeleton->m_joints.push_back(joint);
        }
        skeleton->m_rootJoints = {0};
        skeleton->buildUpdateOrder();
        animator->setSkeleton(skeleton);
        ik->startJoint = "hip";
        ik->midJoint = "knee";
        ik->endJoint = "foot";
    }

    /// Plays a clip that scales one joint and moves nothing else.
    void playScaleClip(int joint, const glm::vec3& scale)
    {
        auto clip = std::make_shared<AnimationClip>();
        clip->m_name = "scale";
        AnimationChannel channel;
        channel.jointIndex = joint;
        channel.targetPath = AnimTargetPath::SCALE;
        channel.timestamps = {0.0f, 1.0f};
        channel.values = {scale.x, scale.y, scale.z, scale.x, scale.y, scale.z};
        clip->m_channels.push_back(channel);
        clip->computeDuration();
        animator->addClip(clip);
        animator->playIndex(0);
    }

    glm::mat4 joint(int index) const
    {
        return animator->getJointGlobalTransforms()[static_cast<size_t>(index)];
    }

    void expectFinite() const
    {
        for (const glm::mat4& bone : animator->getBoneMatrices())
        {
            for (int i = 0; i < 16; ++i)
            {
                ASSERT_TRUE(std::isfinite(bone[i / 4][i % 4]));
            }
        }
    }
};

const glm::vec3 ONE(1.0f);
const glm::vec3 MIRRORED(-1.0f, 1.0f, 1.0f);

} // namespace

// 3D_E-1481: the joints below a mirrored one, or a mirrored joint itself.
TEST(PhysicsAnimationComponents, IkReachesOnAMirroredLimb_1481)
{
    const std::pair<glm::vec3, glm::vec3> scales[] = {
        {ONE, ONE}, {MIRRORED, ONE}, {ONE, MIRRORED}, {MIRRORED, MIRRORED}};
    for (const auto& [body, hip] : scales)
    {
        SCOPED_TRACE(body.x < 0.0f ? "mirrored body" : "plain body");
        SCOPED_TRACE(hip.x < 0.0f ? "mirrored hip" : "plain hip");
        TwistedLimb limb(body, hip);
        limb.playScaleClip(3, ONE);
        limb.ik->targetPosition = glm::vec3(0.6f, 0.4f, 0.9f);
        limb.scene.update(0.016f);
        EXPECT_LT(glm::length(glm::vec3(limb.joint(3)[3]) - limb.ik->targetPosition), 1e-3f);

        // What pointed forward at rest points at the target.
        TwistedLimb looking(body, hip);
        const glm::vec3 front = glm::inverse(glm::mat3(looking.joint(1))) * glm::vec3(0, 0, 1);
        looking.playScaleClip(3, ONE);
        looking.ik->mode = IKComponent::Mode::LOOK_AT;
        looking.ik->maxAngleDeg = 180.0f;
        looking.ik->targetPosition = glm::vec3(3.0f, 2.0f, 1.0f);
        looking.scene.update(0.016f);
        const glm::vec3 wanted =
            glm::normalize(looking.ik->targetPosition - glm::vec3(looking.joint(1)[3]));
        EXPECT_GT(glm::dot(glm::normalize(glm::mat3(looking.joint(1)) * front), wanted), 0.9999f);
    }
}

// 3D_E-1481: a joint scaled to nothing hides what hangs from it.
TEST(PhysicsAnimationComponents, IkOnAHiddenJointStaysFinite_1481)
{
    for (const auto mode : {IKComponent::Mode::TWO_BONE, IKComponent::Mode::LOOK_AT})
    {
        for (const glm::vec3& scale : {glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 1.0f)})
        {
            for (const int hidden : {0, 1})
            {
                for (const bool driven : {false, true})
                {
                    TwistedLimb limb(ONE, ONE);
                    limb.playScaleClip(hidden, scale);
                    limb.ik->mode = mode;
                    limb.ik->targetPosition = glm::vec3(0.6f, 0.4f, 0.9f);
                    // A driver has the pose read back from its matrices first.
                    limb.animator->setDriven(driven);
                    limb.scene.update(0.016f);
                    limb.animator->finishDrivenPose();
                    limb.expectFinite();
                }
            }
        }
    }
}

class SceneSyncTest : public ::Vestige::Testing::PhysicsWorldFixture {};

TEST_F(SceneSyncTest, RigidBodyAndJointGetLiveJoltObjects)
{
    Scene scene("T");
    ResourceManager r;
    Entity* a = scene.createEntity("A");
    Entity* b = scene.createEntity("B");
    a->transform.position = glm::vec3(0, 3, 0);
    b->transform.position = glm::vec3(2, 3, 0);
    ASSERT_TRUE(AddComponent::addByName("RigidBody", *a, r));
    ASSERT_TRUE(AddComponent::addByName("RigidBody", *b, r));
    a->getComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC;
    b->getComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC;
    ASSERT_TRUE(AddComponent::addByName("Joint", *a, r));
    a->getComponent<JointComponent>()->type = ConstraintType::FIXED;
    a->getComponent<JointComponent>()->connectedEntityId = b->getId();

    EXPECT_FALSE(a->getComponent<RigidBody>()->hasBody());
    PhysicsSceneSync::step(scene, world);
    EXPECT_TRUE(a->getComponent<RigidBody>()->hasBody());
    EXPECT_TRUE(b->getComponent<RigidBody>()->hasBody());
    EXPECT_TRUE(a->getComponent<JointComponent>()->isCreated());
    EXPECT_EQ(world.getConstraintHandles().size(), 1u);
}

TEST(PhysicsAnimationComponents, HostileSceneValuesAreMadeUsable)
{
    nlohmann::json entityJson;
    entityJson["name"] = "Hostile";
    nlohmann::json& comps = entityJson["components"];
    comps["RigidBody"] = {{"mass", 1.0e300}, {"friction", -5.0}, {"restitution", 7.0},
                          {"shapeSize", nlohmann::json::array({0.0, -1.0, 1.0e300})},
                          {"motionType", 1.0e300}};
    comps["Joint"] = {{"axis", nlohmann::json::array({0.0, 0.0, 0.0})},
                      {"pivotOffset", nlohmann::json::array({"x", 1.0, 2.0})},
                      {"limitMin", 1.0e300}, {"limitMax", -1.0e300}};
    comps["IK"] = {{"maxAngleDeg", 1.0e300}, {"weight", 1.0e300}};
    nlohmann::json states = nlohmann::json::array();
    for (int i = 0; i < 5000; ++i)
    {
        states.push_back({{"name", "s"}, {"playbackSpeed", 1.0e300}});
    }
    comps["AnimationStateMachine"] = {{"states", states}};

    Scene scene("Hostile");
    ResourceManager resources;
    Entity* e = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(e, nullptr);

    auto* rb = e->getComponent<RigidBody>();
    ASSERT_NE(rb, nullptr);
    EXPECT_TRUE(std::isfinite(rb->mass));
    EXPECT_GE(rb->friction, 0.0f);
    EXPECT_LE(rb->restitution, 1.0f);
    for (int i = 0; i < 3; ++i)
    {
        EXPECT_TRUE(std::isfinite(rb->shapeSize[i]));
        EXPECT_GT(rb->shapeSize[i], 0.0f);
    }

    auto* joint = e->getComponent<JointComponent>();
    ASSERT_NE(joint, nullptr);
    EXPECT_GT(glm::length(joint->axis), 0.5f);
    EXPECT_TRUE(std::isfinite(joint->limitMin));
    EXPECT_LE(joint->limitMin, joint->limitMax);

    auto* ik = e->getComponent<IKComponent>();
    ASSERT_NE(ik, nullptr);
    EXPECT_TRUE(std::isfinite(ik->maxAngleDeg));

    auto* sm = e->getComponent<AnimationStateMachineComponent>();
    ASSERT_NE(sm, nullptr);
    EXPECT_LE(sm->states.size(), 256u);
    for (const AnimState& s : sm->states)
    {
        EXPECT_TRUE(std::isfinite(s.playbackSpeed));
    }
}
