// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ragdoll_system.cpp
/// @brief Characters going limp and getting up in a running engine (3D_E-1251).

#include "character_test_fixture.h"

#include "editor/commands/delete_entity_command.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Vestige::Test
{
namespace
{

class RagdollSystemTest : public CharacterTest
{
protected:
    /// Our biped with a Ragdoll that gets up soon.
    RagdollComponent* addFigure(const std::string& clip = "idle")
    {
        Entity* figure = addBiped(clip);
        if (!figure)
        {
            return nullptr;
        }
        auto* ragdoll = figure->addComponent<RagdollComponent>();
        ragdoll->getUpDelay = 0.3f;
        frames(3);
        return ragdoll;
    }

    /// Upright. A set position alone does not move an entity that physics has moved.
    static void putAt(Entity& entity, const glm::vec3& position)
    {
        entity.transform.position = position;
        entity.transform.setLocalMatrix(glm::translate(glm::mat4(1.0f), position));
    }

    /// A biped with its origin at its hips and a RigidBody of its own around
    /// it, 1.8 m high. It does not get up by itself.
    Entity* addFigureWithOwnBody(BodyMotionType motionType)
    {
        Entity* figure = addBiped();
        if (!figure)
        {
            return nullptr;
        }
        for (const auto& child : figure->getChildren())
        {
            putAt(*child, glm::vec3(0.0f, -HIP_HEIGHT, 0.0f));
        }
        figure->transform.position.y = HIP_HEIGHT;
        auto* own = figure->addComponent<RigidBody>();
        own->motionType = motionType;
        own->shapeSize = glm::vec3(0.3f, HIP_HEIGHT, 0.3f);
        own->mass = 70.0f;
        figure->addComponent<RagdollComponent>()->getsUp = false;
        frames(3);
        return figure;
    }

    void collapse(const Entity& character)
    {
        m_ragdolls->goLimp(character.getId(), character.getWorldPosition(), glm::vec3(0.0f));
        frames(2);
    }

    static constexpr float HIP_HEIGHT = 0.9f;
};

TEST_F(RagdollSystemTest, AHardHitKnocksItOverAndItGetsUp)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    Entity& figure = *ragdoll->getOwner();
    ASSERT_TRUE(ragdoll->hasBodies());
    const float standing = drawnJoint(figure, "head").y;
    ASSERT_GT(standing, 1.0f);

    // 10 kg at 12 m/s, about 120 N*s, against 60.
    throwBall(drawnJoint(figure, "chest") + glm::vec3(0.0f, 0.0f, 1.0f),
              glm::vec3(0.0f, 0.0f, -12.0f));
    ASSERT_TRUE(framesUntil(30, [&]() { return ragdoll->isLimp(); })) << "the hit did nothing";
    const float hipsZ = drawnJoint(figure, "pelvis").z;
    ASSERT_TRUE(framesUntil(300, [&]() { return drawnJoint(figure, "head").y < 0.4f * standing; }))
        << "it did not fall";
    EXPECT_LT(drawnJoint(figure, "pelvis").z, hipsZ) << "not the way it was pushed";

    ASSERT_TRUE(framesUntil(1200, [&]()
    {
        return ragdoll->getPhase() == RagdollPhase::ANIMATED;
    })) << "it stayed down";
    frames(2);
    EXPECT_NEAR(drawnJoint(figure, "head").y, standing, 0.08f);
    EXPECT_NEAR(figure.getWorldPosition().y, 0.0f, 0.03f) << "not standing on the floor";
    EXPECT_TRUE(ragdoll->hasBodies()) << "it could not be hit again";
}

TEST_F(RagdollSystemTest, AWeakHitDoesNot)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    Entity* ball = throwBall(drawnJoint(*ragdoll->getOwner(), "chest") + glm::vec3(0.0f, 0.0f, 0.5f),
                             glm::vec3(0.0f, 0.0f, -4.0f));
    for (int i = 0; i < 60; ++i)
    {
        frame();
        ASSERT_FALSE(ragdoll->isLimp());
    }
    EXPECT_GT(ball->getWorldPosition().z, 0.0f) << "the limbs did not stop the ball";
}

/// A crate in a character's way.
Entity* addCrate(Scene& scene, const glm::vec3& position, float mass)
{
    Entity* crate = scene.createEntity("Crate");
    crate->transform.position = position;
    auto* body = crate->addComponent<RigidBody>();
    body->motionType = BodyMotionType::DYNAMIC;
    body->shapeSize = glm::vec3(0.4f);
    body->mass = mass;
    return crate;
}

// Its limbs do not give way, so everything it met seemed to hit it hard.
TEST_F(RagdollSystemTest, WalkingIntoACrateDoesNotKnockItOver)
{
    RagdollComponent* ragdoll = addFigure("walk");
    ASSERT_NE(ragdoll, nullptr);
    Entity* crate = addCrate(*m_scene, glm::vec3(0.0f, 0.4f, 1.2f), 200.0f);
    frames(10);
    const float crateZ = crate->getWorldPosition().z;
    for (int i = 0; i < 60; ++i)
    {
        ragdoll->getOwner()->transform.position.z += 3.0f * DT;
        frame();
        ASSERT_FALSE(ragdoll->isLimp()) << "frame " << i;
    }
    EXPECT_GT(crate->getWorldPosition().z, crateZ + 0.5f) << "it never touched the crate";
}

TEST_F(RagdollSystemTest, LandingOnItsFeetDoesNotKnockItOver)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    figure->transform.position.y = 2.0f;
    auto* own = figure->addComponent<RigidBody>();
    own->motionType = BodyMotionType::DYNAMIC;
    own->shapeSize = glm::vec3(0.3f, 0.9f, 0.3f);
    own->mass = 70.0f;
    auto* ragdoll = figure->addComponent<RagdollComponent>();
    for (int i = 0; i < 90; ++i)
    {
        frame();
        ASSERT_FALSE(ragdoll->isLimp()) << "frame " << i;
    }
    EXPECT_LT(figure->getWorldPosition().y, 1.0f) << "it did not land";
    throwBall(figure->getWorldPosition() + glm::vec3(0.0f, 0.3f, 1.0f),
              glm::vec3(0.0f, 0.0f, -12.0f));
    EXPECT_TRUE(framesUntil(30, [&]() { return ragdoll->isLimp(); })) << "but a hit does";
}

/// The momentum of all of a character's limbs over its weight (m/s).
glm::vec3 limbVelocity(const RagdollComponent& ragdoll, PhysicsWorld& physics)
{
    const Ragdoll& bodies = ragdoll.getRagdoll();
    glm::vec3 sum(0.0f);
    for (int i = 0; i < bodies.getBodyCount(); ++i)
    {
        const JPH::BodyID id = bodies.getBodyIdForJoint(bodies.getJointOfBody(i));
        const JPH::Vec3 velocity = physics.getBodyInterface().GetLinearVelocity(id);
        sum += glm::vec3(velocity.GetX(), velocity.GetY(), velocity.GetZ())
            / static_cast<float>(bodies.getBodyCount());
    }
    return sum;
}

// A ball that touches the chest and an arm in one step has only one push to give.
TEST_F(RagdollSystemTest, OneBallOnTwoLimbsIsOneHit)
{
    m_engine.getPhysicsWorld().getSystem()->SetGravity(JPH::Vec3::sZero());
    glm::vec3 pushed[2];
    for (const std::size_t touches : {1u, 2u})
    {
        RagdollComponent* ragdoll = addFigure();
        ASSERT_NE(ragdoll, nullptr);
        ragdoll->getsUp = false;
        ragdoll->getOwner()->transform.position.x = 5.0f * static_cast<float>(touches);
        frames(2);
        Entity* ball = m_scene->createEntity("Ball");
        CollisionEvent hit;
        hit.entityA = ball->getId();
        hit.entityB = ragdoll->getOwner()->getId();
        hit.point = drawnJoint(*ragdoll->getOwner(), "chest");
        hit.normal = glm::vec3(0.0f, 0.0f, -1.0f);
        hit.approachSpeed = hit.ownSpeedA = 10.0f;
        hit.impulse = 100.0f;
        for (std::size_t i = 0; i < touches; ++i)
        {
            m_engine.getEventBus().publish(hit);
        }
        m_ragdolls->update(DT);
        ASSERT_TRUE(ragdoll->isLimp());
        pushed[touches - 1] = limbVelocity(*ragdoll, m_engine.getPhysicsWorld());
    }
    EXPECT_LT(pushed[0].z, -0.1f);
    EXPECT_NEAR(pushed[1].z, pushed[0].z, 0.01f);
}

// Its own body takes both hits before it goes limp, so neither pushes the limbs too.
TEST_F(RagdollSystemTest, TwoHitsOnItsOwnBodyPushItOnce)
{
    m_engine.getPhysicsWorld().getSystem()->SetGravity(JPH::Vec3::sZero());
    glm::vec3 pushed[2];
    for (const std::size_t calls : {0u, 1u})
    {
        Entity* figure = addFigureWithOwnBody(BodyMotionType::DYNAMIC);
        ASSERT_NE(figure, nullptr);
        CollisionEvent hit;
        hit.entityB = figure->getId();
        hit.point = drawnJoint(*figure, "chest");
        hit.normal = glm::vec3(0.0f, 0.0f, -1.0f);
        hit.approachSpeed = hit.ownSpeedA = 10.0f;
        hit.impulse = 100.0f;
        for (const char* striker : {"Ball", "Another ball"})
        {
            hit.entityA = m_scene->createEntity(striker)->getId();
            m_engine.getEventBus().publish(hit);
        }
        if (calls > 0)
        {
            m_ragdolls->goLimp(figure->getId(), hit.point, glm::vec3(0.0f, 0.0f, -100.0f));
        }
        m_ragdolls->update(DT);
        const auto& ragdoll = *figure->getComponent<RagdollComponent>();
        ASSERT_TRUE(ragdoll.isLimp());
        pushed[calls] = limbVelocity(ragdoll, m_engine.getPhysicsWorld());
        m_scene->removeEntity(figure->getId());
    }
    EXPECT_NEAR(pushed[0].z, 0.0f, 0.01f) << "a hit counted twice";
    EXPECT_LT(pushed[1].z, -0.1f) << "a push that a script asks for counts";
}

// It was measured from the ground, so it got up as high as it had been hit.
TEST_F(RagdollSystemTest, HitInMidAirItGetsUpOnTheFloor)
{
    for (const float height : {1.5f, 6.0f})  // the floor in reach, and out of it
    {
        RagdollComponent* ragdoll = addFigure();
        ASSERT_NE(ragdoll, nullptr);
        ragdoll->getsUp = false;
        Entity& figure = *ragdoll->getOwner();
        figure.transform.position = glm::vec3(height, height, 0.0f);
        frames(2);
        collapse(figure);
        frames(240);
        m_ragdolls->getUp(figure.getId());
        frames(70);
        EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
        EXPECT_NEAR(figure.getWorldPosition().y, 0.0f, 0.05f) << "hit at " << height;
    }
}

// Undo keeps the deleted character, and with it the bodies it lay on the floor with.
TEST_F(RagdollSystemTest, DeletedWhileItLiesItLeavesNothingBehind)
{
    Entity* figure = addFigureWithOwnBody(BodyMotionType::KINEMATIC);
    ASSERT_NE(figure, nullptr);
    const auto* ragdoll = figure->getComponent<RagdollComponent>();
    collapse(*figure);
    ASSERT_TRUE(ragdoll->hasBodies());

    DeleteEntityCommand remove(*m_scene, figure->getId());
    remove.execute();
    EXPECT_FALSE(ragdoll->hasBodies()) << "its limbs still lie there";
    EXPECT_FALSE(figure->getComponent<RigidBody>()->hasBody());
    remove.undo();
    frames(3);
    EXPECT_FALSE(ragdoll->isLimp());
    EXPECT_TRUE(figure->getComponent<RigidBody>()->hasBody());
}

TEST_F(RagdollSystemTest, SwitchedOffItHasNoBodies)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    ragdoll->getsUp = false;
    Entity& figure = *ragdoll->getOwner();
    figure.setActive(false);
    frame();
    EXPECT_EQ(countBodies(figure.getId()), 0);
    figure.setActive(true);
    frames(2);
    EXPECT_GT(countBodies(figure.getId()), 0);

    // By an entity above it, while it lies down.
    Entity* group = m_scene->createEntity("Group");
    group->addChild(figure.getParent()->removeChild(&figure));
    collapse(figure);
    frames(120);
    ASSERT_TRUE(ragdoll->isLimp());
    group->setActive(false);
    frame();
    EXPECT_EQ(countBodies(figure.getId()), 0);
    group->setActive(true);
    frames(2);
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
    EXPECT_GT(countBodies(figure.getId()), 0);
    EXPECT_NEAR(figure.getWorldPosition().y, 0.0f, 0.05f) << "not standing on the floor";
}

// Nothing moves an entity that is switched off, and its own body took that old place.
TEST_F(RagdollSystemTest, SwitchedOffWhileItLiesItsOwnBodyStandsUpToo)
{
    Entity* figure = addFigureWithOwnBody(BodyMotionType::DYNAMIC);
    ASSERT_NE(figure, nullptr);
    auto* ragdoll = figure->getComponent<RagdollComponent>();
    const auto expectStanding = [&](const char* when)
    {
        for (int i = 0; i < 20; ++i)
        {
            frame();
            ASSERT_NEAR(figure->getWorldPosition().y, HIP_HEIGHT, 0.05f) << when << ", frame " << i;
        }
        EXPECT_TRUE(figure->getComponent<RigidBody>()->hasBody()) << when;
        EXPECT_FALSE(ragdoll->isLimp()) << when;
    };
    collapse(*figure);
    frames(120);
    ASSERT_LT(figure->getWorldPosition().y, 0.4f);
    figure->setActive(false);
    frames(2);
    EXPECT_EQ(countBodies(figure->getId()), 0);
    figure->setActive(true);
    expectStanding("the entity switched off and on");

    collapse(*figure);
    frames(120);
    ASSERT_LT(figure->getWorldPosition().y, 0.4f);
    ragdoll->setEnabled(false);
    frames(2);
    expectStanding("the component switched off");
}

TEST_F(RagdollSystemTest, ACopyOfAFallenCharacterStandsOnTheGround)
{
    for (const BodyMotionType motionType : {BodyMotionType::KINEMATIC, BodyMotionType::DYNAMIC})
    {
        Entity* figure = addFigureWithOwnBody(motionType);
        ASSERT_NE(figure, nullptr);
        collapse(*figure);
        frames(120);
        ASSERT_LT(figure->getWorldPosition().y, 0.4f);
        const Entity* copy = m_scene->duplicateEntity(figure->getId());
        Entity* second = m_scene->duplicateEntity(copy->getId());
        putAt(*second, figure->getWorldPosition() - glm::vec3(4.0f, 0.0f, 0.0f));
        Entity* moved = m_scene->duplicateEntity(figure->getId());
        putAt(*moved, glm::vec3(4.0f, HIP_HEIGHT, 4.0f));
        frames(3);
        EXPECT_NEAR(copy->getWorldPosition().y, HIP_HEIGHT, 0.05f);
        EXPECT_NEAR(second->getWorldPosition().y, HIP_HEIGHT, 0.05f) << "a copy of the copy";
        EXPECT_NEAR(moved->getWorldPosition().y, HIP_HEIGHT, 0.05f) << "one put elsewhere, standing";
        EXPECT_TRUE(copy->getComponent<RigidBody>()->hasBody());
        for (const std::uint32_t id :
             {figure->getId(), copy->getId(), second->getId(), moved->getId()})
        {
            m_scene->removeEntity(id);
        }
    }
}

TEST_F(RagdollSystemTest, ACopyOfAFallenCharacterHasItsOwnBodyBack)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    auto* own = figure->addComponent<RigidBody>();
    own->motionType = BodyMotionType::KINEMATIC;
    own->shapeSize = glm::vec3(0.3f, 0.9f, 0.3f);
    figure->addComponent<RagdollComponent>()->getsUp = false;
    frames(3);
    collapse(*figure);
    ASSERT_FALSE(own->isEnabled());
    const Entity* copy = m_scene->duplicateEntity(figure->getId());
    ASSERT_NE(copy, nullptr);
    frames(3);
    EXPECT_FALSE(copy->getComponent<RagdollComponent>()->isLimp());
    EXPECT_TRUE(copy->getComponent<RigidBody>()->hasBody());
    EXPECT_NEAR(copy->getWorldPosition().y, 0.0f, 0.02f) << "not on the floor but on the first one";
}

// 3D_E-1432: the fall switches its own body off. A scene saved during it holds
// the character standing, with the body on.
TEST_F(RagdollSystemTest, AFallenCharacterIsSavedWithItsBodyOn_1432)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    auto* own = figure->addComponent<RigidBody>();
    own->motionType = BodyMotionType::KINEMATIC;
    own->shapeSize = glm::vec3(0.3f, 0.9f, 0.3f);
    figure->addComponent<RagdollComponent>()->getsUp = false;
    frames(3);
    collapse(*figure);
    ASSERT_FALSE(own->isEnabled());

    const nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);

    ASSERT_TRUE(saved["components"].contains("RigidBody"));
    EXPECT_FALSE(saved["components"]["RigidBody"].contains("enabled"));
}

TEST_F(RagdollSystemTest, AScriptMakesItFallAndGetUp)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    ragdoll->getsUp = false;
    runNode(*ragdoll->getOwner(), "GoLimp");
    frames(300);
    ASSERT_TRUE(ragdoll->isLimp()) << "down until told otherwise";
    runNode(*ragdoll->getOwner(), "GetUp");
    frame();
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::GETTING_UP);
    frames(60);
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
}

TEST_F(RagdollSystemTest, NothingFallsInEditMode)
{
    setPlaying(false);
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    m_ragdolls->goLimp(ragdoll->getOwner()->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frames(5);
    EXPECT_FALSE(ragdoll->hasBodies());
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
}

TEST_F(RagdollSystemTest, StopStandsItUpWhereItStood)
{
    PlaySession session(m_engine.getSceneManager(), m_resources, m_engine.getPhysicsWorld());
    session.attach(m_engine.getEventBus());
    setPlaying(false);
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    const std::uint32_t id = ragdoll->getOwner()->getId();
    const glm::vec3 head = drawnJoint(*ragdoll->getOwner(), "head");

    setPlaying(true);
    frames(3);
    m_ragdolls->goLimp(id, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, -200.0f));
    frames(60);
    ASSERT_TRUE(m_scene->findEntityById(id)->getComponent<RagdollComponent>()->isLimp());

    setPlaying(false);
    frames(3);
    Entity* figure = m_scene->findEntityById(id);
    ASSERT_NE(figure, nullptr);
    ragdoll = figure->getComponent<RagdollComponent>();
    ASSERT_NE(ragdoll, nullptr);
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
    EXPECT_FALSE(ragdoll->hasBodies());
    EXPECT_FLOAT_EQ(ragdoll->getUpDelay, 0.3f);
    EXPECT_LT(glm::length(figure->getWorldPosition()), 1e-4f);
    EXPECT_LT(glm::length(drawnJoint(*figure, "head") - head), 0.05f);
}

// Stop without a saved copy to restore: the ragdoll itself has to let go.
TEST_F(RagdollSystemTest, LeavingPlayAloneHandsItBackToItsAnimation)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    ragdoll->getsUp = false;
    Entity& figure = *ragdoll->getOwner();
    auto& animator = *figure.getComponent<SkeletonAnimator>();
    animator.setPaused(true);  // so that it does not write the pose itself
    frame();
    const std::vector<glm::mat4> standing = animator.getJointGlobalTransforms();
    const auto head = static_cast<std::size_t>(animator.getSkeleton()->findJoint("head"));
    collapse(figure);
    frames(90);
    ASSERT_TRUE(ragdoll->isLimp());
    const auto headMoved = [&]()
    {
        return glm::distance(glm::vec3(animator.getJointGlobalTransforms()[head][3]),
                             glm::vec3(standing[head][3]));
    };
    ASSERT_GT(headMoved(), 0.2f);
    setPlaying(false);
    frame();
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
    EXPECT_FALSE(ragdoll->hasBodies());
    EXPECT_LT(headMoved(), 1e-3f) << "it kept the pose it lay in";
}

TEST_F(RagdollSystemTest, ItsLimbsFollowItsAnimation)
{
    RagdollComponent* ragdoll = addFigure("walk");
    ASSERT_NE(ragdoll, nullptr);
    Entity& figure = *ragdoll->getOwner();
    const auto shin = static_cast<std::size_t>(
        figure.getComponent<SkeletonAnimator>()->getSkeleton()->findJoint("shin_L"));
    std::vector<glm::mat4> bodies;
    float nearest = std::numeric_limits<float>::max();
    float furthest = std::numeric_limits<float>::lowest();
    for (int i = 0; i < 90; ++i)
    {
        const glm::vec3 drawn = drawnJoint(figure, "shin_L");
        frame();
        // The bodies arrive with the physics step after the frame that drew them.
        ragdoll->getRagdoll().getJointWorldMatrices(bodies);
        const glm::vec3 place(bodies[shin][3]);
        ASSERT_LT(glm::length(place - drawn), 0.01f) << "frame " << i;
        nearest = std::min(nearest, place.z);
        furthest = std::max(furthest, place.z);
    }
    EXPECT_GT(furthest - nearest, 0.1f) << "the legs did not walk";
}

// A mesh without a body gets a fixed box; the limbs take its place.
TEST_F(RagdollSystemTest, TheLimbsReplaceTheMeshBox)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    Entity& figure = *ragdoll->getOwner();
    const std::uint32_t mesh = findRenderer(figure)->getOwner()->getId();
    EXPECT_EQ(countBodies(mesh), 0);
    EXPECT_EQ(countBodies(figure.getId()), ragdoll->getRagdoll().getBodyCount());
    collapse(figure);
    frames(30);
    EXPECT_EQ(countBodies(mesh), 0) << "a box was left standing where it fell";
}

TEST_F(RagdollSystemTest, TheLimbsReplaceABoxTheMeshAlreadyHas)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    const std::uint32_t mesh = findRenderer(*figure)->getOwner()->getId();
    frames(3);
    ASSERT_EQ(countBodies(mesh), 1) << "any fixed mesh has a box";
    figure->addComponent<RagdollComponent>();
    // At once: the boxes are gathered again only when the scene has settled.
    frame();
    EXPECT_EQ(countBodies(mesh), 0) << "it would fall inside its own box";
}

TEST_F(RagdollSystemTest, ItsOwnBodyStandsInForItUntilItFalls)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    auto* own = figure->addComponent<RigidBody>();
    own->motionType = BodyMotionType::KINEMATIC;
    own->shapeSize = glm::vec3(0.3f, 0.9f, 0.3f);
    auto* ragdoll = figure->addComponent<RagdollComponent>();
    ragdoll->getsUp = false;
    frames(3);
    EXPECT_TRUE(own->hasBody());
    EXPECT_FALSE(ragdoll->hasBodies());

    collapse(*figure);
    EXPECT_TRUE(ragdoll->isLimp());
    EXPECT_FALSE(own->hasBody()) << "it would fall through its own body";
    frames(60);
    m_ragdolls->getUp(figure->getId());
    frames(70);
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
    EXPECT_TRUE(own->hasBody());
    EXPECT_FALSE(ragdoll->hasBodies());
}

TEST_F(RagdollSystemTest, AScaledCharacterGetsUpOnTheFloor)
{
    Entity* man = addCharacter("CesiumMan.glb");
    ASSERT_NE(man, nullptr);
    man->transform.scale = glm::vec3(2.0f);
    auto* ragdoll = man->addComponent<RagdollComponent>();
    ragdoll->getsUp = false;
    frames(3);
    const float standing = findRenderer(*man)->getOwner()->getWorldMatrix()[3].y;
    m_ragdolls->goLimp(man->getId(), glm::vec3(0.0f, 2.0f, 0.0f), glm::vec3(200.0f, 0.0f, 0.0f));
    frames(240);
    ASSERT_TRUE(ragdoll->isLimp());
    m_ragdolls->getUp(man->getId());
    frames(70);
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
    EXPECT_NEAR(findRenderer(*man)->getOwner()->getWorldMatrix()[3].y, standing, 0.05f);
    EXPECT_GT(glm::length(man->getWorldPosition()), 0.1f) << "it did not move where it fell";
}

TEST_F(RagdollSystemTest, AnAnimalFallsToo)
{
    Entity* fox = addCharacter("Fox.glb");
    ASSERT_NE(fox, nullptr);
    fox->transform.scale = glm::vec3(0.02f);
    auto* ragdoll = fox->addComponent<RagdollComponent>();
    ragdoll->getsUp = false;
    frames(3);
    ASSERT_TRUE(ragdoll->hasBodies());
    const float standing = drawnJoint(*fox, "b_Head_05").y;
    m_ragdolls->goLimp(fox->getId(), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(150.0f, 0.0f, 0.0f));
    frames(180);
    const float lying = drawnJoint(*fox, "b_Head_05").y;
    EXPECT_LT(lying, 0.6f * standing);
    EXPECT_GT(lying, -0.05f) << "it fell through the floor";
}

TEST_F(RagdollSystemTest, ACharacterWithoutASkeletonSaysSo)
{
    Entity* crate = m_scene->createEntity("Crate");
    auto* ragdoll = crate->addComponent<RagdollComponent>();
    frames(2);
    EXPECT_NE(ragdoll->problem(), nullptr);
    m_ragdolls->goLimp(crate->getId(), glm::vec3(0.0f), glm::vec3(0.0f));
    frame();
    EXPECT_FALSE(ragdoll->isLimp());
}

TEST_F(RagdollSystemTest, APushThatIsNotFiniteIsRefused)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    m_ragdolls->goLimp(ragdoll->getOwner()->getId(), glm::vec3(0.0f),
                       glm::vec3(std::numeric_limits<float>::infinity(), 0.0f, 0.0f));
    frames(2);
    EXPECT_FALSE(ragdoll->isLimp());
}

// 3D_E-1491: the square of the impulse overflowed, and every limb's velocity
// became NaN.
TEST_F(RagdollSystemTest, AHugePushKeepsEveryVelocityFinite_1491)
{
    RagdollComponent* ragdoll = addFigure();
    ASSERT_NE(ragdoll, nullptr);
    PhysicsWorld& physics = m_engine.getPhysicsWorld();
    m_ragdolls->goLimp(ragdoll->getOwner()->getId(), drawnJoint(*ragdoll->getOwner(), "chest"),
                       glm::vec3(0.0f, 1.0e20f, 0.0f));
    frames(2);
    ASSERT_TRUE(ragdoll->isLimp());

    JPH::BodyIDVector bodies;
    physics.getSystem()->GetBodies(bodies);
    float fastest = 0.0f;
    for (const JPH::BodyID body : bodies)
    {
        const JPH::Vec3 velocity = physics.getBodyInterface().GetLinearVelocity(body);
        ASSERT_FALSE(velocity.IsNaN());
        ASSERT_TRUE(std::isfinite(velocity.Length()));
        fastest = std::max(fastest, velocity.GetY());
    }
    EXPECT_GT(fastest, 50.0f) << "it was not pushed";
}

TEST_F(RagdollSystemTest, SettingsAreSavedAndCopied)
{
    Entity* figure = m_scene->createEntity("Figure");
    ASSERT_TRUE(AddComponent::addByName("Ragdoll", *figure, m_resources));
    auto* ragdoll = figure->getComponent<RagdollComponent>();
    ASSERT_NE(ragdoll, nullptr);
    ragdoll->knockdownImpulse = 12.5f;
    ragdoll->bodyMass = 90.0f;
    ragdoll->stiffness = 0.75f;
    ragdoll->getsUp = false;
    ragdoll->getUpDelay = 3.0f;
    ragdoll->getUpTime = 2.0f;

    const nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto copy = ragdoll->clone();
    const RagdollComponent* const others[] = {loaded->getComponent<RagdollComponent>(),
                                              dynamic_cast<RagdollComponent*>(copy.get())};
    for (const RagdollComponent* other : others)
    {
        ASSERT_NE(other, nullptr);
        EXPECT_FLOAT_EQ(other->knockdownImpulse, 12.5f);
        EXPECT_FLOAT_EQ(other->bodyMass, 90.0f);
        EXPECT_FLOAT_EQ(other->stiffness, 0.75f);
        EXPECT_FALSE(other->getsUp);
        EXPECT_FLOAT_EQ(other->getUpDelay, 3.0f);
        EXPECT_FLOAT_EQ(other->getUpTime, 2.0f);
    }
}

TEST_F(RagdollSystemTest, ABadSceneFileCannotSetAbsurdValues)
{
    Entity* figure = m_scene->createEntity("Figure");
    ASSERT_TRUE(AddComponent::addByName("Ragdoll", *figure, m_resources));
    nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);
    nlohmann::json& fields = saved["components"]["Ragdoll"];
    ASSERT_TRUE(fields.is_object());
    fields = {{"knockdownImpulse", -5.0}, {"bodyMass", 0.0}, {"stiffness", 1e300},
              {"getsUp", "yes"}, {"getUpDelay", "soon"}, {"getUpTime", 1e9}};
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto* ragdoll = loaded->getComponent<RagdollComponent>();
    ASSERT_NE(ragdoll, nullptr);
    EXPECT_FLOAT_EQ(ragdoll->knockdownImpulse, 0.0f);
    EXPECT_FLOAT_EQ(ragdoll->bodyMass, RagdollComponent::MIN_MASS);
    EXPECT_FLOAT_EQ(ragdoll->stiffness, 0.1f);
    EXPECT_TRUE(ragdoll->getsUp);
    EXPECT_FLOAT_EQ(ragdoll->getUpDelay, 1.5f);
    EXPECT_FLOAT_EQ(ragdoll->getUpTime, RagdollComponent::MAX_SECONDS);
}

TEST_F(RagdollSystemTest, AFrameAllocatesNothing)
{
    EXPECT_EQ(allocationsPerSecond(), 0u) << "with no ragdoll";
    RagdollComponent* ragdoll = addFigure("walk");
    ASSERT_NE(ragdoll, nullptr);
    ragdoll->getsUp = false;
    ragdoll->getUpTime = 3.0f;
    EXPECT_EQ(allocationsPerSecond(), 0u) << "walking";
    collapse(*ragdoll->getOwner());
    EXPECT_EQ(allocationsPerSecond(), 0u) << "falling";
    m_ragdolls->getUp(ragdoll->getOwner()->getId());
    frames(2);
    EXPECT_EQ(allocationsPerSecond(), 0u) << "getting up";
}

} // namespace
} // namespace Vestige::Test
