// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_dismemberment_system.cpp
/// @brief Characters losing limbs in a running engine (3D_E-1254), and the demo of it.

#include "character_test_fixture.h"

#include "core/demo_characters.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "editor/scene_serializer.h"
#include "environment/foliage_manager.h"
#include "physics/dismemberable_component.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

#include <limits>
#include <set>

namespace Vestige::Test
{
namespace
{

class DismembermentSystemTest : public CharacterTest
{
protected:
    /// Our biped, which can fall and lose limbs, once its limbs are known.
    Entity* addFigure(const std::string& clip = "idle")
    {
        Entity* figure = addBiped(clip);
        if (!figure)
        {
            return nullptr;
        }
        figure->addComponent<RagdollComponent>()->getsUp = false;
        auto* dismemberable = figure->addComponent<DismemberableComponent>();
        dismemberable->insideMaterial = std::make_shared<Material>();
        frames(3);
        return figure;
    }

    static DismemberableComponent& limbsOf(Entity& character)
    {
        return *character.getComponent<DismemberableComponent>();
    }

    static int jointOf(Entity& character, const std::string& name)
    {
        return character.getComponent<SkeletonAnimator>()->getSkeleton()->findJoint(name);
    }

    static std::uint32_t triangles(Entity& character)
    {
        return findRenderer(character)->getMesh()->getIndexCount() / 3;
    }

    std::vector<Entity*> severedLimbs()
    {
        std::vector<Entity*> found;
        for (const auto& child : m_scene->getRoot()->getChildren())
        {
            if (child->isTransient())
            {
                found.push_back(child.get());
            }
        }
        return found;
    }

    /// Runs frames until @a done, for what waits on a cut. A worker thread makes
    /// the cut, and on a busy machine that can take any number of frames.
    template <typename Done>
    bool cutDone(Done done)
    {
        const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!done() && std::chrono::steady_clock::now() < giveUp)
        {
            framesUntil(1, done);
        }
        return done();
    }

    bool limbsLive(std::size_t count)
    {
        return cutDone([&]() { return m_dismemberment->liveLimbCount() == count; });
    }

    /// Cuts a limb off and waits until it is there.
    Entity* sever(Entity& character, const std::string& limb,
                  const glm::vec3& impulse = glm::vec3(0.0f))
    {
        const std::size_t before = m_dismemberment->liveLimbCount();
        m_dismemberment->severLimb(character.getId(), limb, impulse);
        const bool came = limbsLive(before + 1);
        EXPECT_TRUE(came) << limb << " did not come off";
        const std::vector<Entity*> limbs = severedLimbs();
        return came && !limbs.empty() ? limbs.back() : nullptr;
    }

    static float healthOf(Entity& character, const std::string& zoneName)
    {
        for (const DismembermentZone& zone : limbsOf(character).getZones().getZones())
        {
            if (zone.zoneName == zoneName)
            {
                return zone.health;
            }
        }
        ADD_FAILURE() << "no zone " << zoneName;
        return 0.0f;
    }

    /// Reports that a body has struck a character, without moving either.
    void hit(const Entity& striker, const Entity& character, const glm::vec3& point, float impulse)
    {
        CollisionEvent event;
        event.entityA = striker.getId();
        event.entityB = character.getId();
        event.point = point;
        event.normal = glm::vec3(0.0f, 0.0f, 1.0f);
        event.approachSpeed = event.ownSpeedA = 5.0f;
        event.impulse = impulse;
        m_engine.getEventBus().publish(event);
    }

    /// The height of the top of an entity's bodies.
    float boxTop(std::uint32_t entityId)
    {
        const PhysicsWorld& world = m_engine.getPhysicsWorld();
        JPH::BodyIDVector all;
        world.getSystem()->GetBodies(all);
        float top = std::numeric_limits<float>::lowest();
        for (const JPH::BodyID id : all)
        {
            if (world.getBodyEntity(id) == entityId)
            {
                const JPH::BodyLockRead lock(world.getSystem()->GetBodyLockInterface(), id);
                top = std::max(top, lock.GetBody().GetWorldSpaceBounds().mMax.GetY());
            }
        }
        return top;
    }

    /// Cut faces drawn below an entity.
    static int cutFaces(const Entity& entity)
    {
        const auto* renderer = entity.getComponent<MeshRenderer>();
        int count = entity.getName() == "Cut face" && renderer && renderer->isEnabled() ? 1 : 0;
        for (const auto& child : entity.getChildren())
        {
            count += cutFaces(*child);
        }
        return count;
    }
};

TEST_F(DismembermentSystemTest, AHardHitTakesAnArmOffAndItWalksOn)
{
    Entity* figure = addFigure("walk");
    ASSERT_NE(figure, nullptr);
    const std::uint32_t whole = triangles(*figure);
    figure->getComponent<RagdollComponent>()->knockdownImpulse = 1.0e6f;

    // 10 kg at 12 m/s, about 120 N*s, against 60 for a lower arm.
    throwBall(drawnJoint(*figure, "forearm_L") + glm::vec3(0.8f, 0.0f, 0.0f),
              glm::vec3(-12.0f, 0.0f, 0.0f));
    ASSERT_TRUE(limbsLive(1));
    EXPECT_TRUE(limbsOf(*figure).isSevered(jointOf(*figure, "forearm_L")));
    EXPECT_FALSE(limbsOf(*figure).isSevered(jointOf(*figure, "forearm_R")));
    EXPECT_LT(triangles(*figure), whole);
    EXPECT_EQ(cutFaces(*figure), 1) << "the stump is open";

    Entity* limb = severedLimbs().front();
    EXPECT_EQ(cutFaces(*limb), 1) << "the limb is open";
    EXPECT_EQ(m_engine.getPhysicsWorld().getBodyInterface().GetMotionQuality(
                  limb->getComponent<RigidBody>()->getBodyId()),
              JPH::EMotionQuality::Discrete);
    EXPECT_EQ(limb->getChildren().back()->getComponent<MeshRenderer>()->getMaterial(),
              limbsOf(*figure).insideMaterial);
    ASSERT_TRUE(limb->getComponent<RigidBody>()->hasBody());

    EXPECT_FALSE(figure->getComponent<RagdollComponent>()->isLimp());
    float nearest = std::numeric_limits<float>::max();
    float furthest = std::numeric_limits<float>::lowest();
    for (int i = 0; i < 120; ++i)
    {
        frame();
        const float z = drawnJoint(*figure, "shin_L").z;
        nearest = std::min(nearest, z);
        furthest = std::max(furthest, z);
    }
    EXPECT_GT(furthest - nearest, 0.1f) << "it stopped walking";
    EXPECT_LT(limb->getWorldPosition().y, 0.3f) << "the limb hangs in the air";
    EXPECT_GT(limb->getWorldPosition().y, -0.1f) << "the limb fell through the floor";
}

TEST_F(DismembermentSystemTest, WeakHitsDoNothing)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    limbsOf(*figure).toughness = DismemberableComponent::MIN_TOUGHNESS;
    limbsOf(*figure).minimumImpulse = 100.0f;
    throwBall(drawnJoint(*figure, "forearm_L") + glm::vec3(0.5f, 0.0f, 0.0f),
              glm::vec3(-5.0f, 0.0f, 0.0f));
    frames(60);
    EXPECT_FALSE(limbsOf(*figure).isSevered(jointOf(*figure, "forearm_L")));
}

TEST_F(DismembermentSystemTest, FallingOnTheFloorTakesNothingOff)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    limbsOf(*figure).toughness = DismemberableComponent::MIN_TOUGHNESS;
    limbsOf(*figure).minimumImpulse = 0.0f;
    m_ragdolls->goLimp(figure->getId(), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 200.0f));
    frames(150);
    EXPECT_LT(drawnJoint(*figure, "head").y, 0.6f);
    EXPECT_EQ(m_dismemberment->liveLimbCount(), 0u);
}

// It starts out touching the body it came off, so it hits it at once.
TEST_F(DismembermentSystemTest, ASeveredLimbDoesNotTakeOffAnother)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    limbsOf(*figure).toughness = DismemberableComponent::MIN_TOUGHNESS;
    limbsOf(*figure).minimumImpulse = 0.0f;
    // Pushed inwards, against the leg.
    const Entity* limb = sever(*figure, "upper_arm_L", glm::vec3(-30.0f, 0.0f, 0.0f));
    ASSERT_NE(limb, nullptr);
    hit(*limb, *figure, drawnJoint(*figure, "head") + glm::vec3(0.0f, 0.1f, 0.0f), 1000.0f);
    for (int i = 0; i < 60; ++i)
    {
        frame();
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    EXPECT_EQ(m_dismemberment->liveLimbCount(), 1u);
}

TEST_F(DismembermentSystemTest, TheLimbStartsWhereItWasDrawn)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    figure->transform.position = glm::vec3(3.0f, 0.0f, 2.0f);
    figure->transform.rotation = glm::vec3(0.0f, 70.0f, 0.0f);
    figure->transform.scale = glm::vec3(1.5f);
    frames(3);
    const Entity* limb = sever(*figure, "forearm_L");
    ASSERT_NE(limb, nullptr);
    const glm::vec3 elbow = drawnJoint(*figure, "forearm_L");
    const glm::vec3 downTheArm = glm::normalize(elbow - drawnJoint(*figure, "upper_arm_L"));
    EXPECT_LT(glm::length(limb->getWorldPosition() - elbow), 0.03f);
    const Entity& skin = *limb->getChildren().front();
    const glm::vec3 middle(skin.getWorldMatrix()
        * glm::vec4(skin.getComponent<MeshRenderer>()->getMesh()->getLocalBounds().getCenter(), 1.0f));
    const float reach = glm::dot(middle - elbow, downTheArm);
    EXPECT_GT(reach, 0.1f) << "the limb points the wrong way";
    EXPECT_LT(reach, 0.5f);
    EXPECT_LT(glm::length(middle - elbow - reach * downTheArm), 0.15f);
}

// The cut's plane runs on under the shoulder, through the chest.
TEST_F(DismembermentSystemTest, AnArmTakesNoneOfTheChestAlong)
{
    struct Arm
    {
        const char* file;
        const char* upper;
        const char* lower;
    };
    // The biped's arm is a closed shape of its own; the man is all one skin.
    // Looks at the upper arm only: the elbow may be bent.
    const Arm arms[] = {
        {"bonedry_biped.glb", "upper_arm_L", "forearm_L"},
        {"CesiumMan.glb", "Skeleton_arm_joint_L__4_", "Skeleton_arm_joint_L__3_"},
    };
    for (const Arm& arm : arms)
    {
        Entity* figure = addCharacter(arm.file);
        ASSERT_NE(figure, nullptr) << arm.file;
        figure->addComponent<DismemberableComponent>();
        frames(3);
        const Entity* limb = sever(*figure, arm.upper);
        ASSERT_NE(limb, nullptr) << arm.file;
        const glm::vec3 shoulder = drawnJoint(*figure, arm.upper);
        const glm::vec3 upperArm = drawnJoint(*figure, arm.lower) - shoulder;
        const glm::vec3 down = glm::normalize(upperArm);
        float thickest = 0.0f;
        for (const glm::vec3& corner : limb->getComponent<RigidBody>()->collisionVertices)
        {
            const glm::vec3 offset =
                glm::vec3(limb->getWorldMatrix() * glm::vec4(corner, 1.0f)) - shoulder;
            const float along = glm::dot(offset, down);
            if (along < glm::length(upperArm))
            {
                thickest = std::max(thickest, glm::length(offset - along * down));
            }
        }
        EXPECT_LT(thickest, 0.12f) << arm.file;
        EXPECT_GT(thickest, 0.02f) << arm.file;
    }
}

TEST_F(DismembermentSystemTest, AScriptSeversALimb)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    runNode(*figure, "SeverLimb", "limb", "Head");
    EXPECT_TRUE(limbsLive(1));
    EXPECT_TRUE(limbsOf(*figure).isSevered(jointOf(*figure, "head")));
}

TEST_F(DismembermentSystemTest, WhatCannotBeCutIsLeftAlone)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    const std::uint32_t whole = triangles(*figure);
    m_dismemberment->severLimb(figure->getId(), "pelvis", glm::vec3(0.0f));
    m_dismemberment->severLimb(figure->getId(), "no such limb", glm::vec3(0.0f));
    m_dismemberment->severLimb(figure->getId(), "head",
                               glm::vec3(std::numeric_limits<float>::quiet_NaN()));
    m_dismemberment->severLimb(12345678u, "head", glm::vec3(0.0f));
    for (int i = 0; i < 40; ++i)
    {
        frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(m_dismemberment->liveLimbCount(), 0u);
    EXPECT_EQ(triangles(*figure), whole);
}

TEST_F(DismembermentSystemTest, AnAnimalLosesALimbByItsJoint)
{
    Entity* fox = addCharacter("Fox.glb");
    ASSERT_NE(fox, nullptr);
    fox->transform.scale = glm::vec3(0.02f);
    fox->addComponent<DismemberableComponent>();
    frames(3);
    const std::uint32_t whole = triangles(*fox);
    EXPECT_NE(sever(*fox, "b_Head_05"), nullptr);
    EXPECT_LT(triangles(*fox), whole);
    EXPECT_GT(triangles(*fox), whole / 2) << "more than the head came off";
}

TEST_F(DismembermentSystemTest, NothingComesOffInEditMode)
{
    setPlaying(false);
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    m_dismemberment->severLimb(figure->getId(), "head", glm::vec3(0.0f));
    for (int i = 0; i < 40; ++i)
    {
        frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(m_dismemberment->liveLimbCount(), 0u);
    EXPECT_FALSE(limbsOf(*figure).isSevered(jointOf(*figure, "head")));
}

TEST_F(DismembermentSystemTest, StopPutsItsLimbsBack)
{
    PlaySession session(m_engine.getSceneManager(), m_resources, m_engine.getPhysicsWorld());
    session.attach(m_engine.getEventBus());
    setPlaying(false);
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    const std::uint32_t id = figure->getId();
    const std::uint32_t whole = triangles(*figure);

    setPlaying(true);
    frames(3);
    ASSERT_NE(sever(*m_scene->findEntityById(id), "upper_arm_L"), nullptr);
    figure = m_scene->findEntityById(id);
    ASSERT_LT(triangles(*figure), whole);

    setPlaying(false);
    frames(2);
    figure = m_scene->findEntityById(id);
    ASSERT_NE(figure, nullptr);
    EXPECT_EQ(triangles(*figure), whole);
    EXPECT_EQ(cutFaces(*figure), 0);
    EXPECT_TRUE(severedLimbs().empty());
    EXPECT_EQ(m_dismemberment->liveLimbCount(), 0u);
    EXPECT_FALSE(limbsOf(*figure).isSevered(jointOf(*figure, "upper_arm_L")));

    setPlaying(true);
    frames(3);
    EXPECT_NE(sever(*figure, "upper_arm_L"), nullptr) << "only once";
}

TEST_F(DismembermentSystemTest, LimbsAreNeverSaved)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    ASSERT_NE(sever(*figure, "head"), nullptr);
    const std::string saved = SceneSerializer::serializeToString(*m_scene, m_resources);
    EXPECT_EQ(saved.find("Cut face"), std::string::npos);
    EXPECT_EQ(saved.find("Character limb"), std::string::npos);
}

// 3D_E-1432: a mesh that comes off whole with a limb is switched off on the
// body. A scene saved in Play still holds it switched on, also in a copy.
TEST_F(DismembermentSystemTest, AMeshCutOffWholeIsSavedSwitchedOn_1432)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    const Skeleton& skeleton = *figure->getComponent<SkeletonAnimator>()->getSkeleton();
    std::vector<glm::mat4> bind;
    bindPoseInMeshSpace(skeleton, bind);
    const int head = skeleton.findJoint("head");
    const glm::vec3 joint(bind[static_cast<std::size_t>(head)][3]);
    const int neck = skeleton.m_joints[static_cast<std::size_t>(head)].parentIndex;
    const glm::vec3 up = joint - glm::vec3(bind[static_cast<std::size_t>(neck)][3]);
    // A small box wholly on the head's side of the cut.
    MeshGeometry geometry;
    Mesh::createCube().readGeometry(geometry.vertices, geometry.indices);
    for (Vertex& vertex : geometry.vertices)
    {
        vertex.position = joint + 1.5f * up + 0.2f * glm::length(up) * vertex.position;
        vertex.boneIds = glm::ivec4(head, 0, 0, 0);
        vertex.boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    }
    auto mesh = std::make_shared<Mesh>();
    mesh->upload(geometry.vertices, geometry.indices);
    Entity* helmet = findRenderer(*figure)->getOwner()->addChild(std::make_unique<Entity>("Helmet"));
    auto* renderer = helmet->addComponent<MeshRenderer>(mesh, nullptr);
    m_scene->registerEntityRecursive(helmet);

    ASSERT_NE(sever(*figure, "head"), nullptr);
    ASSERT_FALSE(renderer->isEnabled());

    const Entity* copy = m_scene->duplicateEntity(helmet->getId());
    ASSERT_NE(copy, nullptr);
    for (const Entity* saved : {static_cast<const Entity*>(helmet), copy})
    {
        const nlohmann::json j = EntitySerializer::serializeEntity(*saved, m_resources);
        ASSERT_TRUE(j["components"].contains("MeshRenderer"));
        EXPECT_FALSE(j["components"]["MeshRenderer"].contains("enabled"));
    }
}

TEST_F(DismembermentSystemTest, LimbsGoAfterTheirLifetime)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    limbsOf(*figure).limbLifetime = 0.5f;
    ASSERT_NE(sever(*figure, "head"), nullptr);
    frames(25);
    EXPECT_EQ(severedLimbs().size(), 1u);
    frames(10);
    EXPECT_TRUE(severedLimbs().empty());
    EXPECT_TRUE(limbsOf(*figure).isSevered(jointOf(*figure, "head"))) << "it does not grow back";
}

TEST_F(DismembermentSystemTest, TheNumberOfLimbsIsBounded)
{
    const char* outermostFirst[] = {"forearm_L", "upper_arm_L", "forearm_R", "upper_arm_R",
                                    "foot_L", "shin_L", "thigh_L", "foot_R", "shin_R", "thigh_R",
                                    "head"};
    std::vector<Entity*> figures = {addFigure(), addFigure()};
    for (std::size_t i = 0; i < figures.size(); ++i)
    {
        ASSERT_NE(figures[i], nullptr);
        figures[i]->transform.position.x = 3.0f * static_cast<float>(i);
        limbsOf(*figures[i]).limbLifetime = DismemberableComponent::MAX_LIFETIME;
    }
    frames(3);
    for (Entity* figure : figures)
    {
        for (const char* limb : outermostFirst)
        {
            m_dismemberment->severLimb(figure->getId(), limb, glm::vec3(0.0f));
        }
    }
    std::set<std::uint32_t> seen;
    EXPECT_TRUE(cutDone([&]()
    {
        const std::vector<Entity*> limbs = severedLimbs();
        for (const Entity* limb : limbs)
        {
            seen.insert(limb->getId());
        }
        EXPECT_LE(limbs.size(), DismembermentSystem::MAX_LIVE_LIMBS);
        EXPECT_EQ(limbs.size(), m_dismemberment->liveLimbCount());
        return seen.size() == 22;
    })) << seen.size() << " of 22 limbs came off";
    EXPECT_EQ(m_dismemberment->liveLimbCount(), DismembermentSystem::MAX_LIVE_LIMBS);
}

TEST_F(DismembermentSystemTest, AFallenCharacterLosesALimbWhereItLies)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    auto* ragdoll = figure->getComponent<RagdollComponent>();
    m_ragdolls->goLimp(figure->getId(), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 200.0f));
    frames(120);
    const int bodies = ragdoll->getRagdoll().getBodyCount();
    const glm::vec3 hips = drawnJoint(*figure, "pelvis");
    ASSERT_NE(sever(*figure, "upper_arm_L"), nullptr);
    EXPECT_TRUE(ragdoll->isLimp());
    EXPECT_EQ(ragdoll->getRagdoll().getBodyCount(), bodies - 2) << "upper and lower arm";
    frames(30);
    EXPECT_LT(glm::length(drawnJoint(*figure, "pelvis") - hips), 0.15f) << "it jumped";
    m_ragdolls->getUp(figure->getId());
    frames(70);
    EXPECT_EQ(ragdoll->getPhase(), RagdollPhase::ANIMATED);
}

// The first cut's face is on the piece that the second cut takes off.
TEST_F(DismembermentSystemTest, ACutHigherUpTakesTheFirstStumpAlong)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    ASSERT_NE(sever(*figure, "forearm_L"), nullptr);
    ASSERT_EQ(cutFaces(*figure), 1);
    const Entity* upperArm = sever(*figure, "upper_arm_L");
    ASSERT_NE(upperArm, nullptr);
    EXPECT_EQ(cutFaces(*figure), 1) << "the old stump hangs in the air";
    int skins = 0;
    for (const auto& child : upperArm->getChildren())
    {
        skins += child->getName() == "Skin" ? 1 : 0;
    }
    EXPECT_EQ(skins, 2) << "the arm and its old stump";
}

TEST_F(DismembermentSystemTest, ACopyIsMissingTheSameLimb)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    const auto bodies = [](const Entity& character)
    {
        return character.getComponent<RagdollComponent>()->getRagdoll().getBodyCount();
    };
    const int whole = bodies(*figure);
    ASSERT_NE(sever(*figure, "head"), nullptr);
    Entity* copy = m_scene->duplicateEntity(figure->getId());
    ASSERT_NE(copy, nullptr);
    frames(3);
    EXPECT_TRUE(limbsOf(*copy).isSevered(jointOf(*copy, "head")));
    EXPECT_EQ(triangles(*copy), triangles(*figure));
    EXPECT_EQ(bodies(*copy), whole - 1) << "a head that is not there can be hit";
    EXPECT_EQ(bodies(*figure), whole - 1);
}

// The cut takes a few frames, and the copy is made in between.
TEST_F(DismembermentSystemTest, ACopyMadeDuringACutLosesTheLimbToo)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    const std::uint32_t whole = triangles(*figure);
    m_dismemberment->severLimb(figure->getId(), "head", glm::vec3(0.0f));
    m_dismemberment->severLimb(figure->getId(), "forearm_L", glm::vec3(0.0f));
    m_dismemberment->update(DT);  // orders them
    Entity* early = m_scene->duplicateEntity(figure->getId());
    m_dismemberment->update(DT);  // starts the first
    Entity* later = m_scene->duplicateEntity(figure->getId());
    ASSERT_TRUE(early && later);
    ASSERT_EQ(triangles(*later), whole) << "the cut was already there";
    EXPECT_TRUE(limbsLive(6))
        << m_dismemberment->liveLimbCount() << " limbs, for three figures that each lose two";
    EXPECT_LT(triangles(*figure), whole);
    EXPECT_EQ(triangles(*early), triangles(*figure));
    EXPECT_EQ(triangles(*later), triangles(*figure));
}

// The stump of an upper arm still runs to where the elbow was.
TEST_F(DismembermentSystemTest, AHitOnAStumpWearsDownThatBone)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    ASSERT_NE(sever(*figure, "forearm_L"), nullptr);
    const glm::vec3 shoulder = drawnJoint(*figure, "upper_arm_L");
    const glm::vec3 elbow = drawnJoint(*figure, "forearm_L");
    Entity* ball = throwBall(glm::vec3(8.0f, 1.0f, 0.0f), glm::vec3(0.0f));
    hit(*ball, *figure, glm::mix(shoulder, elbow, 0.9f), 40.0f);
    m_dismemberment->update(DT);
    EXPECT_NEAR(healthOf(*figure, "LeftUpperArm"), 40.0f, 0.01f);
    EXPECT_NEAR(healthOf(*figure, "Head"), 120.0f, 0.01f);
    hit(*ball, *figure, glm::mix(shoulder, elbow, 1.1f), 45.0f);  // the cut face bulges out
    EXPECT_TRUE(framesUntil(500, [&]()
    {
        return limbsOf(*figure).isSevered(jointOf(*figure, "upper_arm_L"));
    }));
}

// What strikes several limbs at once wears down the one it hits hardest.
TEST_F(DismembermentSystemTest, OneBallOnTwoLimbsHurtsTheOneItHitsHardest)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    figure->getComponent<RagdollComponent>()->knockdownImpulse = 1.0e6f;
    Entity* ball = throwBall(glm::vec3(8.0f, 1.0f, 0.0f), glm::vec3(0.0f));
    Entity* other = throwBall(glm::vec3(9.0f, 1.0f, 0.0f), glm::vec3(0.0f));
    const auto middle = [&](const char* from, const char* to)
    {
        return glm::mix(drawnJoint(*figure, from), drawnJoint(*figure, to), 0.5f);
    };
    hit(*ball, *figure, middle("thigh_L", "shin_L"), 20.0f);
    hit(*ball, *figure, middle("upper_arm_L", "forearm_L"), 30.0f);
    hit(*ball, *figure, middle("upper_arm_L", "forearm_L"), 25.0f);
    hit(*other, *figure, middle("thigh_R", "shin_R"), 20.0f);
    m_dismemberment->update(DT);
    EXPECT_NEAR(healthOf(*figure, "LeftUpperArm"), 50.0f, 0.01f);
    EXPECT_NEAR(healthOf(*figure, "LeftUpperLeg"), 100.0f, 0.01f);
    EXPECT_NEAR(healthOf(*figure, "RightUpperLeg"), 80.0f, 0.01f) << "another ball counts too";
}

// Lying in a heap, its limbs lie on each other.
TEST_F(DismembermentSystemTest, ItDoesNotWearItselfDown)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    auto* own = figure->addComponent<RigidBody>();
    for (const bool standing : {false, true})  // its own body is off while it lies
    {
        own->setEnabled(standing);
        hit(*figure, *figure, drawnJoint(*figure, "head") + glm::vec3(0.0f, 0.1f, 0.0f), 50.0f);
        m_dismemberment->update(DT);
        EXPECT_NEAR(healthOf(*figure, "Head"), 120.0f, 0.01f);
    }
}

// A limp character keeps its own RigidBody, switched off.
TEST_F(DismembermentSystemTest, ACharacterFallingOnAnotherIsNoHit)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    Entity* fallen = m_scene->createEntity("Fallen");
    auto* own = fallen->addComponent<RigidBody>();
    const glm::vec3 point = drawnJoint(*figure, "head") + glm::vec3(0.0f, 0.1f, 0.0f);
    own->setEnabled(false);
    hit(*fallen, *figure, point, 50.0f);
    m_dismemberment->update(DT);
    EXPECT_NEAR(healthOf(*figure, "Head"), 120.0f, 0.01f);
    own->setEnabled(true);
    hit(*fallen, *figure, point, 50.0f);
    m_dismemberment->update(DT);
    EXPECT_LT(healthOf(*figure, "Head"), 119.0f) << "but its own body, standing, does hit";
}

TEST_F(DismembermentSystemTest, WalkingIntoACrateTakesNothingOff)
{
    Entity* figure = addFigure("walk");
    ASSERT_NE(figure, nullptr);
    Entity* crate = m_scene->createEntity("Crate");
    crate->transform.position = glm::vec3(0.0f, 0.8f, 1.4f);
    auto* body = crate->addComponent<RigidBody>();
    body->motionType = BodyMotionType::DYNAMIC;
    body->shapeSize = glm::vec3(0.4f, 0.8f, 0.4f);
    body->mass = 200.0f;
    frames(10);
    const float crateZ = crate->getWorldPosition().z;
    for (int i = 0; i < 60; ++i)
    {
        figure->transform.position.z += 3.0f * DT;
        frame();
    }
    ASSERT_GT(crate->getWorldPosition().z, crateZ + 0.5f) << "it never touched the crate";
    EXPECT_FALSE(limbsOf(*figure).getZones().getZones().empty());
    for (const DismembermentZone& zone : limbsOf(*figure).getZones().getZones())
    {
        EXPECT_FALSE(zone.severed) << zone.zoneName;
        EXPECT_GT(zone.health, 0.5f * zone.maxHealth) << zone.zoneName;
    }
}

// Its own box is as thin as the cut, but the stump swings with the arm.
TEST_F(DismembermentSystemTest, AStumpKeepsTheWholeMeshsBoxAfterAFall)
{
    Entity* figure = addFigure();
    ASSERT_NE(figure, nullptr);
    figure->getComponent<RagdollComponent>()->getUpTime = 0.1f;
    m_ragdolls->goLimp(figure->getId(), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f));
    frames(30);
    ASSERT_NE(sever(*figure, "forearm_L"), nullptr);
    m_ragdolls->getUp(figure->getId());
    frames(20);
    ASSERT_EQ(figure->getComponent<RagdollComponent>()->getPhase(), RagdollPhase::ANIMATED);
    const Entity& mesh = *findRenderer(*figure)->getOwner();
    const auto& body = *mesh.getComponent<MeshRenderer>();
    int stumps = 0;
    for (const auto& child : mesh.getChildren())
    {
        if (child->getName() == "Cut face")
        {
            ++stumps;
            const AABB& box = child->getComponent<MeshRenderer>()->getCullingBounds();
            EXPECT_EQ(box.min, body.getBounds().min);
            EXPECT_EQ(box.max, body.getBounds().max);
        }
    }
    EXPECT_EQ(stumps, 1);
}

// Without a Ragdoll its mesh has a fixed box, like any other.
TEST_F(DismembermentSystemTest, WithoutARagdollItsBoxShrinksWithIt)
{
    Entity* figure = addBiped();
    ASSERT_NE(figure, nullptr);
    figure->addComponent<DismemberableComponent>();
    frames(3);
    const std::uint32_t mesh = findRenderer(*figure)->getOwner()->getId();
    ASSERT_EQ(countBodies(mesh), 1);
    const float whole = boxTop(mesh);
    ASSERT_NE(sever(*figure, "head"), nullptr);
    frames(60);
    EXPECT_EQ(countBodies(mesh), 1);
    EXPECT_LT(boxTop(mesh), whole - 0.1f) << "there is still a head to bump into";
}

TEST_F(DismembermentSystemTest, SettingsAreSavedAndCopied)
{
    Entity* figure = m_scene->createEntity("Figure");
    ASSERT_TRUE(AddComponent::addByName("Dismemberable", *figure, m_resources));
    auto* dismemberable = figure->getComponent<DismemberableComponent>();
    ASSERT_NE(dismemberable, nullptr);
    dismemberable->toughness = 2.5f;
    dismemberable->minimumImpulse = 33.0f;
    dismemberable->limbLifetime = 7.0f;
    dismemberable->insideMaterial = std::make_shared<Material>();
    dismemberable->insideMaterial->setType(MaterialType::PBR);
    dismemberable->insideMaterial->setAlbedo(glm::vec3(0.25f, 0.5f, 0.75f));

    const nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto copy = dismemberable->clone();
    const DismemberableComponent* const others[] = {
        loaded->getComponent<DismemberableComponent>(),
        dynamic_cast<DismemberableComponent*>(copy.get())};
    for (const DismemberableComponent* other : others)
    {
        ASSERT_NE(other, nullptr);
        EXPECT_FLOAT_EQ(other->toughness, 2.5f);
        EXPECT_FLOAT_EQ(other->minimumImpulse, 33.0f);
        EXPECT_FLOAT_EQ(other->limbLifetime, 7.0f);
        ASSERT_NE(other->insideMaterial, nullptr);
        EXPECT_EQ(other->insideMaterial->getAlbedo(), glm::vec3(0.25f, 0.5f, 0.75f));
    }
}

TEST_F(DismembermentSystemTest, ABadSceneFileCannotSetAbsurdValues)
{
    Entity* figure = m_scene->createEntity("Figure");
    ASSERT_TRUE(AddComponent::addByName("Dismemberable", *figure, m_resources));
    nlohmann::json saved = EntitySerializer::serializeEntity(*figure, m_resources);
    nlohmann::json& fields = saved["components"]["Dismemberable"];
    ASSERT_TRUE(fields.is_object());
    fields = {{"toughness", -1.0}, {"minimumImpulse", "hard"}, {"limbLifetime", 1e9},
              {"insideMaterial", 7}};
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto* dismemberable = loaded->getComponent<DismemberableComponent>();
    ASSERT_NE(dismemberable, nullptr);
    EXPECT_FLOAT_EQ(dismemberable->toughness, DismemberableComponent::MIN_TOUGHNESS);
    EXPECT_FLOAT_EQ(dismemberable->minimumImpulse, 15.0f);
    EXPECT_FLOAT_EQ(dismemberable->limbLifetime, DismemberableComponent::MAX_LIFETIME);
    EXPECT_EQ(dismemberable->insideMaterial, nullptr);
}

TEST_F(DismembermentSystemTest, AFrameAllocatesNothing)
{
    Entity* figure = addFigure("walk");
    ASSERT_NE(figure, nullptr);
    EXPECT_EQ(allocationsPerSecond(), 0u) << "whole";
    ASSERT_NE(sever(*figure, "upper_arm_L"), nullptr);
    frames(3);
    EXPECT_EQ(allocationsPerSecond(), 0u) << "with a limb lying about";
}

// The material demo's station: one figure falls and gets up, the other loses
// its left arm and stays up.
TEST_F(DismembermentSystemTest, TheDemoKnocksOneOverAndTakesAnArmOffTheOther)
{
    FoliageManager foliage;
    addCharactersDemo(*m_scene, m_resources, foliage);
    m_scene->update(0.0f);
    Entity* falling = nullptr;
    Entity* walking = nullptr;
    for (const auto& child : m_scene->getRoot()->getChildren())
    {
        falling = child->getName() == "Figure (gets knocked over)" ? child.get() : falling;
        walking = child->getName() == "Figure (loses an arm)" ? child.get() : walking;
    }
    ASSERT_TRUE(falling && walking) << "assets/models/bonedry_biped.glb is missing";

    const auto* ragdoll = falling->getComponent<RagdollComponent>();
    EXPECT_TRUE(framesUntil(180, [&]() { return ragdoll->isLimp(); }));
    EXPECT_TRUE(limbsLive(1));
    EXPECT_TRUE(limbsOf(*walking).isSevered(jointOf(*walking, "upper_arm_L")));
    EXPECT_FALSE(limbsOf(*walking).isSevered(jointOf(*walking, "upper_arm_R")));
    EXPECT_TRUE(framesUntil(900, [&]() { return ragdoll->getPhase() == RagdollPhase::ANIMATED; }));
    EXPECT_FALSE(walking->getComponent<RagdollComponent>()->isLimp());
}

} // namespace
} // namespace Vestige::Test
