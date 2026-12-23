// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ragdoll_rigs.cpp
/// @brief Ragdolls fitted to real rigs (3D_E-1415): their knees and elbows bend one way.

#include "character_test_fixture.h"

#include "animation/humanoid_rig.h"
#include "physics/ragdoll.h"
#include "physics/ragdoll_preset.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace Vestige::Test
{
namespace
{

/// A knee or an elbow.
struct Hinge
{
    const char* name;
    HumanoidPart upper;
    HumanoidPart lower;
    bool knee;
};

constexpr std::array<Hinge, 4> HINGES = {{
    {"left elbow", HumanoidPart::LEFT_UPPER_ARM, HumanoidPart::LEFT_LOWER_ARM, false},
    {"right elbow", HumanoidPart::RIGHT_UPPER_ARM, HumanoidPart::RIGHT_LOWER_ARM, false},
    {"left knee", HumanoidPart::LEFT_UPPER_LEG, HumanoidPart::LEFT_LOWER_LEG, true},
    {"right knee", HumanoidPart::RIGHT_UPPER_LEG, HumanoidPart::RIGHT_LOWER_LEG, true},
}};

/// How far past straight a hinge may give, and how far it must bend, in degrees.
constexpr float MOST_BACKWARDS = 12.0f;
constexpr float LEAST_BEND = 60.0f;

/// A real rig with the parts and directions found in it, in its bind pose.
struct Rig
{
    std::shared_ptr<Skeleton> skeleton;
    std::vector<glm::mat4> bind;
    HumanoidRig parts;

    glm::vec3 jointPlace(HumanoidPart part) const
    {
        return glm::vec3(bind[static_cast<std::size_t>(parts.joint(part))][3]);
    }

    /// How far a hinge is bent: 0 is straight, positive moves the hand or foot
    /// towards the side the upper bone faces.
    float bendDegrees(const std::vector<glm::mat4>& pose, const Hinge& hinge) const
    {
        const auto upper = static_cast<std::size_t>(parts.joint(hinge.upper));
        const auto lower = static_cast<std::size_t>(parts.joint(hinge.lower));
        const glm::vec3 along = glm::normalize(glm::vec3(pose[lower][3] - pose[upper][3]));
        const glm::vec3 lowerBone(pose[lower] * glm::inverse(bind[lower])
                                  * glm::vec4(parts.boneEnd(hinge.lower)
                                              - jointPlace(hinge.lower), 0.0f));
        glm::vec3 front(pose[upper] * glm::inverse(bind[upper]) * glm::vec4(parts.front, 0.0f));
        front = glm::normalize(front - glm::dot(front, along) * along);
        return glm::degrees(std::atan2(glm::dot(lowerBone, front), glm::dot(lowerBone, along)));
    }
};

class RagdollRigTest : public CharacterTest, public ::testing::WithParamInterface<const char*>
{
protected:
    Rig loadRig(const std::string& fileName)
    {
        Rig rig;
        if (const auto model = m_resources.loadModel("models/" + fileName))
        {
            rig.skeleton = model->m_skeleton;
        }
        if (rig.skeleton)
        {
            bindPoseInMeshSpace(*rig.skeleton, rig.bind);
            EXPECT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
        }
        return rig;
    }

    /// Holds the body still, turns one lower limb as far as it goes, and gives
    /// the bend it ends at.
    static float bendFully(const Rig& rig, const Hinge& hinge, bool towardsFront)
    {
        PhysicsWorld world;
        EXPECT_TRUE(world.initialize());
        world.getSystem()->SetGravity(JPH::Vec3::sZero());
        Ragdoll ragdoll;
        EXPECT_TRUE(ragdoll.create(
            world, *rig.skeleton, RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f),
            rig.bind));
        ragdoll.activate();
        const int lower = rig.parts.joint(hinge.lower);
        for (int i = 0; i < ragdoll.getBodyCount(); ++i)
        {
            const int joint = ragdoll.getJointOfBody(i);
            if (!isJointInBranch(*rig.skeleton, joint, lower))
            {
                ragdoll.setPartMotionType(joint, false);
            }
        }
        const glm::vec3 along = rig.jointPlace(hinge.lower) - rig.jointPlace(hinge.upper);
        const glm::vec3 axis = glm::normalize(glm::cross(along, rig.parts.front))
            * (towardsFront ? 4.0f : -4.0f);
        for (int step = 0; step < 90; ++step)
        {
            world.getBodyInterface().SetAngularVelocity(ragdoll.getBodyIdForJoint(lower),
                                                        JPH::Vec3(axis.x, axis.y, axis.z));
            world.update(world.getFixedTimestep());
        }
        std::vector<glm::mat4> pose;
        ragdoll.getJointWorldMatrices(pose);
        const float bend = rig.bendDegrees(pose, hinge);
        ragdoll.destroy();
        world.shutdown();
        return bend;
    }
};

// The preset took a limb bone's local +Z for the character's front, which no
// file promises: on our own rig the knees bent sideways.
TEST_P(RagdollRigTest, KneesAndElbowsBendOneWayOnly)
{
    const Rig rig = loadRig(GetParam());
    ASSERT_NE(rig.skeleton, nullptr);
    for (const Hinge& hinge : HINGES)
    {
        // A knee takes the foot back, an elbow takes the hand forwards.
        const float forwards = bendFully(rig, hinge, true);
        const float backwards = bendFully(rig, hinge, false);
        EXPECT_GT(hinge.knee ? -backwards : forwards, LEAST_BEND) << hinge.name << " does not bend";
        EXPECT_LT(hinge.knee ? forwards : -backwards, MOST_BACKWARDS)
            << hinge.name << " bends the wrong way";
    }
}

TEST_P(RagdollRigTest, NothingBendsTheWrongWayInAFall)
{
    const Rig rig = loadRig(GetParam());
    ASSERT_NE(rig.skeleton, nullptr);
    Entity* character = addCharacter(GetParam());
    auto* ragdoll = character->addComponent<RagdollComponent>();
    ragdoll->getsUp = false;
    frames(3);
    std::vector<glm::mat4> pose;
    for (const glm::vec3& push : {glm::vec3(0.0f, 0.0f, -250.0f), glm::vec3(200.0f, 80.0f, 0.0f),
                                  glm::vec3(0.0f, 60.0f, 250.0f)})
    {
        m_ragdolls->goLimp(character->getId(), glm::vec3(0.0f, 1.2f, 0.0f), push);
        for (int i = 0; i < 120; ++i)
        {
            frame();
            ASSERT_TRUE(ragdoll->isLimp());
            ragdoll->getRagdoll().getJointWorldMatrices(pose);
            for (const Hinge& hinge : HINGES)
            {
                const float bend = rig.bendDegrees(pose, hinge);
                ASSERT_LT(hinge.knee ? bend : -bend, 25.0f) << hinge.name << ", frame " << i;
            }
        }
    }
}

INSTANTIATE_TEST_SUITE_P(RealRigs, RagdollRigTest,
                         ::testing::Values("bonedry_biped.glb", "CesiumMan.glb",
                                           "RiggedFigure.glb"),
                         [](const auto& info)
                         {
                             const std::string name = info.param;
                             return name.substr(0, name.find('.'));
                         });

class RagdollFitTest : public RagdollRigTest
{
};

// Files disagree about which way a character faces and what its joints are called.
TEST_F(RagdollFitTest, FindsTheFrontAndTheLeftOfEachRig)
{
    struct Expected
    {
        const char* file;
        glm::vec3 front;
        glm::vec3 left;
    };
    const Expected expected[] = {
        {"bonedry_biped.glb", {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}},
        {"CesiumMan.glb", {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
        {"RiggedFigure.glb", {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
    };
    for (const Expected& e : expected)
    {
        const Rig rig = loadRig(e.file);
        ASSERT_NE(rig.skeleton, nullptr) << e.file;
        EXPECT_GT(glm::dot(rig.parts.front, e.front), 0.95f) << e.file;
        for (const auto& [left, right] :
             {std::pair(HumanoidPart::LEFT_UPPER_ARM, HumanoidPart::RIGHT_UPPER_ARM),
              std::pair(HumanoidPart::LEFT_LOWER_LEG, HumanoidPart::RIGHT_LOWER_LEG)})
        {
            EXPECT_GT(glm::dot(rig.jointPlace(left) - rig.jointPlace(right), e.left), 0.0f)
                << e.file;
        }
    }
}

/// A joint of a made-up skeleton.
struct MadeJoint
{
    std::string name;
    int parent;
    glm::vec3 place;
};

Rig madeRig(const std::vector<MadeJoint>& joints)
{
    Rig rig;
    rig.skeleton = std::make_shared<Skeleton>();
    for (const MadeJoint& made : joints)
    {
        Joint joint;
        joint.name = made.name;
        joint.parentIndex = made.parent;
        rig.skeleton->m_joints.push_back(joint);
        rig.bind.push_back(glm::translate(glm::mat4(1.0f), made.place));
    }
    return rig;
}

/// A person facing +Z with arms out, whose limbs have the given joints from
/// the body outwards; % stands for the side's letter. Each foot has a heel,
/// listed first, and toes.
Rig madePerson(const std::vector<std::string>& arm, const std::vector<std::string>& leg,
               const std::string& left = "L", const std::string& right = "R", bool toes = true)
{
    std::vector<MadeJoint> joints = {{"hips", -1, {0.0f, 1.0f, 0.0f}},
                                     {"spine", 0, {0.0f, 1.15f, 0.0f}},
                                     {"chest", 1, {0.0f, 1.3f, 0.0f}},
                                     {"head", 2, {0.0f, 1.55f, 0.0f}}};
    const auto addLimb = [&joints](const std::vector<std::string>& names, const std::string& side,
                                   int parent, const glm::vec3& from, const glm::vec3& to)
    {
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            std::string name = names[i];
            name.replace(name.find('%'), 1, side);
            const float along = static_cast<float>(i) / static_cast<float>(names.size() - 1);
            joints.push_back({name, parent, glm::mix(from, to, along)});
            parent = static_cast<int>(joints.size()) - 1;
        }
        return parent;
    };
    for (const auto& [side, x] : {std::pair(left, 1.0f), std::pair(right, -1.0f)})
    {
        addLimb(arm, side, 2, glm::vec3(0.2f * x, 1.4f, 0.0f), glm::vec3(0.7f * x, 1.4f, 0.0f));
        const int foot = addLimb(leg, side, 0, glm::vec3(0.1f * x, 0.95f, 0.0f),
                                 glm::vec3(0.1f * x, 0.08f, 0.0f));
        if (toes)
        {
            joints.push_back({"heel." + side, foot, glm::vec3(0.1f * x, 0.0f, -0.05f)});
            joints.push_back({"toe." + side, foot, glm::vec3(0.1f * x, 0.02f, 0.13f)});
        }
    }
    return madeRig(joints);
}

std::string partName(const Rig& rig, HumanoidPart part)
{
    const int joint = rig.parts.joint(part);
    return joint >= 0 ? rig.skeleton->m_joints[static_cast<std::size_t>(joint)].name : "none";
}

const std::vector<std::string> PLAIN_ARM = {"upperarm.%", "forearm.%", "hand.%"};
const std::vector<std::string> PLAIN_LEG = {"thigh.%", "shin.%", "foot.%"};

// Blender's Rigify cuts each limb bone in two for its twist.
TEST_F(RagdollFitTest, ABoneInSegmentsIsOnePart)
{
    Rig rig = madePerson({"DEF-upper_arm.%", "DEF-upper_arm.%.001", "DEF-forearm.%",
                          "DEF-forearm.%.001", "DEF-hand.%"},
                         {"DEF-thigh.%", "DEF-thigh.%.001", "DEF-shin.%", "DEF-shin.%.001",
                          "DEF-foot.%"});
    ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_UPPER_ARM), "DEF-upper_arm.L");
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_LOWER_ARM), "DEF-forearm.L");
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_HAND), "DEF-hand.L");
    EXPECT_EQ(partName(rig, HumanoidPart::RIGHT_UPPER_LEG), "DEF-thigh.R");
    EXPECT_EQ(partName(rig, HumanoidPart::RIGHT_LOWER_LEG), "DEF-shin.R");
    EXPECT_EQ(partName(rig, HumanoidPart::RIGHT_FOOT), "DEF-foot.R");

    // Here the second one is the shin: no other joint is named for it.
    rig = madePerson(PLAIN_ARM, {"leg.%", "leg.%.001", "foot.%"});
    ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_LOWER_LEG), "leg.L.001");
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_FOOT), "foot.L");
}

TEST_F(RagdollFitTest, AHeelIsNotTakenForTheToes)
{
    Rig rig = madePerson(PLAIN_ARM, PLAIN_LEG);
    ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
    EXPECT_GT(rig.parts.front.z, 0.99f);
}

// DAZ Studio's names: the upper arm is "lShldr".
TEST_F(RagdollFitTest, ALimbStartsAtItsUpperBone)
{
    Rig rig = madePerson({"%Collar", "%Shldr", "%ForeArm", "%Hand"},
                         {"%Thigh", "%Shin", "%Foot"}, "l", "r");
    ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_UPPER_ARM), "lShldr");
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_LOWER_ARM), "lForeArm");
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_HAND), "lHand");

    // A shoulder is the upper arm where no other joint is, forearm or not.
    rig = madePerson({"%Shoulder", "%ForeArm", "%Hand"}, PLAIN_LEG, "l", "r");
    ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
    EXPECT_EQ(partName(rig, HumanoidPart::LEFT_UPPER_ARM), "lShoulder");

    // Names we do not know above the elbow or the knee: better no humanoid
    // than one whose forearm is taken for the upper arm.
    rig = madePerson({"%Oberarm", "%ForeArm", "%Hand"}, PLAIN_LEG, "l", "r");
    EXPECT_FALSE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
    rig = madePerson(PLAIN_ARM, {"%Schenkel", "%Shin", "%Foot"}, "l", "r");
    EXPECT_FALSE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
}

/// Where the middle of an upper arm's cone points, in the rig's space.
glm::vec3 shoulderConeCentre(const Rig& rig, HumanoidPart upperArm)
{
    const RagdollPreset preset = RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f);
    const std::string name = partName(rig, upperArm);
    for (const RagdollJointDef& def : preset.joints)
    {
        if (def.boneName == name)
        {
            const glm::quat turn =
                jointRotation(rig.bind[static_cast<std::size_t>(rig.parts.joint(upperArm))]);
            return glm::angleAxis(def.normalConeOffset, turn * def.frontAxis)
                * (turn * def.boneAxis);
        }
    }
    ADD_FAILURE() << name << " has no part";
    return glm::vec3(0.0f);
}

// A file can have left and right swapped, and a scale of -1 swaps them too.
TEST_F(RagdollFitTest, ArmsReachOutwardsHoweverTheRigIsMirrored)
{
    const glm::mat4 mirror = glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f));
    Rig rigs[] = {madePerson(PLAIN_ARM, PLAIN_LEG), madePerson(PLAIN_ARM, PLAIN_LEG, "R", "L"),
                  madePerson(PLAIN_ARM, PLAIN_LEG),
                  madePerson(PLAIN_ARM, PLAIN_LEG, "L", "R", false)};
    const char* const names[] = {"as made", "sides swapped", "mirrored", "mirrored without toes"};
    for (std::size_t i = 0; i < 4; ++i)
    {
        Rig& rig = rigs[i];
        if (i >= 2)
        {
            for (glm::mat4& joint : rig.bind)
            {
                joint = mirror * joint;
            }
        }
        ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts)) << names[i];
        EXPECT_GT(rig.parts.front.z, 0.99f) << names[i];
        const glm::vec3 across = glm::normalize(rig.jointPlace(HumanoidPart::LEFT_UPPER_ARM)
                                                - rig.jointPlace(HumanoidPart::RIGHT_UPPER_ARM));
        EXPECT_GT(glm::dot(shoulderConeCentre(rig, HumanoidPart::LEFT_UPPER_ARM), across), 0.5f)
            << names[i];
        EXPECT_LT(glm::dot(shoulderConeCentre(rig, HumanoidPart::RIGHT_UPPER_ARM), across), -0.5f)
            << names[i];
    }
}

/// Fits a rig, and gives how far the middle of each thigh's and arm's body is
/// from the middle of its bone, at most.
float worstBodyOffset(const Rig& rig)
{
    PhysicsWorld world;
    EXPECT_TRUE(world.initialize());
    Ragdoll ragdoll;
    EXPECT_TRUE(ragdoll.create(
        world, *rig.skeleton, RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f),
        rig.bind));
    ragdoll.activate();
    float worst = 0.0f;
    for (const Hinge& hinge : HINGES)
    {
        const JPH::RVec3 middle = world.getBodyInterface().GetCenterOfMassPosition(
            ragdoll.getBodyIdForJoint(rig.parts.joint(hinge.upper)));
        const glm::vec3 bone = (rig.jointPlace(hinge.upper) + rig.jointPlace(hinge.lower)) * 0.5f;
        worst = std::max(worst, glm::distance(bone, glm::vec3(middle.GetX(), middle.GetY(),
                                                              middle.GetZ())));
    }
    ragdoll.destroy();
    world.shutdown();
    return worst;
}

// The bodies' turns and the preset's axes have to come from the same reading of
// a joint's matrix: two readings of a mirrored one differ by half a turn.
TEST_P(RagdollRigTest, BodiesLieAlongTheBonesHoweverItIsScaled)
{
    const Rig whole = loadRig(GetParam());
    ASSERT_NE(whole.skeleton, nullptr);
    for (const glm::vec3& scale : {glm::vec3(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f), glm::vec3(2e-3f)})
    {
        Rig rig = whole;
        for (glm::mat4& joint : rig.bind)
        {
            joint = glm::scale(glm::mat4(1.0f), scale) * joint;
        }
        ASSERT_TRUE(findHumanoidRig(*rig.skeleton, rig.bind, rig.parts));
        EXPECT_LT(worstBodyOffset(rig), 0.02f * rig.parts.height + 0.001f) << scale.x;
    }
}

// An animation hides a hand by scaling its joint to nothing.
TEST_F(RagdollFitTest, AJointScaledToNothingKeepsItsPlace)
{
    const Rig rig = loadRig("bonedry_biped.glb");
    ASSERT_NE(rig.skeleton, nullptr);
    const RagdollPreset preset = RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f);
    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(m_engine.getPhysicsWorld(), *rig.skeleton, preset, rig.bind));
    ragdoll.activate();
    const int elbow = rig.parts.joint(HumanoidPart::LEFT_LOWER_ARM);
    std::vector<glm::mat4> pose = rig.bind;
    for (int column = 0; column < 3; ++column)
    {
        pose[static_cast<std::size_t>(elbow)][column] = glm::vec4(0.0f);
    }
    ragdoll.setPose(pose);
    const JPH::RVec3 place = m_engine.getPhysicsWorld().getBodyInterface().GetPosition(
        ragdoll.getBodyIdForJoint(elbow));
    EXPECT_LT(glm::distance(glm::vec3(place.GetX(), place.GetY(), place.GetZ()),
                            rig.jointPlace(HumanoidPart::LEFT_LOWER_ARM)), 0.01f);
    ragdoll.destroy();
}

/// Parts of a preset that hang from no other part.
std::vector<std::string> looseParts(const Skeleton& skeleton, const RagdollPreset& preset)
{
    std::vector<std::string> loose;
    for (const RagdollJointDef& def : preset.joints)
    {
        const int joint = skeleton.findJoint(def.boneName);
        const bool held = std::any_of(preset.joints.begin(), preset.joints.end(),
                                      [&](const RagdollJointDef& other)
        {
            const int above = skeleton.findJoint(other.boneName);
            return above != joint && isJointInBranch(skeleton, joint, above);
        });
        if (!held)
        {
            loose.push_back(def.boneName);
        }
    }
    return loose;
}

/// A body with @a legCount legs of three joints around it.
Rig madeSpider(int legCount)
{
    std::vector<MadeJoint> joints = {{"root", -1, glm::vec3(0.0f)},
                                     {"body", 0, glm::vec3(0.0f, 0.3f, 0.0f)}};
    for (int leg = 0; leg < legCount; ++leg)
    {
        const float angle = glm::two_pi<float>() * static_cast<float>(leg)
            / static_cast<float>(legCount);
        const glm::vec3 out(std::cos(angle), 0.0f, std::sin(angle));
        const std::string name = "leg" + std::string(1, static_cast<char>('A' + leg));
        const int hip = static_cast<int>(joints.size());
        joints.push_back({name + "1", 1, glm::vec3(0.0f, 0.3f, 0.0f) + out * 0.02f});
        joints.push_back({name + "2", hip, glm::vec3(0.0f, 0.55f, 0.0f) + out * 0.5f});
        joints.push_back({name + "3", hip + 1, out});
    }
    // Short as the tail of the body, so that the root's own bone is no part.
    joints[0].place = glm::vec3(0.0f, 0.29f, 0.0f);
    return madeRig(joints);
}

// Its body has no bone long enough for a part, and without one there every leg
// falls by itself.
TEST_F(RagdollFitTest, ASpidersLegsHangTogether)
{
    for (const int legs : {8, 16})  // 16 legs have more bones than a ragdoll has parts
    {
        const Rig rig = madeSpider(legs);
        const RagdollPreset preset = RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 5.0f);
        EXPECT_EQ(preset.joints.size(), legs == 8 ? 17u : RagdollPreset::MAX_GENERIC_PARTS);
        EXPECT_EQ(looseParts(*rig.skeleton, preset), std::vector<std::string>{"body"});
        Ragdoll ragdoll;
        EXPECT_TRUE(ragdoll.create(m_engine.getPhysicsWorld(), *rig.skeleton, preset, rig.bind));
        ragdoll.destroy();
    }
}

// A second skeleton in the same skin has nothing to be tied to.
TEST_F(RagdollFitTest, OnlyOneOfTwoSeparateSkeletonsGetsParts)
{
    const Rig rig = madeRig({{"rope", -1, {0.0f, 1.0f, 0.0f}}, {"rope1", 0, {0.0f, 0.5f, 0.0f}},
                             {"rope2", 1, {0.0f, 0.0f, 0.0f}}, {"other", -1, {1.0f, 1.0f, 0.0f}},
                             {"other1", 3, {1.0f, 0.6f, 0.0f}}});
    const RagdollPreset preset = RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 5.0f);
    EXPECT_EQ(looseParts(*rig.skeleton, preset), std::vector<std::string>{"rope"});
}

// A knee that is already bent shows which way it hinges, better than the way
// the character faces: this one's foot points outwards.
TEST_F(RagdollFitTest, ABentKneeHingesTheWayItIsBent)
{
    Rig rig = loadRig("bonedry_biped.glb");
    ASSERT_NE(rig.skeleton, nullptr);
    const int knee = rig.parts.joint(HumanoidPart::LEFT_LOWER_LEG);
    const glm::vec3 place = rig.jointPlace(HumanoidPart::LEFT_LOWER_LEG);
    const glm::vec3 thigh =
        glm::normalize(place - rig.jointPlace(HumanoidPart::LEFT_UPPER_LEG));
    const glm::vec3 side = glm::normalize(glm::cross(thigh, rig.parts.front));
    const glm::vec3 hinge =
        glm::vec3(glm::rotate(glm::mat4(1.0f), glm::radians(30.0f), thigh) * glm::vec4(side, 0.0f));
    // The other way about from side, which turns a leg forwards.
    const glm::mat4 bend = glm::translate(glm::mat4(1.0f), place)
        * glm::rotate(glm::mat4(1.0f), glm::radians(-40.0f), hinge)
        * glm::translate(glm::mat4(1.0f), -place);
    for (int joint = 0; joint < rig.skeleton->getJointCount(); ++joint)
    {
        if (isJointInBranch(*rig.skeleton, joint, knee))
        {
            glm::mat4& transform = rig.bind[static_cast<std::size_t>(joint)];
            transform = bend * transform;
        }
    }

    const RagdollPreset preset = RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f);
    const std::string& name = rig.skeleton->m_joints[static_cast<std::size_t>(knee)].name;
    const auto def = std::find_if(preset.joints.begin(), preset.joints.end(),
                                  [&name](const RagdollJointDef& d) { return d.boneName == name; });
    ASSERT_NE(def, preset.joints.end());
    const glm::vec3 fitted = glm::normalize(
        glm::mat3(rig.bind[static_cast<std::size_t>(knee)])
        * glm::cross(def->boneAxis, def->frontAxis));
    EXPECT_GT(glm::dot(fitted, hinge), 0.99f);
}

// Its joints are named like a person's: b_LeftForeArm_010, b_LeftLeg01_015.
TEST_F(RagdollFitTest, AFoxIsNoHumanoid)
{
    const auto model = m_resources.loadModel("models/Fox.glb");
    ASSERT_NE(model, nullptr);
    std::vector<glm::mat4> bind;
    bindPoseInMeshSpace(*model->m_skeleton, bind);
    HumanoidRig parts;
    EXPECT_FALSE(findHumanoidRig(*model->m_skeleton, bind, parts));
}

TEST_F(RagdollFitTest, APresetThatListsABoneTwiceIsRefused)
{
    const Rig rig = loadRig("bonedry_biped.glb");
    ASSERT_NE(rig.skeleton, nullptr);
    RagdollPreset preset = RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f);
    Ragdoll ragdoll;
    EXPECT_TRUE(ragdoll.create(m_engine.getPhysicsWorld(), *rig.skeleton, preset, rig.bind));
    ragdoll.destroy();
    preset.joints.push_back(preset.joints[1]);
    EXPECT_FALSE(ragdoll.create(m_engine.getPhysicsWorld(), *rig.skeleton, preset, rig.bind));
    EXPECT_FALSE(ragdoll.isCreated());
}

TEST_F(RagdollFitTest, APoseEachFrameAllocatesNothing)
{
    const Rig rig = loadRig("bonedry_biped.glb");
    ASSERT_NE(rig.skeleton, nullptr);
    Ragdoll ragdoll;
    ASSERT_TRUE(ragdoll.create(
        m_engine.getPhysicsWorld(), *rig.skeleton,
        RagdollPreset::fitToSkeleton(*rig.skeleton, rig.bind, 70.0f), rig.bind));
    ragdoll.activate();
    std::vector<glm::mat4> skin;
    const auto allocations = [&]()
    {
        AllocationCounter counter;
        for (int i = 0; i < 60; ++i)
        {
            ragdoll.driveToPose(rig.bind, DT);
            ragdoll.getBoneMatrices(skin);
        }
        return counter.count();
    };
    allocations();  // warm-up
    EXPECT_EQ(allocations(), 0u) << "driven by motors";
    ragdoll.setKinematic(true);
    EXPECT_EQ(allocations(), 0u) << "following the pose";
    ragdoll.destroy();
}

} // namespace
} // namespace Vestige::Test
