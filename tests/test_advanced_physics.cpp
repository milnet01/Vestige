// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_advanced_physics.cpp
/// @brief Unit tests for Batch 12: Ragdoll, Interaction, Fracture, Dismemberment.

#include <gtest/gtest.h>

#include "experimental/physics/ragdoll_preset.h"
#include "experimental/physics/ragdoll.h"
#include "experimental/physics/grab_system.h"
#include "experimental/physics/fracture.h"
#include "physics/deformable_mesh.h"
#include "experimental/physics/breakable_component.h"
#include "experimental/physics/dismemberment_zones.h"
#include "experimental/physics/dismemberment.h"
#include "scene/interactable_component.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "renderer/camera.h"
#include "scene/scene.h"
#include "animation/skeleton.h"
#include "renderer/mesh.h"
#include "utils/aabb.h"
#include "core/logger.h"

using namespace Vestige;

// ============================================================
// Helper: Create a simple test skeleton
// ============================================================

static std::shared_ptr<Skeleton> createTestSkeleton()
{
    auto skeleton = std::make_shared<Skeleton>();

    // Simple humanoid-like skeleton
    // 0: Hips (root)
    // 1: Spine
    // 2: Chest
    // 3: Head
    // 4: LeftUpperArm
    // 5: LeftLowerArm
    // 6: LeftHand
    // 7: RightUpperArm
    // 8: RightLowerArm
    // 9: RightHand
    // 10: LeftUpperLeg
    // 11: LeftLowerLeg
    // 12: LeftFoot
    // 13: RightUpperLeg
    // 14: RightLowerLeg
    // 15: RightFoot

    auto addJoint = [&](const std::string& name, int parent)
    {
        Joint joint;
        joint.name = name;
        joint.parentIndex = parent;
        joint.inverseBindMatrix = glm::mat4(1.0f);
        joint.localBindTransform = glm::mat4(1.0f);
        skeleton->m_joints.push_back(joint);
    };

    addJoint("Hips", -1);          // 0
    addJoint("Spine", 0);          // 1
    addJoint("Chest", 1);         // 2
    addJoint("Head", 2);          // 3
    addJoint("LeftUpperArm", 2);  // 4
    addJoint("LeftLowerArm", 4);  // 5
    addJoint("LeftHand", 5);      // 6
    addJoint("RightUpperArm", 2); // 7
    addJoint("RightLowerArm", 7); // 8
    addJoint("RightHand", 8);     // 9
    addJoint("LeftUpperLeg", 0);  // 10
    addJoint("LeftLowerLeg", 10); // 11
    addJoint("LeftFoot", 11);     // 12
    addJoint("RightUpperLeg", 0); // 13
    addJoint("RightLowerLeg", 13);// 14
    addJoint("RightFoot", 14);    // 15

    return skeleton;
}

/// Create identity bone matrices (16 joints)
static std::vector<glm::mat4> createIdentityBoneMatrices(int count = 16)
{
    std::vector<glm::mat4> matrices(static_cast<size_t>(count), glm::mat4(1.0f));

    // Give some spatial variation
    matrices[0] = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0));  // Hips at y=1
    matrices[1] = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1.2f, 0)); // Spine
    matrices[2] = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1.4f, 0)); // Chest
    matrices[3] = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1.7f, 0)); // Head
    matrices[4] = glm::translate(glm::mat4(1.0f), glm::vec3(-0.2f, 1.4f, 0)); // LUpperArm
    matrices[5] = glm::translate(glm::mat4(1.0f), glm::vec3(-0.5f, 1.4f, 0)); // LLowerArm
    matrices[6] = glm::translate(glm::mat4(1.0f), glm::vec3(-0.8f, 1.4f, 0)); // LHand
    matrices[7] = glm::translate(glm::mat4(1.0f), glm::vec3(0.2f, 1.4f, 0));  // RUpperArm
    matrices[8] = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 1.4f, 0));  // RLowerArm
    matrices[9] = glm::translate(glm::mat4(1.0f), glm::vec3(0.8f, 1.4f, 0));  // RHand
    matrices[10] = glm::translate(glm::mat4(1.0f), glm::vec3(-0.1f, 0.6f, 0));// LUpperLeg
    matrices[11] = glm::translate(glm::mat4(1.0f), glm::vec3(-0.1f, 0.3f, 0));// LLowerLeg
    matrices[12] = glm::translate(glm::mat4(1.0f), glm::vec3(-0.1f, 0.0f, 0));// LFoot
    matrices[13] = glm::translate(glm::mat4(1.0f), glm::vec3(0.1f, 0.6f, 0)); // RUpperLeg
    matrices[14] = glm::translate(glm::mat4(1.0f), glm::vec3(0.1f, 0.3f, 0)); // RLowerLeg
    matrices[15] = glm::translate(glm::mat4(1.0f), glm::vec3(0.1f, 0.0f, 0)); // RFoot

    return matrices;
}

/// Create a simple box mesh for fracture testing
static void createBoxVerticesAndIndices(
    std::vector<glm::vec3>& outPositions,
    std::vector<uint32_t>& outIndices)
{
    // Unit cube centered at origin
    outPositions = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
        {0.5f,  0.5f, -0.5f}, {-0.5f,  0.5f, -0.5f},
        {-0.5f, -0.5f,  0.5f}, {0.5f, -0.5f,  0.5f},
        {0.5f,  0.5f,  0.5f}, {-0.5f,  0.5f,  0.5f}
    };

    outIndices = {
        // Front
        0, 1, 2,  0, 2, 3,
        // Back
        5, 4, 7,  5, 7, 6,
        // Left
        4, 0, 3,  4, 3, 7,
        // Right
        1, 5, 6,  1, 6, 2,
        // Top
        3, 2, 6,  3, 6, 7,
        // Bottom
        4, 5, 1,  4, 1, 0
    };
}

/// Create skinned vertices with bone weights for dismemberment testing
static std::vector<Vertex> createSkinnedVertices()
{
    std::vector<Vertex> vertices;

    // Create vertices along a vertical line, weighted to different bones
    // Body vertices (weighted to Hips=0, Spine=1, Chest=2)
    for (int i = 0; i < 5; ++i)
    {
        Vertex v;
        v.position = glm::vec3(0.0f, static_cast<float>(i) * 0.3f, 0.0f);
        v.normal = glm::vec3(0, 0, 1);
        v.boneIds = glm::ivec4(0, 1, 0, 0);
        v.boneWeights = glm::vec4(0.7f, 0.3f, 0.0f, 0.0f);
        vertices.push_back(v);
    }

    // Left arm vertices (weighted to LeftUpperArm=4, LeftLowerArm=5)
    for (int i = 0; i < 5; ++i)
    {
        Vertex v;
        v.position = glm::vec3(-0.5f - static_cast<float>(i) * 0.2f, 1.4f, 0.0f);
        v.normal = glm::vec3(0, 0, 1);
        v.boneIds = glm::ivec4(4, 5, 0, 0);
        v.boneWeights = glm::vec4(0.6f, 0.4f, 0.0f, 0.0f);
        vertices.push_back(v);
    }

    return vertices;
}

// ============================================================
// RAGDOLL PRESET TESTS
// ============================================================

class RagdollPresetTest : public ::testing::Test {};

TEST_F(RagdollPresetTest, CreateHumanoidPreset)
{
    RagdollPreset preset = RagdollPreset::createHumanoid();

    EXPECT_EQ(preset.name, "Humanoid");
    EXPECT_EQ(preset.joints.size(), 16u);

    // Check first joint is Hips
    EXPECT_EQ(preset.joints[0].boneName, "Hips");
    EXPECT_GT(preset.joints[0].mass, 0.0f);
}

TEST_F(RagdollPresetTest, CreateSimplePreset)
{
    auto skeleton = createTestSkeleton();
    RagdollPreset preset = RagdollPreset::createSimple(*skeleton);

    EXPECT_EQ(preset.name, "Simple");
    EXPECT_EQ(preset.joints.size(), 16u);

    // All joints should have capsule shape
    for (const auto& joint : preset.joints)
    {
        EXPECT_EQ(joint.shapeType, RagdollShapeType::CAPSULE);
        EXPECT_GT(joint.mass, 0.0f);
    }
}

TEST_F(RagdollPresetTest, HumanoidJointLimitsAreReasonable)
{
    RagdollPreset preset = RagdollPreset::createHumanoid();

    for (const auto& joint : preset.joints)
    {
        // Swing limits should be non-negative
        EXPECT_GE(joint.normalHalfCone, 0.0f);
        EXPECT_GE(joint.planeHalfCone, 0.0f);

        // Twist limits should have min <= max
        EXPECT_LE(joint.twistMin, joint.twistMax);

        // Mass should be positive
        EXPECT_GT(joint.mass, 0.0f);
    }
}

TEST_F(RagdollPresetTest, PresetBoneNamesMatchSkeleton)
{
    auto skeleton = createTestSkeleton();
    RagdollPreset preset = RagdollPreset::createHumanoid();

    int matched = 0;
    for (const auto& joint : preset.joints)
    {
        if (skeleton->findJoint(joint.boneName) >= 0)
        {
            ++matched;
        }
    }

    EXPECT_EQ(matched, 16);
}

// ============================================================
// RAGDOLL TESTS (no physics system — just construction)
// ============================================================

class RagdollTest : public ::testing::Test {};

TEST_F(RagdollTest, DefaultState)
{
    Ragdoll ragdoll;
    EXPECT_FALSE(ragdoll.isCreated());
    EXPECT_EQ(ragdoll.getState(), RagdollState::INACTIVE);
    EXPECT_EQ(ragdoll.getBodyCount(), 0);
    EXPECT_FALSE(ragdoll.isPhysicsActive());
}

TEST_F(RagdollTest, DestroyWithoutCreate)
{
    Ragdoll ragdoll;
    ragdoll.destroy();  // Should not crash
    EXPECT_FALSE(ragdoll.isCreated());
}

TEST_F(RagdollTest, GetBodyIdForInvalidJoint)
{
    Ragdoll ragdoll;
    JPH::BodyID body = ragdoll.getBodyIdForJoint(0);
    EXPECT_TRUE(body.IsInvalid());
}

TEST_F(RagdollTest, RootTransformDefaultValues)
{
    Ragdoll ragdoll;
    glm::vec3 pos = ragdoll.getRootPosition();
    EXPECT_FLOAT_EQ(pos.x, 0.0f);
    EXPECT_FLOAT_EQ(pos.y, 0.0f);
    EXPECT_FLOAT_EQ(pos.z, 0.0f);

    glm::quat rot = ragdoll.getRootRotation();
    EXPECT_FLOAT_EQ(rot.w, 1.0f);
    EXPECT_FLOAT_EQ(rot.x, 0.0f);
}

TEST_F(RagdollTest, MotorStrengthClamp)
{
    Ragdoll ragdoll;
    ragdoll.setMotorStrength(2.0f);
    EXPECT_FLOAT_EQ(ragdoll.getMotorStrength(), 1.0f);

    ragdoll.setMotorStrength(-1.0f);
    EXPECT_FLOAT_EQ(ragdoll.getMotorStrength(), 0.0f);

    ragdoll.setMotorStrength(0.5f);
    EXPECT_FLOAT_EQ(ragdoll.getMotorStrength(), 0.5f);
}

// C-705: a cyclic parent chain made the ragdoll's parent walk loop forever.
TEST_F(RagdollTest, CyclicParentChainDoesNotHangCreate_C705)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    auto skeleton = createTestSkeleton();
    skeleton->m_joints[1].parentIndex = 2;  // Spine -> Chest -> Spine
    skeleton->m_joints[2].parentIndex = 1;

    RagdollPreset preset;
    preset.name = "HeadOnly";
    RagdollJointDef head;
    head.boneName = "Head";  // its parent chain (Chest, Spine, Chest, ...) holds no preset bone
    preset.joints.push_back(head);

    Ragdoll ragdoll;
    ragdoll.create(world, *skeleton, preset, createIdentityBoneMatrices());  // must return
    ragdoll.destroy();
}

// C-328: a ragdoll that outlived its world released its bodies through a
// freed physics system.
TEST_F(RagdollTest, WorldShutdownReleasesAnInactiveRagdoll_C328)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto skeleton = createTestSkeleton();

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createHumanoid(),
                               createIdentityBoneMatrices()));
    world.shutdown();

    EXPECT_FALSE(ragdoll.isCreated());
    ragdoll.destroy();  // safe after the world is gone
}

TEST_F(RagdollTest, WorldShutdownReleasesAnActiveRagdoll_C328)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto skeleton = createTestSkeleton();

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createHumanoid(),
                               createIdentityBoneMatrices()));
    ragdoll.activate();
    world.shutdown();

    EXPECT_FALSE(ragdoll.isCreated());
}

// --- Review 2026-12-03, batch 10: ragdoll pose and constraint fixes ---

static glm::vec3 ragdollBodyPosition(PhysicsWorld& world, const Ragdoll& ragdoll, int joint)
{
    JPH::RVec3 p = world.getBodyInterface().GetPosition(ragdoll.getBodyIdForJoint(joint));
    return glm::vec3(static_cast<float>(p.GetX()), static_cast<float>(p.GetY()),
                     static_cast<float>(p.GetZ()));
}

static glm::quat ragdollBodyRotation(PhysicsWorld& world, const Ragdoll& ragdoll, int joint)
{
    JPH::Quat q = world.getBodyInterface().GetRotation(ragdoll.getBodyIdForJoint(joint));
    return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
}

static void addRagdollTestJoint(Skeleton& skeleton, const std::string& name, int parent,
                                const glm::vec3& localOffset)
{
    Joint joint;
    joint.name = name;
    joint.parentIndex = parent;
    // Identity inverse bind matrices make every bone matrix the joint's world
    // transform, so a test can read positions straight out of it.
    joint.inverseBindMatrix = glm::mat4(1.0f);
    joint.localBindTransform = glm::translate(glm::mat4(1.0f), localOffset);
    skeleton.m_joints.push_back(joint);
    if (parent < 0)
    {
        skeleton.m_rootJoints.push_back(static_cast<int>(skeleton.m_joints.size()) - 1);
    }
}

// C-181: Jolt's GetPose returns the root body's position apart from the body
// matrices; getBoneMatrices dropped it, so the mesh drew about the origin.
TEST_F(RagdollTest, BoneMatricesKeepTheRootPosition_C181)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto skeleton = createTestSkeleton();
    const std::vector<glm::mat4> bind = createIdentityBoneMatrices();  // Hips at y = 1

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createHumanoid(), bind));

    std::vector<glm::mat4> bones;
    ragdoll.getBoneMatrices(bones);
    ASSERT_EQ(bones.size(), bind.size());
    for (size_t i = 0; i < bind.size(); ++i)
    {
        EXPECT_LT(glm::distance(glm::vec3(bones[i][3]), glm::vec3(bind[i][3])), 1e-4f)
            << skeleton->m_joints[i].name;
    }
}

// C-182: a joint with no body followed only a parent that had one; a deeper
// joint (a body, then two joints without one) stayed at identity.
TEST_F(RagdollTest, JointsWithoutBodiesFollowTheNearestBody_C182)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Skeleton skeleton;
    addRagdollTestJoint(skeleton, "Hips", -1, glm::vec3(0.0f));
    addRagdollTestJoint(skeleton, "Spine", 0, glm::vec3(0.0f, 0.2f, 0.0f));
    addRagdollTestJoint(skeleton, "Chest", 1, glm::vec3(0.0f, 0.2f, 0.0f));
    addRagdollTestJoint(skeleton, "Neck", 2, glm::vec3(0.0f, 0.2f, 0.0f));
    const std::vector<glm::mat4> bind = {
        glm::mat4(1.0f),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.2f, 0.0f)),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.4f, 0.0f)),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.6f, 0.0f)),
    };

    RagdollPreset preset;  // only the hips get a body
    RagdollJointDef hips;
    hips.boneName = "Hips";
    hips.shapeType = RagdollShapeType::SPHERE;
    preset.joints.push_back(hips);

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, skeleton, preset, bind));

    // Turn the hips a quarter turn about Z; the root stays at the origin.
    world.getBodyInterface().SetRotation(ragdoll.getBodyIdForJoint(0),
                                         JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), glm::half_pi<float>()),
                                         JPH::EActivation::DontActivate);

    std::vector<glm::mat4> bones;
    ragdoll.getBoneMatrices(bones);
    ASSERT_EQ(bones.size(), 4u);
    EXPECT_LT(glm::distance(glm::vec3(bones[1][3]), glm::vec3(-0.2f, 0.0f, 0.0f)), 1e-4f);
    EXPECT_LT(glm::distance(glm::vec3(bones[2][3]), glm::vec3(-0.4f, 0.0f, 0.0f)), 1e-4f);
    EXPECT_LT(glm::distance(glm::vec3(bones[3][3]), glm::vec3(-0.6f, 0.0f, 0.0f)), 1e-4f);
}

// C-241: Jolt needs a skeleton's parents before their children, but the
// ragdoll added parts in preset order. createSimple follows storage order,
// which some glTF exporters put child-first.
TEST_F(RagdollTest, PartsListedChildFirstStillJoinTheirParent_C241)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Skeleton skeleton;
    addRagdollTestJoint(skeleton, "Forearm", 1, glm::vec3(0.0f, -0.3f, 0.0f));
    addRagdollTestJoint(skeleton, "Shoulder", -1, glm::vec3(0.0f, 1.5f, 0.0f));
    const std::vector<glm::mat4> bind = {
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.2f, 0.0f)),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.5f, 0.0f)),
    };

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, skeleton, RagdollPreset::createSimple(skeleton), bind));
    ASSERT_EQ(ragdoll.getBodyCount(), 2);

    const JPH::Skeleton* joltSkeleton = ragdoll.getJoltSkeleton();
    ASSERT_NE(joltSkeleton, nullptr);
    EXPECT_TRUE(joltSkeleton->AreJointsCorrectlyOrdered());
    const int forearm = joltSkeleton->GetJointIndex("Forearm");
    const int shoulder = joltSkeleton->GetJointIndex("Shoulder");
    ASSERT_GE(forearm, 0);
    ASSERT_GE(shoulder, 0);
    EXPECT_EQ(joltSkeleton->GetJoint(forearm).mParentJointIndex, shoulder);

    // Hold the shoulder still and let gravity act: the forearm hangs from it
    // only if the constraint joins the right pair.
    ragdoll.activate();
    ragdoll.setPartMotionType(1, false);
    for (int step = 0; step < 30; ++step)
    {
        world.update(world.getFixedTimestep());
    }
    EXPECT_NEAR(glm::distance(ragdollBodyPosition(world, ragdoll, 0),
                              ragdollBodyPosition(world, ragdoll, 1)), 0.3f, 0.02f);
}

// C-243: capsules run along the bone's local Y, but the joint's twist axis
// was its local X, so a spin along the limb met the wide swing cone instead
// of the tight twist limit.
TEST_F(RagdollTest, TwistLimitActsAlongTheCapsule_C243)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Skeleton skeleton;
    addRagdollTestJoint(skeleton, "Shoulder", -1, glm::vec3(0.0f, 1.0f, 0.0f));
    addRagdollTestJoint(skeleton, "Arm", 0, glm::vec3(0.0f, -0.5f, 0.0f));
    const std::vector<glm::mat4> bind = {
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.5f, 0.0f)),
    };

    RagdollPreset preset;
    RagdollJointDef shoulder;
    shoulder.boneName = "Shoulder";
    shoulder.shapeType = RagdollShapeType::SPHERE;
    shoulder.shapeSize = glm::vec3(0.05f, 0.0f, 0.0f);
    preset.joints.push_back(shoulder);
    RagdollJointDef arm;
    arm.boneName = "Arm";
    arm.shapeType = RagdollShapeType::CAPSULE;
    arm.shapeSize = glm::vec3(0.03f, 0.1f, 0.0f);
    arm.normalHalfCone = glm::radians(60.0f);
    arm.planeHalfCone = glm::radians(60.0f);
    arm.twistMin = glm::radians(-5.0f);
    arm.twistMax = glm::radians(5.0f);
    preset.joints.push_back(arm);

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, skeleton, preset, bind));
    ragdoll.activate();
    ragdoll.setPartMotionType(0, false);  // hold the shoulder still

    // Spin the arm about its own length (the capsule's axis).
    world.getBodyInterface().SetAngularVelocity(ragdoll.getBodyIdForJoint(1),
                                                JPH::Vec3(0.0f, 6.0f, 0.0f));
    for (int step = 0; step < 30; ++step)
    {
        world.update(world.getFixedTimestep());
    }

    const float turnedDeg = glm::degrees(glm::angle(ragdollBodyRotation(world, ragdoll, 1)));
    EXPECT_LT(turnedDeg, 15.0f) << "the twist limit is +/-5 degrees about the capsule";
}

// C-242 / C-183: nothing could set KINEMATIC, and the target pose reached
// Jolt as world matrices where it reads parent-relative joint states, so a
// child's target was composed with its parent's a second time.
TEST_F(RagdollTest, KinematicDriveMovesBodiesOntoThePose_C242_C183)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto skeleton = createTestSkeleton();
    const std::vector<glm::mat4> bind = createIdentityBoneMatrices();

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createHumanoid(), bind));
    ragdoll.activate();
    ragdoll.setKinematic(true);
    EXPECT_EQ(ragdoll.getState(), RagdollState::KINEMATIC);

    // Carry the whole character a quarter turn about Y and 3 m along X.
    const glm::mat4 carry =
        glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0.0f, 0.0f)) *
        glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    std::vector<glm::mat4> target(bind.size());
    for (size_t i = 0; i < bind.size(); ++i)
    {
        target[i] = carry * bind[i];
    }

    const float dt = world.getFixedTimestep();
    ragdoll.driveToPose(target, dt);
    world.update(dt);
    EXPECT_EQ(ragdoll.getState(), RagdollState::KINEMATIC);

    std::vector<glm::mat4> bones;
    ragdoll.getBoneMatrices(bones);
    ASSERT_EQ(bones.size(), target.size());
    for (size_t i = 0; i < target.size(); ++i)
    {
        const int joint = static_cast<int>(i);
        const glm::vec3 want(target[i][3]);
        EXPECT_LT(glm::distance(ragdollBodyPosition(world, ragdoll, joint), want), 1e-3f)
            << skeleton->m_joints[i].name;
        EXPECT_GT(std::abs(glm::dot(ragdollBodyRotation(world, ragdoll, joint),
                                    glm::quat_cast(target[i]))), 0.9999f)
            << skeleton->m_joints[i].name;
        EXPECT_LT(glm::distance(glm::vec3(bones[i][3]), want), 1e-3f)
            << skeleton->m_joints[i].name;
    }

    ragdoll.setKinematic(false);
    EXPECT_EQ(ragdoll.getState(), RagdollState::ACTIVE);
}

// C-183, motor drive: Jolt reads each joint state as the part's rotation
// relative to its parent part. Turning the whole target pose leaves every
// relative rotation at identity, so with the hips held no limb may twist.
TEST_F(RagdollTest, MotorDriveTargetsRotationRelativeToTheParent_C183)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto skeleton = createTestSkeleton();
    const std::vector<glm::mat4> bind = createIdentityBoneMatrices();

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createHumanoid(), bind));
    ragdoll.activate();
    ragdoll.setPartMotionType(0, false);  // hold the hips still

    const glm::vec3 hips(bind[0][3]);
    const glm::mat4 turn = glm::translate(glm::mat4(1.0f), hips) *
                           glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)) *
                           glm::translate(glm::mat4(1.0f), -hips);
    std::vector<glm::mat4> target(bind.size());
    for (size_t i = 0; i < bind.size(); ++i)
    {
        target[i] = turn * bind[i];
    }

    const float dt = world.getFixedTimestep();
    for (int step = 0; step < 60; ++step)
    {
        ragdoll.driveToPose(target, dt);
        world.update(dt);
    }
    EXPECT_EQ(ragdoll.getState(), RagdollState::POWERED);

    // Twist of the left upper arm (4) about its bone axis, relative to the chest (2).
    const glm::quat relative = glm::inverse(ragdollBodyRotation(world, ragdoll, 2)) *
                               ragdollBodyRotation(world, ragdoll, 4);
    float twistDeg = glm::degrees(2.0f * std::atan2(relative.y, relative.w));
    if (twistDeg > 180.0f)
    {
        twistDeg -= 360.0f;
    }
    if (twistDeg < -180.0f)
    {
        twistDeg += 360.0f;
    }
    EXPECT_LT(std::abs(twistDeg), 10.0f);
}

static float ragdollTurnAboutDeg(const glm::quat& q, const glm::vec3& axis)
{
    // Signed angle of q's rotation about a unit axis (its twist component).
    float deg = glm::degrees(2.0f * std::atan2(glm::dot(glm::vec3(q.x, q.y, q.z), axis), q.w));
    if (deg > 180.0f)
    {
        deg -= 360.0f;
    }
    if (deg < -180.0f)
    {
        deg += 360.0f;
    }
    return deg;
}

/// A held thigh and a shin using the humanoid preset's knee limits.
/// Spins the shin about its local X and returns how far it turned.
static float spinHumanoidShinDeg(float angularVelocityX)
{
    PhysicsWorld world;
    EXPECT_TRUE(world.initialize());
    Skeleton skeleton;
    addRagdollTestJoint(skeleton, "Thigh", -1, glm::vec3(0.0f, 1.0f, 0.0f));
    addRagdollTestJoint(skeleton, "Shin", 0, glm::vec3(0.0f, -0.5f, 0.0f));
    const std::vector<glm::mat4> bind = {
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.5f, 0.0f)),
    };

    RagdollPreset preset;
    RagdollJointDef thigh;
    thigh.boneName = "Thigh";
    thigh.shapeType = RagdollShapeType::SPHERE;
    thigh.shapeSize = glm::vec3(0.05f, 0.0f, 0.0f);
    preset.joints.push_back(thigh);
    for (const auto& def : RagdollPreset::createHumanoid().joints)
    {
        if (def.boneName == "LeftLowerLeg")
        {
            RagdollJointDef shin = def;
            shin.boneName = "Shin";
            preset.joints.push_back(shin);
        }
    }

    Ragdoll ragdoll;
    EXPECT_TRUE(ragdoll.create(world, skeleton, preset, bind));
    ragdoll.activate();
    ragdoll.setPartMotionType(0, false);  // hold the thigh still
    world.getBodyInterface().SetAngularVelocity(ragdoll.getBodyIdForJoint(1),
                                                JPH::Vec3(angularVelocityX, 0.0f, 0.0f));
    for (int step = 0; step < 30; ++step)
    {
        world.update(world.getFixedTimestep());
    }
    return ragdollTurnAboutDeg(ragdollBodyRotation(world, ragdoll, 1), glm::vec3(1.0f, 0.0f, 0.0f));
}

// Jolt's swing cone is symmetric, so a knee given 130 degrees could bend
// that far backwards too. The humanoid preset assumes a limb bone's local +Z
// faces the character's front, so a knee bends by turning about local -X.
TEST_F(RagdollTest, HumanoidKneeBendsOneWayOnly)
{
    EXPECT_LT(spinHumanoidShinDeg(4.0f), 5.0f) << "bent backwards";
    EXPECT_LT(spinHumanoidShinDeg(-4.0f), -60.0f) << "did not bend forwards";
}

// A powered ragdoll left its motors driving after deactivate(), so once
// active again it read ACTIVE (limp) but still held the last pose.
TEST_F(RagdollTest, DeactivateTurnsTheMotorsOff)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Skeleton skeleton;
    addRagdollTestJoint(skeleton, "Shoulder", -1, glm::vec3(0.0f, 1.0f, 0.0f));
    addRagdollTestJoint(skeleton, "Arm", 0, glm::vec3(0.0f, -0.5f, 0.0f));
    const std::vector<glm::mat4> bind = {
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)),
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.5f, 0.0f)),
    };
    RagdollPreset preset;
    RagdollJointDef shoulder;
    shoulder.boneName = "Shoulder";
    shoulder.shapeType = RagdollShapeType::SPHERE;
    shoulder.shapeSize = glm::vec3(0.05f, 0.0f, 0.0f);
    preset.joints.push_back(shoulder);
    RagdollJointDef arm;
    arm.boneName = "Arm";
    arm.shapeSize = glm::vec3(0.03f, 0.1f, 0.0f);
    arm.normalHalfCone = glm::radians(60.0f);
    arm.planeHalfCone = glm::radians(60.0f);
    arm.twistMin = glm::radians(-60.0f);
    arm.twistMax = glm::radians(60.0f);
    preset.joints.push_back(arm);

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, skeleton, preset, bind));
    ragdoll.activate();
    ragdoll.driveToPose(bind, world.getFixedTimestep());  // motors now hold the bind pose
    ASSERT_EQ(ragdoll.getState(), RagdollState::POWERED);
    ragdoll.deactivate();
    ragdoll.activate();
    EXPECT_EQ(ragdoll.getState(), RagdollState::ACTIVE);

    // Limp, a spin along the arm carries it to its 60 degree twist limit;
    // a motor still holding the bind pose pulls it back.
    ragdoll.setPartMotionType(0, false);  // hold the shoulder still
    world.getBodyInterface().SetAngularVelocity(ragdoll.getBodyIdForJoint(1),
                                                JPH::Vec3(0.0f, 3.0f, 0.0f));
    for (int step = 0; step < 60; ++step)
    {
        world.update(world.getFixedTimestep());
    }
    EXPECT_GT(ragdollTurnAboutDeg(ragdollBodyRotation(world, ragdoll, 1), glm::vec3(0.0f, 1.0f, 0.0f)),
              45.0f);
}

// deactivate() left kinematic any part setPartMotionType had made kinematic.
TEST_F(RagdollTest, DeactivateLeavesEveryBodyDynamic)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto skeleton = createTestSkeleton();
    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createHumanoid(),
                               createIdentityBoneMatrices()));
    auto& bodies = world.getBodyInterface();
    auto expectAllDynamic = [&](const char* when)
    {
        for (int joint = 0; joint < skeleton->getJointCount(); ++joint)
        {
            EXPECT_EQ(bodies.GetMotionType(ragdoll.getBodyIdForJoint(joint)),
                      JPH::EMotionType::Dynamic)
                << when << ": " << skeleton->m_joints[static_cast<size_t>(joint)].name;
        }
    };

    ragdoll.activate();
    ragdoll.setPartMotionType(3, false);  // the head follows animation
    ragdoll.deactivate();
    expectAllDynamic("after a kinematic part");

    ragdoll.activate();
    ragdoll.setKinematic(true);
    ragdoll.deactivate();
    EXPECT_EQ(ragdoll.getState(), RagdollState::INACTIVE);
    expectAllDynamic("after kinematic mode");
}

// Rigid bodies carry no scale, so a rig whose bind pose holds one (an
// armature at 0.01) skinned at 100 times size.
TEST_F(RagdollTest, ScaledRigSkinsAtItsOwnScale)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const glm::mat4 armature = glm::scale(glm::mat4(1.0f), glm::vec3(0.01f));
    Skeleton skeleton;
    addRagdollTestJoint(skeleton, "Hips", -1, glm::vec3(0.0f, 100.0f, 0.0f));
    skeleton.m_joints[0].localBindTransform = armature * skeleton.m_joints[0].localBindTransform;
    addRagdollTestJoint(skeleton, "Spine", 0, glm::vec3(0.0f, 20.0f, 0.0f));
    addRagdollTestJoint(skeleton, "Chest", 1, glm::vec3(0.0f, 20.0f, 0.0f));
    std::vector<glm::mat4> bind(3);
    bind[0] = skeleton.m_joints[0].localBindTransform;  // hips at y = 1 m
    bind[1] = bind[0] * skeleton.m_joints[1].localBindTransform;
    bind[2] = bind[1] * skeleton.m_joints[2].localBindTransform;
    for (size_t i = 0; i < bind.size(); ++i)
    {
        skeleton.m_joints[i].inverseBindMatrix = glm::inverse(bind[i]);
    }

    RagdollPreset preset;  // bodies on the hips and chest, none on the spine
    for (const char* name : {"Hips", "Chest"})
    {
        RagdollJointDef def;
        def.boneName = name;
        def.shapeType = RagdollShapeType::SPHERE;
        preset.joints.push_back(def);
    }

    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(world, skeleton, preset, bind));

    // Slide the hips 1 m along X: hips and spine skin moved by that much,
    // the chest stays at its bind pose.
    world.getBodyInterface().SetPosition(ragdoll.getBodyIdForJoint(0), JPH::RVec3(1.0f, 1.0f, 0.0f),
                                         JPH::EActivation::DontActivate);
    std::vector<glm::mat4> bones;
    ragdoll.getBoneMatrices(bones);
    ASSERT_EQ(bones.size(), 3u);
    const glm::mat4 moved = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::mat4 expected[3] = {moved, moved, glm::mat4(1.0f)};
    for (int i = 0; i < 3; ++i)
    {
        for (int col = 0; col < 4; ++col)
        {
            EXPECT_LT(glm::length(bones[static_cast<size_t>(i)][col] - expected[i][col]), 1e-3f)
                << skeleton.m_joints[static_cast<size_t>(i)].name << " column " << col;
        }
    }
}

// ============================================================
// INTERACTABLE COMPONENT TESTS
// ============================================================

class InteractableComponentTest : public ::testing::Test {};

TEST_F(InteractableComponentTest, DefaultValues)
{
    InteractableComponent comp;
    EXPECT_EQ(comp.type, InteractionType::GRAB);
    EXPECT_FLOAT_EQ(comp.maxGrabMass, 50.0f);
    EXPECT_FLOAT_EQ(comp.throwForce, 10.0f);
    EXPECT_FLOAT_EQ(comp.grabDistance, 3.0f);
    EXPECT_FLOAT_EQ(comp.holdDistance, 1.5f);
    EXPECT_FALSE(comp.highlighted);
}

TEST_F(InteractableComponentTest, Clone)
{
    InteractableComponent comp;
    comp.type = InteractionType::PUSH;
    comp.throwForce = 20.0f;
    comp.promptText = "Push Me";

    auto cloned = comp.clone();
    auto* clonedComp = dynamic_cast<InteractableComponent*>(cloned.get());
    ASSERT_NE(clonedComp, nullptr);

    EXPECT_EQ(clonedComp->type, InteractionType::PUSH);
    EXPECT_FLOAT_EQ(clonedComp->throwForce, 20.0f);
    EXPECT_EQ(clonedComp->promptText, "Push Me");
}

// ============================================================
// GRAB SYSTEM TESTS
// ============================================================

class GrabSystemTest : public ::testing::Test {};

TEST_F(GrabSystemTest, DefaultState)
{
    GrabSystem system;
    EXPECT_FALSE(system.isHolding());
    EXPECT_EQ(system.getHeldEntity(), nullptr);
    EXPECT_EQ(system.getLookedAtEntity(), nullptr);
}

namespace
{

// A grabbable box two metres in front of a camera at the origin.
struct GrabScene
{
    PhysicsWorld world;
    Scene scene;
    Camera camera{glm::vec3(0.0f)};
    Entity* box = nullptr;

    GrabScene()
    {
        EXPECT_TRUE(world.initialize());
        box = scene.createEntity("Box");
        box->transform.position = camera.getPosition() + camera.getFront() * 2.0f;
        auto* body = box->addComponent<RigidBody>();
        body->motionType = BodyMotionType::DYNAMIC;
        body->shapeType = CollisionShapeType::BOX;
        body->shapeSize = glm::vec3(0.5f);
        box->addComponent<InteractableComponent>();
        scene.update(0.0f);
        body->createBody(world);
    }
};

} // namespace

// 3D_E-0874 (lane-08 grab_system.cpp 22): the destructor cleans up through a
// world pointer that only update() used to set.
TEST_F(GrabSystemTest, GrabBeforeAnyUpdateIsCleanedUpOnDestruction_0874)
{
    GrabScene s;
    {
        GrabSystem system;
        ASSERT_TRUE(system.tryGrab(s.world, s.camera, s.scene));
        EXPECT_EQ(s.world.getConstraintHandles().size(), 1u);
    }
    EXPECT_EQ(s.world.getConstraintHandles().size(), 0u);
}

// 3D_E-0874 (lane-08 grab_system.h 91): the looked-at entity was kept as a
// pointer and read on the next update, after the scene may have deleted it.
TEST_F(GrabSystemTest, DeletedLookedAtEntityIsForgotten_0874)
{
    GrabScene s;
    GrabSystem system;
    system.update(s.world, s.camera, s.scene, 1.0f / 60.0f);
    ASSERT_EQ(system.getLookedAtEntity(), s.box);

    ASSERT_TRUE(s.scene.removeEntity(s.box->getId()));
    EXPECT_EQ(system.getLookedAtEntity(), nullptr);
    system.update(s.world, s.camera, s.scene, 1.0f / 60.0f);  // must not touch the deleted box
    EXPECT_EQ(system.getLookedAtEntity(), nullptr);
}

// C-327: the destructor cleaned up through a world pointer that nothing
// cleared when the world shut down first.
TEST_F(GrabSystemTest, WorldShutdownWhileHoldingLeavesNoDanglingWorld_C327)
{
    GrabScene s;
    GrabSystem system;
    ASSERT_TRUE(system.tryGrab(s.world, s.camera, s.scene));
    s.world.shutdown();
    EXPECT_FALSE(system.isHolding());
}  // the destructor must not touch the shut-down world

TEST_F(GrabSystemTest, CanGrabNeedsGrabTypeAndDistance)
{
    InteractableComponent c;
    c.type = InteractionType::GRAB;
    c.grabDistance = 3.0f;
    EXPECT_TRUE(GrabSystem::canGrab(c, 2.0f));
    EXPECT_FALSE(GrabSystem::canGrab(c, 4.0f));
    c.type = InteractionType::PUSH;
    EXPECT_FALSE(GrabSystem::canGrab(c, 2.0f));
}

TEST_F(GrabSystemTest, MaxLookDistance)
{
    GrabSystem system;
    EXPECT_FLOAT_EQ(system.maxLookDistance, 5.0f);
}

// ============================================================
// FRACTURE TESTS
// ============================================================

class FractureTest : public ::testing::Test {};

TEST_F(FractureTest, GenerateSeeds)
{
    AABB bounds;
    bounds.min = glm::vec3(-1, -1, -1);
    bounds.max = glm::vec3(1, 1, 1);

    auto seeds = Fracture::generateSeeds(bounds, 10, glm::vec3(0, 0, 0), 42);

    EXPECT_EQ(seeds.size(), 10u);

    // All seeds should be within bounds
    for (const auto& s : seeds)
    {
        EXPECT_GE(s.x, -1.0f);
        EXPECT_LE(s.x, 1.0f);
        EXPECT_GE(s.y, -1.0f);
        EXPECT_LE(s.y, 1.0f);
        EXPECT_GE(s.z, -1.0f);
        EXPECT_LE(s.z, 1.0f);
    }
}

TEST_F(FractureTest, GenerateSeedsReproducible)
{
    AABB bounds;
    bounds.min = glm::vec3(-1, -1, -1);
    bounds.max = glm::vec3(1, 1, 1);

    auto seeds1 = Fracture::generateSeeds(bounds, 5, glm::vec3(0.5f, 0, 0), 123);
    auto seeds2 = Fracture::generateSeeds(bounds, 5, glm::vec3(0.5f, 0, 0), 123);

    ASSERT_EQ(seeds1.size(), seeds2.size());
    for (size_t i = 0; i < seeds1.size(); ++i)
    {
        EXPECT_FLOAT_EQ(seeds1[i].x, seeds2[i].x);
        EXPECT_FLOAT_EQ(seeds1[i].y, seeds2[i].y);
        EXPECT_FLOAT_EQ(seeds1[i].z, seeds2[i].z);
    }
}

TEST_F(FractureTest, ComputeVolume)
{
    // Simple tetrahedron: volume = 1/6 * |a . (b x c)|
    std::vector<glm::vec3> positions = {
        {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}
    };

    std::vector<uint32_t> indices = {
        0, 2, 1,  // bottom
        0, 1, 3,  // front
        0, 3, 2,  // left
        1, 2, 3   // right
    };

    float vol = Fracture::computeVolume(positions, indices);
    EXPECT_NEAR(std::abs(vol), 1.0f / 6.0f, 0.01f);
}

TEST_F(FractureTest, ComputeCentroid)
{
    std::vector<glm::vec3> points = {
        {0, 0, 0}, {2, 0, 0}, {0, 2, 0}, {2, 2, 0}
    };

    glm::vec3 c = Fracture::computeCentroid(points);
    EXPECT_FLOAT_EQ(c.x, 1.0f);
    EXPECT_FLOAT_EQ(c.y, 1.0f);
    EXPECT_FLOAT_EQ(c.z, 0.0f);
}

TEST_F(FractureTest, FractureConvexProducesFragments)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    auto result = Fracture::fractureConvex(
        positions, indices, 4, glm::vec3(0, 0, 0), 42);

    EXPECT_TRUE(result.success);
    EXPECT_GE(static_cast<int>(result.fragments.size()), 2);

    // Each fragment should have positive volume
    for (const auto& frag : result.fragments)
    {
        EXPECT_GT(frag.volume, 0.0f);
        EXPECT_FALSE(frag.positions.empty());
        EXPECT_FALSE(frag.indices.empty());
    }
}

TEST_F(FractureTest, FractureWithTooFewFragments)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    auto result = Fracture::fractureConvex(
        positions, indices, 1, glm::vec3(0, 0, 0), 42);

    // 1 fragment is below minimum — should fail
    EXPECT_FALSE(result.success);
}

TEST_F(FractureTest, FractureEmptyMesh)
{
    auto result = Fracture::fractureConvex({}, {}, 4, glm::vec3(0), 0);
    EXPECT_FALSE(result.success);
}

// ============================================================
// DEFORMABLE MESH TESTS
// ============================================================

class DeformableMeshTest : public ::testing::Test {};

TEST_F(DeformableMeshTest, ApplyImpactModifiesVertices)
{
    std::vector<Vertex> vertices;
    for (int i = 0; i < 5; ++i)
    {
        Vertex v;
        v.position = glm::vec3(static_cast<float>(i) * 0.1f, 0, 0);
        v.normal = glm::vec3(0, 1, 0);
        vertices.push_back(v);
    }

    std::vector<glm::vec3> original;
    for (const auto& v : vertices)
    {
        original.push_back(v.position);
    }

    DeformableMesh::applyImpact(vertices, glm::vec3(0.2f, 0, 0),
                                 glm::vec3(0, -1, 0), 0.5f, 0.1f);

    // At least some vertices should have moved
    bool anyMoved = false;
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        if (glm::distance(vertices[i].position, original[i]) > 0.0001f)
        {
            anyMoved = true;
            break;
        }
    }
    EXPECT_TRUE(anyMoved);
}

TEST_F(DeformableMeshTest, ApplyImpactZeroRadius)
{
    std::vector<Vertex> vertices(3);
    vertices[0].position = glm::vec3(0, 0, 0);
    vertices[1].position = glm::vec3(1, 0, 0);
    vertices[2].position = glm::vec3(0, 1, 0);

    auto origPos = vertices[0].position;

    DeformableMesh::applyImpact(vertices, glm::vec3(0), glm::vec3(0, -1, 0), 0.0f, 0.1f);

    // Zero radius — nothing should move
    EXPECT_FLOAT_EQ(vertices[0].position.x, origPos.x);
    EXPECT_FLOAT_EQ(vertices[0].position.y, origPos.y);
}

TEST_F(DeformableMeshTest, RecalculateNormals)
{
    std::vector<Vertex> vertices(3);
    vertices[0].position = glm::vec3(0, 0, 0);
    vertices[1].position = glm::vec3(1, 0, 0);
    vertices[2].position = glm::vec3(0, 1, 0);
    vertices[0].normal = glm::vec3(0);
    vertices[1].normal = glm::vec3(0);
    vertices[2].normal = glm::vec3(0);

    std::vector<uint32_t> indices = {0, 1, 2};

    DeformableMesh::recalculateNormals(vertices, indices);

    // Normal should be (0, 0, 1) for this triangle
    for (const auto& v : vertices)
    {
        EXPECT_NEAR(v.normal.z, 1.0f, 0.01f);
        EXPECT_NEAR(v.normal.x, 0.0f, 0.01f);
        EXPECT_NEAR(v.normal.y, 0.0f, 0.01f);
    }
}

// ============================================================
// BREAKABLE COMPONENT TESTS
// ============================================================

class BreakableComponentTest : public ::testing::Test {};

TEST_F(BreakableComponentTest, DefaultValues)
{
    BreakableComponent comp;
    EXPECT_FALSE(comp.isFractured());
    EXPECT_FLOAT_EQ(comp.breakImpulse, 50.0f);
    EXPECT_EQ(comp.fragmentCount, 8);
    EXPECT_FLOAT_EQ(comp.fragmentLifetime, 5.0f);
}

TEST_F(BreakableComponentTest, Fracture)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    BreakableComponent comp;
    comp.precomputeFragments(positions, indices);
    EXPECT_FALSE(comp.isFractured());

    comp.fracture(glm::vec3(0.4f, 0, 0), glm::vec3(0, 0, comp.breakImpulse));
    EXPECT_TRUE(comp.isFractured());
}

TEST_F(BreakableComponentTest, FractureOnlyOnce)
{
    // Each fracture that happens logs one "Entity fractured" line, so the
    // count of those lines is how many times the component broke.
    const LogLevel previousLevel = Logger::getLevel();
    Logger::setLevel(LogLevel::Info);
    Logger::clearEntries();
    auto fractureLines = []()
    {
        size_t n = 0;
        for (const LogEntry& entry : Logger::getEntries())
        {
            if (entry.message.find("Entity fractured") != std::string::npos)
            {
                ++n;
            }
        }
        return n;
    };

    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    BreakableComponent comp;
    comp.precomputeFragments(positions, indices);
    comp.fracture(glm::vec3(0.4f, 0, 0), glm::vec3(0, 0, comp.breakImpulse));
    EXPECT_TRUE(comp.isFractured());
    EXPECT_EQ(fractureLines(), 1u) << "the first fracture did not happen";

    // Second fracture should be a no-op
    comp.fracture(glm::vec3(-0.4f, 0, 0), glm::vec3(0, 0, 2.0f * comp.breakImpulse));
    EXPECT_TRUE(comp.isFractured());
    EXPECT_EQ(fractureLines(), 1u) << "an already fractured component broke again";
    Logger::setLevel(previousLevel);
}

TEST_F(BreakableComponentTest, Clone)
{
    BreakableComponent comp;
    comp.breakImpulse = 100.0f;
    comp.fragmentCount = 12;
    comp.interiorMaterial = "concrete_interior";

    auto cloned = comp.clone();
    auto* clonedComp = dynamic_cast<BreakableComponent*>(cloned.get());
    ASSERT_NE(clonedComp, nullptr);

    EXPECT_FLOAT_EQ(clonedComp->breakImpulse, 100.0f);
    EXPECT_EQ(clonedComp->fragmentCount, 12);
    EXPECT_EQ(clonedComp->interiorMaterial, "concrete_interior");
    EXPECT_FALSE(clonedComp->isFractured());
}

TEST_F(BreakableComponentTest, PrecomputeFragments)
{
    BreakableComponent comp;
    comp.fragmentCount = 4;

    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    comp.precomputeFragments(positions, indices);

    EXPECT_TRUE(comp.hasPrecomputedFragments());
    EXPECT_GE(static_cast<int>(comp.getFragments().size()), 2);
}

// The seed is a hash of the mesh, so two meshes that differ only in depth
// must not share one (3D_E-0874: z was left out of the hash).
TEST_F(BreakableComponentTest, FractureSeedDependsOnDepth)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    std::vector<glm::vec3> deeper = positions;
    for (auto& p : deeper)
    {
        p.z *= 3.0f;
    }

    BreakableComponent shallow;
    shallow.fragmentCount = 4;
    shallow.precomputeFragments(positions, indices);

    BreakableComponent deep;
    deep.fragmentCount = 4;
    deep.precomputeFragments(deeper, indices);

    EXPECT_NE(shallow.getFractureSeed(), deep.getFractureSeed());
}

// ============================================================
// DISMEMBERMENT ZONES TESTS
// ============================================================

class DismembermentZonesTest : public ::testing::Test {};

TEST_F(DismembermentZonesTest, AddZone)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.boneIndex = 4;
    zone.zoneName = "LeftArm";
    zone.health = 80.0f;
    zone.maxHealth = 80.0f;

    int idx = zones.addZone(zone);
    EXPECT_EQ(idx, 0);
    EXPECT_EQ(zones.getZoneCount(), 1);
    EXPECT_EQ(zones.getZone(0).zoneName, "LeftArm");
}

TEST_F(DismembermentZonesTest, ZeroMaxHealthKeepsVisualScaleFinite)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.boneIndex = 4;
    zone.zoneName = "LeftArm";
    zone.health = 10.0f;
    zone.maxHealth = 0.0f;
    zones.addZone(zone);

    zones.applyDamage(0, 1.0f);
    const float scale = zones.getZone(0).damageVisualScale;
    EXPECT_TRUE(std::isfinite(scale));
    EXPECT_GE(scale, 0.0f);
    EXPECT_LE(scale, 1.0f);
}

TEST_F(DismembermentZonesTest, ApplyDamageAndSever)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.boneIndex = 4;
    zone.zoneName = "LeftArm";
    zone.health = 50.0f;
    zone.maxHealth = 50.0f;

    zones.addZone(zone);

    // Apply some damage — not enough to sever
    EXPECT_FALSE(zones.applyDamage(0, 30.0f));
    EXPECT_FALSE(zones.isZoneSevered(0));
    EXPECT_NEAR(zones.getZone(0).health, 20.0f, 0.01f);

    // Apply enough damage to sever
    EXPECT_TRUE(zones.applyDamage(0, 25.0f));
    EXPECT_TRUE(zones.isZoneSevered(0));
    EXPECT_FLOAT_EQ(zones.getZone(0).health, 0.0f);
}

TEST_F(DismembermentZonesTest, ChildCascade)
{
    DismembermentZones zones;

    DismembermentZone upperArm;
    upperArm.boneIndex = 4;
    upperArm.zoneName = "UpperArm";
    upperArm.health = 50.0f;
    upperArm.maxHealth = 50.0f;
    int upperIdx = zones.addZone(upperArm);

    DismembermentZone lowerArm;
    lowerArm.boneIndex = 5;
    lowerArm.zoneName = "LowerArm";
    lowerArm.health = 50.0f;
    lowerArm.maxHealth = 50.0f;
    int lowerIdx = zones.addZone(lowerArm);

    DismembermentZone hand;
    hand.boneIndex = 6;
    hand.zoneName = "Hand";
    hand.health = 50.0f;
    hand.maxHealth = 50.0f;
    int handIdx = zones.addZone(hand);

    // Set child relationships
    zones.getZone(upperIdx).childZones = {lowerIdx, handIdx};
    zones.getZone(lowerIdx).childZones = {handIdx};

    // Sever the upper arm — should cascade to lower arm and hand
    zones.applyDamage(upperIdx, 100.0f);
    EXPECT_TRUE(zones.isZoneSevered(upperIdx));
    EXPECT_TRUE(zones.isZoneSevered(lowerIdx));
    EXPECT_TRUE(zones.isZoneSevered(handIdx));
}

TEST_F(DismembermentZonesTest, FindZoneForBone)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.boneIndex = 7;
    zones.addZone(zone);

    EXPECT_EQ(zones.findZoneForBone(7), 0);
    EXPECT_EQ(zones.findZoneForBone(99), -1);
}

TEST_F(DismembermentZonesTest, Reset)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.health = 50.0f;
    zone.maxHealth = 50.0f;
    zones.addZone(zone);

    zones.applyDamage(0, 100.0f);
    EXPECT_TRUE(zones.isZoneSevered(0));

    zones.reset();
    EXPECT_FALSE(zones.isZoneSevered(0));
    EXPECT_FLOAT_EQ(zones.getZone(0).health, 50.0f);
}

TEST_F(DismembermentZonesTest, CreateHumanoid)
{
    auto skeleton = createTestSkeleton();
    auto zones = DismembermentZones::createHumanoid(*skeleton);

    // Should have zones for arms, legs, and head
    EXPECT_GE(zones.getZoneCount(), 10);

    // Check that bone indices are valid
    for (int i = 0; i < zones.getZoneCount(); ++i)
    {
        EXPECT_GE(zones.getZone(i).boneIndex, 0);
        EXPECT_LT(zones.getZone(i).boneIndex, skeleton->getJointCount());
    }
}

TEST_F(DismembermentZonesTest, DamageVisualScale)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.health = 100.0f;
    zone.maxHealth = 100.0f;
    zones.addZone(zone);

    EXPECT_FLOAT_EQ(zones.getZone(0).damageVisualScale, 0.0f);

    zones.applyDamage(0, 50.0f);
    EXPECT_NEAR(zones.getZone(0).damageVisualScale, 0.5f, 0.01f);

    zones.applyDamage(0, 50.0f);
    EXPECT_FLOAT_EQ(zones.getZone(0).damageVisualScale, 1.0f);
}

// ============================================================
// DISMEMBERMENT TESTS
// ============================================================

class DismembermentTest : public ::testing::Test {};

TEST_F(DismembermentTest, ClassifyVerticesByBoneWeight)
{
    auto skeleton = createTestSkeleton();
    auto vertices = createSkinnedVertices();

    std::vector<int> side;
    Dismemberment::classifyVertices(
        vertices, 4, *skeleton, 0.1f, side);

    ASSERT_EQ(side.size(), vertices.size());

    // Body vertices (indices 0-4) should be on body side (0)
    for (int i = 0; i < 5; ++i)
    {
        EXPECT_EQ(side[static_cast<size_t>(i)], 0) << "Vertex " << i;
    }

    // Arm vertices (indices 5-9) should be on limb side (1)
    for (int i = 5; i < 10; ++i)
    {
        EXPECT_EQ(side[static_cast<size_t>(i)], 1) << "Vertex " << i;
    }
}

TEST_F(DismembermentTest, SplitAtBoneProducesResult)
{
    auto skeleton = createTestSkeleton();
    auto vertices = createSkinnedVertices();
    auto boneMatrices = createIdentityBoneMatrices();

    // Create some triangle indices (simplified)
    std::vector<uint32_t> indices;
    // Body triangles
    indices.push_back(0); indices.push_back(1); indices.push_back(2);
    indices.push_back(2); indices.push_back(3); indices.push_back(4);
    // Arm triangles
    indices.push_back(5); indices.push_back(6); indices.push_back(7);
    indices.push_back(7); indices.push_back(8); indices.push_back(9);

    DismembermentZone zone;
    zone.boneIndex = 4;  // LeftUpperArm
    zone.cutPlaneNormal = glm::vec3(-1, 0, 0);  // into the arm, which reaches toward -x here

    auto result = Dismemberment::splitAtBone(
        vertices, indices, zone, *skeleton, boneMatrices);

    // No triangle straddles the cut, so each side keeps exactly its own five
    // vertices and two triangles: a vertex copied to both sides shows up as
    // an extra vertex on one of them.
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.bodyVertices.size(), 5u);
    EXPECT_EQ(result.limbVertices.size(), 5u);
    EXPECT_EQ(result.bodyIndices.size(), 6u);
    EXPECT_EQ(result.limbIndices.size(), 6u);
    for (const Vertex& v : result.bodyVertices)
    {
        EXPECT_FLOAT_EQ(v.position.x, 0.0f) << "an arm vertex is on the body side";
    }
    for (const Vertex& v : result.limbVertices)
    {
        EXPECT_LT(v.position.x, -0.4f) << "a body vertex is on the limb side";
    }
}

TEST_F(DismembermentTest, SplitEmptyMesh)
{
    auto skeleton = createTestSkeleton();
    DismembermentZone zone;
    zone.boneIndex = 4;

    auto result = Dismemberment::splitAtBone(
        {}, {}, zone, *skeleton, {});

    EXPECT_FALSE(result.success);
}

// ============================================================
// INTEGRATION TESTS
// ============================================================

class AdvancedPhysicsIntegration : public ::testing::Test {};

// Slice 18 Ts3: dropped `RagdollPresetMatchesSkeleton` — the
// preset-bone-vs-skeleton contract is canonical at line 218 in
// `PresetBoneNamesMatchSkeleton` (the unit-level RagdollPreset
// test). Same loop body, same skeleton fixture.

TEST_F(AdvancedPhysicsIntegration, DismembermentZonesMatchSkeleton)
{
    auto skeleton = createTestSkeleton();
    auto zones = DismembermentZones::createHumanoid(*skeleton);

    for (int i = 0; i < zones.getZoneCount(); ++i)
    {
        const auto& zone = zones.getZone(i);
        EXPECT_GE(zone.boneIndex, 0);
        EXPECT_LT(zone.boneIndex, skeleton->getJointCount());
        EXPECT_GT(zone.maxHealth, 0.0f);
    }
}

TEST_F(AdvancedPhysicsIntegration, FractureAndMeasureFragments)
{
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> indices;
    createBoxVerticesAndIndices(positions, indices);

    auto result = Fracture::fractureConvex(
        positions, indices, 4, glm::vec3(0.3f, 0.3f, 0), 42);

    EXPECT_TRUE(result.success);

    // Total fragment volume should approximately equal original volume
    float totalVolume = 0.0f;
    for (const auto& frag : result.fragments)
    {
        totalVolume += frag.volume;
    }

    // Original box volume = 1.0 (unit cube). Voronoi-cell clipping loses a
    // small slice (~2-3% in current implementation); a tight ±5% band still
    // catches the regressions the old > 0.1f gate would have missed (a 10×
    // volume loss, double-counted fragments, or fragment-list truncation).
    EXPECT_NEAR(totalVolume, 1.0f, 0.05f);
}

// ============================================================
// Additional substantive tests (audit Batch G)
// ============================================================

// --- Fracture: clip algorithm correctness ---

TEST(FractureClipping, SeedBiasTowardImpact)
{
    AABB bounds;
    bounds.min = glm::vec3(-5.0f);
    bounds.max = glm::vec3(5.0f);

    glm::vec3 impact(4.0f, 4.0f, 4.0f);
    auto seeds = Fracture::generateSeeds(bounds, 20, impact, 99);

    ASSERT_EQ(seeds.size(), 20u);

    // Count seeds within 3 units of impact (should be majority due to bias)
    int nearImpact = 0;
    for (const auto& s : seeds)
    {
        if (glm::distance(s, impact) < 3.0f)
            ++nearImpact;
    }
    // Seed generation biases toward the impact point. With seed 99 this is
    // deterministic: 6 of the 20 seeds land within 3.0 of impact. A uniform
    // distribution would place only ~0.6 there — the radius-3 ball around the
    // near-corner impact (4,4,4) is mostly clipped by the [-5,5] bounds — so
    // the ≥5 gate sits ~8× above the uniform baseline and genuinely
    // demonstrates the bias. It is pinned one seed below the observed 6 to
    // tolerate float-boundary jitter without masking a real loss of bias.
    // (Audit suggested tightening to ≥8, but the deterministic count is 6.)
    EXPECT_GE(nearImpact, 5);
}

TEST(FractureClipping, AllSeedsWithinBounds)
{
    AABB bounds;
    bounds.min = glm::vec3(-1.0f);
    bounds.max = glm::vec3(1.0f);

    auto seeds = Fracture::generateSeeds(bounds, 50, glm::vec3(0.0f), 42);

    for (const auto& s : seeds)
    {
        EXPECT_GE(s.x, bounds.min.x);
        EXPECT_LE(s.x, bounds.max.x);
        EXPECT_GE(s.y, bounds.min.y);
        EXPECT_LE(s.y, bounds.max.y);
        EXPECT_GE(s.z, bounds.min.z);
        EXPECT_LE(s.z, bounds.max.z);
    }
}

TEST(FractureClipping, FragmentCentroidsDistinct)
{
    std::vector<glm::vec3> positions = {
        {-1,-1,-1},{1,-1,-1},{-1,1,-1},{1,1,-1},
        {-1,-1,1},{1,-1,1},{-1,1,1},{1,1,1}
    };
    std::vector<uint32_t> indices = {
        0,1,2, 1,3,2, 4,5,6, 5,7,6,
        0,4,6, 0,6,2, 1,5,7, 1,7,3,
        0,1,5, 0,5,4, 2,3,7, 2,7,6
    };

    auto result = Fracture::fractureConvex(positions, indices, 4, glm::vec3(0), 123);
    ASSERT_TRUE(result.success);
    ASSERT_GE(result.fragments.size(), 2u);

    // All fragment centroids should be distinct
    for (size_t i = 0; i < result.fragments.size(); ++i)
    {
        for (size_t j = i + 1; j < result.fragments.size(); ++j)
        {
            float dist = glm::distance(result.fragments[i].centroid,
                                        result.fragments[j].centroid);
            EXPECT_GT(dist, 0.01f) << "Fragments " << i << " and " << j
                                    << " have nearly identical centroids";
        }
    }
}

// --- Dismemberment: vertex classification correctness ---

TEST(DismembermentClassification, VerticesClassifiedByDominantBone)
{
    // Create vertices with clear bone weight dominance
    std::vector<Vertex> verts(4);

    // Vertex 0: fully on bone 0 (body)
    verts[0].position = glm::vec3(0, 0, 0);
    verts[0].boneIds = glm::ivec4(0, 0, 0, 0);
    verts[0].boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);

    // Vertex 1: fully on bone 2 (limb child)
    verts[1].position = glm::vec3(1, 0, 0);
    verts[1].boneIds = glm::ivec4(2, 0, 0, 0);
    verts[1].boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);

    // Vertex 2: mixed — 70% bone 1 (cut bone), 30% bone 0
    verts[2].position = glm::vec3(0.5f, 0, 0);
    verts[2].boneIds = glm::ivec4(1, 0, 0, 0);
    verts[2].boneWeights = glm::vec4(0.7f, 0.3f, 0.0f, 0.0f);

    // Vertex 3: mixed — 40% bone 1, 60% bone 0 (body side wins)
    verts[3].position = glm::vec3(0.3f, 0, 0);
    verts[3].boneIds = glm::ivec4(1, 0, 0, 0);
    verts[3].boneWeights = glm::vec4(0.4f, 0.6f, 0.0f, 0.0f);

    // Skeleton: bone 0 = root, bone 1 = child of 0, bone 2 = child of 1
    Skeleton skel;
    Joint j0; j0.name = "Root"; j0.parentIndex = -1; skel.m_joints.push_back(j0);
    Joint j1; j1.name = "Arm";  j1.parentIndex = 0;  skel.m_joints.push_back(j1);
    Joint j2; j2.name = "Hand"; j2.parentIndex = 1;  skel.m_joints.push_back(j2);

    std::vector<int> side;
    Dismemberment::classifyVertices(verts, 1, skel, 0.1f, side);

    ASSERT_EQ(side.size(), 4u);
    EXPECT_EQ(side[0], 0);  // bone 0 → body
    EXPECT_EQ(side[1], 1);  // bone 2 (child of cut bone 1) → limb
    EXPECT_EQ(side[2], 1);  // bone 1 dominant → limb
    EXPECT_EQ(side[3], 0);  // bone 0 dominant (60% > 40%) → body
}

// --- DismembermentZones: cascade and reset ---

TEST(DismembermentZonesCascade, SeveringParentSeverChildren)
{
    auto skeleton = createTestSkeleton();
    auto zones = DismembermentZones::createHumanoid(*skeleton);

    // Find the left upper arm zone
    int leftUpperArm = zones.findZoneForBone(skeleton->findJoint("LeftUpperArm"));
    ASSERT_GE(leftUpperArm, 0);

    int leftLowerArm = zones.findZoneForBone(skeleton->findJoint("LeftLowerArm"));
    int leftHand = zones.findZoneForBone(skeleton->findJoint("LeftHand"));
    int rightUpperArm = zones.findZoneForBone(skeleton->findJoint("RightUpperArm"));
    ASSERT_GE(leftLowerArm, 0);
    ASSERT_GE(leftHand, 0);
    ASSERT_GE(rightUpperArm, 0);

    // Apply lethal damage to upper arm
    bool severed = zones.applyDamage(leftUpperArm, 200.0f);
    EXPECT_TRUE(severed);

    // Children should be cascaded
    EXPECT_TRUE(zones.isZoneSevered(leftLowerArm));
    EXPECT_TRUE(zones.isZoneSevered(leftHand));

    // Right arm should be unaffected
    EXPECT_FALSE(zones.isZoneSevered(rightUpperArm));
}

TEST(DismembermentZonesCascade, ResetRestoresAllZones)
{
    auto skeleton = createTestSkeleton();
    auto zones = DismembermentZones::createHumanoid(*skeleton);

    // Sever a leaf zone, a parent that cascades to its children, and damage
    // one more without severing it.
    const int head = zones.findZoneForBone(skeleton->findJoint("Head"));
    const int leftUpperArm = zones.findZoneForBone(skeleton->findJoint("LeftUpperArm"));
    const int rightUpperLeg = zones.findZoneForBone(skeleton->findJoint("RightUpperLeg"));
    ASSERT_GE(head, 0);
    ASSERT_GE(leftUpperArm, 0);
    ASSERT_GE(rightUpperLeg, 0);
    zones.applyDamage(head, 999.0f);
    zones.applyDamage(leftUpperArm, 999.0f);
    zones.applyDamage(rightUpperLeg, 10.0f);
    ASSERT_TRUE(zones.isZoneSevered(head));
    ASSERT_TRUE(zones.isZoneSevered(leftUpperArm));
    ASSERT_FALSE(zones.getZone(leftUpperArm).childZones.empty());
    ASSERT_TRUE(zones.isZoneSevered(zones.getZone(leftUpperArm).childZones[0]));

    // Reset
    zones.reset();

    // All zones should be restored
    for (int i = 0; i < zones.getZoneCount(); ++i)
    {
        const DismembermentZone& zone = zones.getZone(i);
        EXPECT_FALSE(zones.isZoneSevered(i)) << zone.zoneName;
        EXPECT_FLOAT_EQ(zone.health, zone.maxHealth) << zone.zoneName;
        EXPECT_FLOAT_EQ(zone.damageVisualScale, 0.0f) << zone.zoneName;
    }
}

// --- DeformableMesh: impact deformation ---

TEST(DeformableMeshImpact, ZeroDirectionDoesNotCrash)
{
    std::vector<Vertex> verts(1);
    verts[0].position = glm::vec3(0.0f);

    // Zero direction should early-return without NaN
    DeformableMesh::applyImpact(verts, glm::vec3(0.0f), glm::vec3(0.0f), 1.0f, 0.5f);

    EXPECT_FALSE(std::isnan(verts[0].position.x));
    EXPECT_FALSE(std::isnan(verts[0].position.y));
    EXPECT_FALSE(std::isnan(verts[0].position.z));
}

TEST(DeformableMeshImpact, FalloffDecreases)
{
    std::vector<Vertex> verts(3);
    verts[0].position = glm::vec3(0.0f, 0.0f, 0.0f);   // At impact point
    verts[1].position = glm::vec3(0.3f, 0.0f, 0.0f);   // Close
    verts[2].position = glm::vec3(0.9f, 0.0f, 0.0f);   // Far (near edge of radius)

    glm::vec3 origPos0 = verts[0].position;
    glm::vec3 origPos1 = verts[1].position;
    glm::vec3 origPos2 = verts[2].position;

    DeformableMesh::applyImpact(verts, glm::vec3(0.0f), glm::vec3(0.0f, -1.0f, 0.0f),
                                 1.0f, 1.0f);

    // Closest vertex should move the most
    float disp0 = glm::length(verts[0].position - origPos0);
    float disp1 = glm::length(verts[1].position - origPos1);
    float disp2 = glm::length(verts[2].position - origPos2);

    // The vertex at the impact point takes the full depth; the falloff
    // (1 - (d/r)^2)^2 shrinks it with distance but stays above zero inside r.
    EXPECT_NEAR(disp0, 1.0f, 1e-5f);
    EXPECT_GT(disp0, disp1);
    EXPECT_GT(disp1, disp2);
    EXPECT_GT(disp2, 0.0f);
}
