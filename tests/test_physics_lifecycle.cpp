// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_physics_lifecycle.cpp
/// @brief 3D_E-1454: a body and its joints go when their object leaves the
///        scene, and come back with it.
#include "editor/commands/create_entity_command.h"
#include "editor/commands/delete_entity_command.h"
#include "physics/physics_constraint.h"
#include "physics_scene_fixture.h"
#include "scene/scene_manager.h"

namespace Vestige::Testing
{
namespace
{

class PhysicsLifecycleTest : public PhysicsSceneFixture
{
protected:
    JointComponent& join(Entity& entity, EntityId other, ConstraintType type)
    {
        auto* joint = entity.addComponent<JointComponent>();
        joint->type = type;
        joint->connectedEntityId = other;
        return *joint;
    }
};

TEST_F(PhysicsLifecycleTest, ADeletedObjectTakesItsColliderAndUndoBringsItBack)
{
    Entity* group = scene.createEntity("Group");
    Entity* wall = group->addChild(std::make_unique<Entity>("Wall"));
    wall->addComponent<RigidBody>()->shapeSize = glm::vec3(1.0f);
    scene.registerEntityRecursive(wall);
    frame();
    ASSERT_EQ(standingAt(0.0f), wall->getId());

    DeleteEntityCommand remove(scene, group->getId());
    remove.execute();
    EXPECT_EQ(standingAt(0.0f), 0u) << "an invisible wall is left";
    remove.undo();
    frame();
    EXPECT_EQ(standingAt(0.0f), wall->getId());
}

TEST_F(PhysicsLifecycleTest, UndoneCreationTakesItsColliderAndRedoBringsItBack)
{
    Entity* wall = addBox("Wall", glm::vec3(0.0f, 1.0f, 0.0f), BodyMotionType::STATIC);
    CreateEntityCommand create(scene, wall->getId());
    frame();
    ASSERT_EQ(standingAt(0.0f), wall->getId());

    create.undo();
    EXPECT_EQ(standingAt(0.0f), 0u) << "an invisible wall is left";
    create.execute();
    frame();
    EXPECT_EQ(standingAt(0.0f), wall->getId());
}

TEST_F(PhysicsLifecycleTest, ADeletedObjectTakesItsJoint)
{
    Entity* post = addBox("Post", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    const JointComponent& joint = join(*sign, post->getId(), ConstraintType::FIXED);
    frame();
    ASSERT_TRUE(joint.isCreated());

    DeleteEntityCommand remove(scene, sign->getId());
    remove.execute();
    EXPECT_EQ(standingAt(3.0f), 0u);
    EXPECT_FALSE(joint.isCreated());
    EXPECT_TRUE(world.getConstraintHandles().empty());

    remove.undo();
    frames(30);
    EXPECT_EQ(standingAt(3.0f), sign->getId());
    EXPECT_TRUE(joint.isCreated());
    EXPECT_NEAR(sign->transform.position.y, 5.0f, 0.05f) << "the joint does not hold it";
}

TEST_F(PhysicsLifecycleTest, TheJointOfAnotherObjectGoesAndComesBackToo)
{
    Entity* post = addBox("Post", glm::vec3(0.0f, 5.0f, 0.0f), BodyMotionType::STATIC);
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    const JointComponent& joint = join(*sign, post->getId(), ConstraintType::FIXED);
    frame();
    ASSERT_TRUE(joint.isCreated());

    DeleteEntityCommand remove(scene, post->getId());
    remove.execute();
    EXPECT_FALSE(joint.isCreated()) << "it names a constraint that is gone";
    world.setPaused(true);
    frame();
    EXPECT_FALSE(joint.isCreated());
    remove.undo();
    frame();
    world.setPaused(false);
    EXPECT_TRUE(joint.isCreated());
    frames(30);
    EXPECT_NEAR(sign->transform.position.y, 5.0f, 0.05f) << "the joint does not hold it";
}

// As when a character that fell gets up: its own body was away meanwhile.
TEST_F(PhysicsLifecycleTest, AJointIsMadeAgainWithItsBody)
{
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    const JointComponent& joint = join(*sign, 0, ConstraintType::FIXED);
    frame();
    ASSERT_TRUE(joint.isCreated());

    bodyOf(*sign).destroyBody();
    EXPECT_FALSE(joint.isCreated()) << "it names a constraint that is gone";
    frames(30);
    EXPECT_TRUE(joint.isCreated());
    EXPECT_NEAR(sign->transform.position.y, 5.0f, 0.05f);
}

TEST_F(PhysicsLifecycleTest, ABrokenJointIsNotMendedWhenItsBodyIsMadeAgain)
{
    Entity* sign = addBox("Sign", glm::vec3(3.0f, 5.0f, 0.0f), BodyMotionType::DYNAMIC);
    join(*sign, 0, ConstraintType::FIXED).breakForce = 0.01f;
    frames(3);
    bodyOf(*sign).destroyBody();
    frames(3);
    EXPECT_TRUE(world.getConstraintHandles().empty());
}

TEST_F(PhysicsLifecycleTest, AnObjectSwitchedOffHasNoCollider)
{
    Entity* group = scene.createEntity("Group");
    Entity* wall = group->addChild(std::make_unique<Entity>("Wall"));
    wall->addComponent<RigidBody>()->shapeSize = glm::vec3(1.0f);
    frame();
    ASSERT_EQ(standingAt(0.0f), wall->getId());

    group->setActive(false);
    frame();
    EXPECT_EQ(standingAt(0.0f), 0u);
    group->setActive(true);
    frame();
    EXPECT_EQ(standingAt(0.0f), wall->getId());

    bodyOf(*wall).setEnabled(false);
    frame();
    EXPECT_EQ(standingAt(0.0f), 0u);
}

TEST_F(PhysicsLifecycleTest, ASceneSwitchTakesTheOldScenesColliders)
{
    SceneManager scenes;
    Scene* first = scenes.createScene("First");
    scenes.createScene("Second");
    Entity* wall = first->createEntity("Wall");
    wall->addComponent<RigidBody>()->shapeSize = glm::vec3(1.0f);
    const auto step = [&]()
    {
        scenes.update(DT);
        PhysicsSceneSync::step(*scenes.getActiveScene(), world);
    };
    step();
    ASSERT_EQ(standingAt(0.0f), wall->getId());

    ASSERT_TRUE(scenes.setActiveScene("Second"));
    step();
    EXPECT_EQ(standingAt(0.0f), 0u) << "a wall of the other scene stands here";
    ASSERT_TRUE(scenes.setActiveScene("First"));
    step();
    EXPECT_EQ(standingAt(0.0f), wall->getId());
}

} // namespace
} // namespace Vestige::Testing
