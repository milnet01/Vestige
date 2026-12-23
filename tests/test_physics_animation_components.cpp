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

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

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
    // The end joint swings toward the target: from 1.41 away to well under 1.
    // (The solver's own accuracy is covered by test_ik_solver.cpp.)
    EXPECT_LT(glm::length(after - ik->targetPosition), 0.6f);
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
