// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_waking.cpp
/// @brief 3D_E-1453: a sleeping body moves again when what held it up goes.
#include "physics/ragdoll.h"
#include "physics/ragdoll_preset.h"
#include "physics_test_helpers.h"
#include "skeleton_test_helpers.h"

#include <glm/gtc/matrix_transform.hpp>

#include <vector>

namespace Vestige::Testing
{
namespace
{

constexpr float DT = 1.0f / 60.0f;

class PhysicsWakingTest : public PhysicsWorldFixture
{
protected:
    static JPH::Ref<JPH::BoxShape> box(float half)
    {
        return new JPH::BoxShape(JPH::Vec3(half, half, half));
    }

    /// Steps until the body sleeps. False if it never does.
    bool sleeps(JPH::BodyID body)
    {
        for (int i = 0; i < 600 && world.getBodyInterface().IsActive(body); ++i)
        {
            world.update(DT);
        }
        return !world.getBodyInterface().IsActive(body);
    }

    /// How far the body drops in a second.
    float dropIn1s(JPH::BodyID body)
    {
        const float before = world.getBodyPosition(body).y;
        for (int i = 0; i < 60; ++i)
        {
            world.update(DT);
        }
        return before - world.getBodyPosition(body).y;
    }
};

TEST_F(PhysicsWakingTest, ASleeperFallsWhenItsSupportGoes)
{
    const JPH::BodyID support = world.createStaticBody(box(0.5f), glm::vec3(0.0f, 1.5f, 0.0f));
    const JPH::BodyID lower = world.createDynamicBody(box(0.5f), glm::vec3(0.0f, 2.5f, 0.0f));
    const JPH::BodyID upper = world.createDynamicBody(box(0.5f), glm::vec3(0.0f, 3.5f, 0.0f));
    const JPH::BodyID aside = world.createDynamicBody(box(0.5f), glm::vec3(5.0f, 0.5f, 0.0f));
    ASSERT_TRUE(sleeps(lower) && sleeps(upper) && sleeps(aside));

    world.destroyBody(support);
    EXPECT_FALSE(world.getBodyInterface().IsActive(aside)) << "nothing it touched went";
    EXPECT_GT(dropIn1s(lower), 0.5f);
    EXPECT_LT(world.getBodyPosition(upper).y, 3.0f) << "the one on top stayed up";
}

TEST_F(PhysicsWakingTest, ASleeperFallsWhenItsJointGoes)
{
    const JPH::BodyID hung = world.createDynamicBody(box(0.5f), glm::vec3(0.0f, 5.0f, 0.0f));
    const ConstraintHandle joint = world.addFixedConstraint(JPH::BodyID(), hung);
    ASSERT_TRUE(sleeps(hung));

    world.removeConstraint(joint);
    EXPECT_GT(dropIn1s(hung), 1.0f);
}

TEST_F(PhysicsWakingTest, ASleeperFallsWhenWhatItIsJointedToGoes)
{
    const JPH::BodyID anchor = world.createStaticBody(box(0.5f), glm::vec3(5.0f, 5.0f, 0.0f));
    const JPH::BodyID hung = world.createDynamicBody(box(0.5f), glm::vec3(0.0f, 5.0f, 0.0f));
    ASSERT_TRUE(world.addFixedConstraint(anchor, hung).isValid());
    ASSERT_TRUE(sleeps(hung));

    world.destroyBody(anchor);
    EXPECT_GT(dropIn1s(hung), 1.0f);
}

// The force of the last step before it slept still counts, so a joint made
// weaker breaks while its body sleeps.
TEST_F(PhysicsWakingTest, ASleeperFallsWhenItsJointBreaks)
{
    const JPH::BodyID hung = world.createDynamicBody(box(0.5f), glm::vec3(0.0f, 5.0f, 0.0f));
    const ConstraintHandle joint = world.addFixedConstraint(JPH::BodyID(), hung);
    ASSERT_TRUE(sleeps(hung));

    world.getConstraint(joint)->setBreakForce(0.01f);
    world.checkBreakableConstraints(DT);
    ASSERT_FALSE(world.getConstraint(joint)->isEnabled());
    EXPECT_GT(dropIn1s(hung), 1.0f);
}

TEST_F(PhysicsWakingTest, ASleeperFallsWhenTheRagdollUnderItGoes)
{
    // Four parts, one under each corner of the box.
    const auto skeleton = makeJointChainSkeleton(4);
    std::vector<glm::mat4> pose;
    for (const glm::vec3 corner : {glm::vec3(-0.5f, 2.0f, -0.5f), glm::vec3(0.5f, 2.0f, -0.5f),
                                   glm::vec3(0.5f, 2.0f, 0.5f), glm::vec3(-0.5f, 2.0f, 0.5f)})
    {
        pose.push_back(glm::translate(glm::mat4(1.0f), corner));
    }
    for (const bool destroyed : {true, false})
    {
        Ragdoll ragdoll;
        ASSERT_TRUE(ragdoll.create(world, *skeleton, RagdollPreset::createSimple(*skeleton), pose));
        ragdoll.setPose(pose);
        ragdoll.activate();
        ragdoll.setKinematic(true);
        const JPH::BodyID body =
            world.createDynamicBody(new JPH::BoxShape(JPH::Vec3(1.5f, 0.2f, 1.5f)),
                                    glm::vec3(0.0f, 2.8f, 0.0f));
        ASSERT_TRUE(sleeps(body));
        ASSERT_GT(world.getBodyPosition(body).y, 1.5f) << "it did not come to rest on the ragdoll";

        if (destroyed)
        {
            ragdoll.destroy();
        }
        else
        {
            ragdoll.deactivate();
        }
        EXPECT_GT(dropIn1s(body), 1.0f) << (destroyed ? "destroyed" : "deactivated");
        world.destroyBody(body);
    }
}

} // namespace
} // namespace Vestige::Testing
