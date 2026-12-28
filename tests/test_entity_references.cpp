// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_entity_references.cpp
/// @brief 3D_E-1425: a joint's other body and an IK target still name the
///        right entity after a scene or prefab is loaded, when every id is new.
#include "animation/ik_component.h"
#include "editor/play_snapshot.h"
#include "editor/scene_serializer.h"
#include "physics/joint_component.h"
#include "physics/physics_scene_sync.h"
#include "physics/rigid_body.h"
#include "physics_test_helpers.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/entity_references.h"
#include "utils/entity_serializer.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <memory>

using namespace Vestige;

namespace
{

constexpr uint32_t MISSING = EntityReferences::MISSING_ENTITY;

/// "Hanger" is jointed to the second of two entities called "Post", and turns
/// its head to a "Lamp" inside a "Room".
void buildLinkedScene(Scene& scene)
{
    Entity* hanger = scene.createEntity("Hanger");
    hanger->transform.position = glm::vec3(0, 3, 0);
    hanger->addComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC;
    scene.createEntity("Post");
    Entity* post = scene.createEntity("Post");
    post->transform.position = glm::vec3(2, 3, 0);
    post->addComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC;
    Entity* lamp = scene.createEntity("Room")->addChild(std::make_unique<Entity>("Lamp"));
    scene.rebuildEntityIndex();
    auto* joint = hanger->addComponent<JointComponent>();
    joint->type = ConstraintType::FIXED;
    joint->connectedEntityId = post->getId();
    hanger->addComponent<IKComponent>()->targetEntityId = lamp->getId();
}

Entity* topLevel(Scene& scene, size_t index)
{
    return scene.getRoot()->getChildren()[index].get();
}

nlohmann::json savedEntities(const Scene& scene, const ResourceManager& resources)
{
    return nlohmann::json::parse(SceneSerializer::serializeToString(scene, resources))["entities"];
}

class EntityReferencesTest : public ::Vestige::Testing::PhysicsWorldFixture
{
protected:
    /// Saves @a from to a file and loads that into @a to.
    void throughAFile(const Scene& from, Scene& to)
    {
        const auto file = std::filesystem::temp_directory_path()
            / ("vestige_references_" + Testing::vestigeTestStamp() + ".scene");
        ASSERT_TRUE(SceneSerializer::saveScene(from, file, m_resources).success);
        ASSERT_TRUE(SceneSerializer::loadScene(to, file, m_resources).success);
        std::filesystem::remove(file);
    }

    ResourceManager m_resources;
};

} // namespace

TEST_F(EntityReferencesTest, ASceneFileKeepsWhatAJointAndAnIkTargetName)
{
    Scene scene("Made");
    buildLinkedScene(scene);
    Scene loaded("Loaded");
    throughAFile(scene, loaded);

    ASSERT_EQ(loaded.getRoot()->getChildren().size(), 4u);
    Entity* hanger = topLevel(loaded, 0);
    Entity* post = topLevel(loaded, 2);
    ASSERT_NE(post->getId(), topLevel(scene, 2)->getId()) << "the ids did not change: no test";
    EXPECT_EQ(hanger->getComponent<JointComponent>()->connectedEntityId, post->getId());
    EXPECT_EQ(hanger->getComponent<IKComponent>()->targetEntityId,
              topLevel(loaded, 3)->getChildren()[0]->getId());

    PhysicsSceneSync::step(loaded, world);
    EXPECT_TRUE(hanger->getComponent<JointComponent>()->isCreated())
        << "the loaded joint joins nothing";
}

TEST_F(EntityReferencesTest, SavingALoadedSceneWritesTheSameNumbers)
{
    Scene scene("Made");
    buildLinkedScene(scene);
    Scene loaded("Loaded");
    throughAFile(scene, loaded);

    const nlohmann::json saved = savedEntities(loaded, m_resources);
    EXPECT_EQ(saved, savedEntities(scene, m_resources));
    // Only the named entities carry one, counted in file order.
    EXPECT_FALSE(saved[0].contains("refId"));
    EXPECT_FALSE(saved[1].contains("refId"));
    EXPECT_EQ(saved[2]["refId"], 1);
    EXPECT_EQ(saved[3]["children"][0]["refId"], 2);
}

// A prefab placed twice is two sets of links, each to its own copy.
TEST_F(EntityReferencesTest, APrefabsLinksPointInsideItsOwnCopy)
{
    Scene scene("Made");
    Entity* pair = scene.createEntity("Pair");
    Entity* a = pair->addChild(std::make_unique<Entity>("A"));
    Entity* b = pair->addChild(std::make_unique<Entity>("B"));
    a->addComponent<JointComponent>()->connectedEntityId = b->getId();
    const nlohmann::json prefab = EntitySerializer::serializeEntity(*pair, m_resources);
    for (int i = 0; i < 2; ++i)
    {
        const Entity* copy = EntitySerializer::deserializeEntity(prefab, scene, m_resources);
        EXPECT_EQ(copy->getChildren()[0]->getComponent<JointComponent>()->connectedEntityId,
                  copy->getChildren()[1]->getId());
    }
}

// A target left out of the file: 0 would nail the body to the world, and the
// old id could be another entity's.
TEST_F(EntityReferencesTest, ALinkOutOfThePrefabJoinsNothing)
{
    Scene scene("Made");
    Entity* a = scene.createEntity("A");
    Entity* outside = scene.createEntity("Outside");
    a->addComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC;
    a->addComponent<JointComponent>()->connectedEntityId = outside->getId();
    const nlohmann::json prefab = EntitySerializer::serializeEntity(*a, m_resources);
    EXPECT_EQ(prefab["components"]["Joint"]["connectedEntityId"], MISSING);

    Scene other("Other");
    const Entity* copy = EntitySerializer::deserializeEntity(prefab, other, m_resources);
    EXPECT_EQ(copy->getComponent<JointComponent>()->connectedEntityId, MISSING);
    PhysicsSceneSync::step(other, world);
    EXPECT_FALSE(copy->getComponent<JointComponent>()->isCreated());

    // Saved again it stays missing; a transient target is not saved either.
    EXPECT_EQ(EntitySerializer::serializeEntity(*copy, m_resources), prefab);
    Entity* passing = a->addChild(std::make_unique<Entity>("Passing"));
    passing->setTransient(true);
    a->getComponent<JointComponent>()->connectedEntityId = passing->getId();
    EXPECT_EQ(savedEntities(scene, m_resources)[0]["components"]["Joint"]["connectedEntityId"],
              MISSING);
}

// Saved as a prefab, a transient entity is in the file, and so are its links.
TEST_F(EntityReferencesTest, ATransientEntitySavedByItselfKeepsItsInnerLinks)
{
    Scene scene("Made");
    Entity* limb = scene.createEntity("Limb");
    limb->setTransient(true);
    Entity* hand = limb->addChild(std::make_unique<Entity>("Hand"));
    hand->addComponent<JointComponent>()->connectedEntityId = limb->getId();
    const nlohmann::json prefab = EntitySerializer::serializeEntity(*limb, m_resources);
    const Entity* copy = EntitySerializer::deserializeEntity(prefab, scene, m_resources);
    EXPECT_EQ(copy->getChildren()[0]->getComponent<JointComponent>()->connectedEntityId,
              copy->getId());
}

// A file from before 3D_E-1425 holds the id of a session long gone, which an
// entity of this one may have. A joint to the world is no link and is left.
TEST_F(EntityReferencesTest, AnOldFilesIdNamesNobody)
{
    Scene scene("Old");
    const uint32_t living = scene.createEntity("Bystander")->getId();
    nlohmann::json entity;
    entity["name"] = "Hanger";
    entity["refId"] = "not a number";
    entity["components"]["Joint"]["connectedEntityId"] = living;
    entity["components"]["IK"]["targetEntityId"] = 0;
    const Entity* e = EntitySerializer::deserializeEntity(entity, scene, m_resources);
    EXPECT_EQ(e->getComponent<JointComponent>()->connectedEntityId, MISSING);
    EXPECT_EQ(e->getComponent<IKComponent>()->targetEntityId, 0u);
}

TEST_F(EntityReferencesTest, PlayThenStopKeepsTheLinks)
{
    Scene scene("Made");
    buildLinkedScene(scene);
    const uint32_t postId = topLevel(scene, 2)->getId();
    const uint32_t lampId = topLevel(scene, 3)->getChildren()[0]->getId();
    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(scene, m_resources));
    ASSERT_TRUE(snapshot.restore(scene, m_resources));
    const Entity* hanger = topLevel(scene, 0);
    EXPECT_EQ(hanger->getComponent<JointComponent>()->connectedEntityId, postId);
    EXPECT_EQ(hanger->getComponent<IKComponent>()->targetEntityId, lampId);
    EXPECT_NE(scene.findEntityById(postId), nullptr);
}

// 3D_E-1431: a duplicated door and frame hang together, not on the old frame.
// What names something outside the copied group goes on naming it.
TEST_F(EntityReferencesTest, ADuplicatedGroupLinksItsOwnCopies_1431)
{
    Scene scene("Made");
    const uint32_t lamp = scene.createEntity("Lamp")->getId();
    Entity* group = scene.createEntity("Doorway");
    Entity* frame = group->addChild(std::make_unique<Entity>("Frame"));
    Entity* door = group->addChild(std::make_unique<Entity>("Door"));
    Entity* handle = door->addChild(std::make_unique<Entity>("Handle"));
    door->addComponent<JointComponent>()->connectedEntityId = frame->getId();
    door->addComponent<IKComponent>()->targetEntityId = lamp;
    handle->addComponent<JointComponent>();  // joined to the world
    frame->addComponent<IKComponent>()->targetEntityId = handle->getId();
    scene.rebuildEntityIndex();

    const Entity* copy = scene.duplicateEntity(group->getId());

    ASSERT_NE(copy, nullptr);
    const Entity& newFrame = *copy->getChildren()[0];
    const Entity& newDoor = *copy->getChildren()[1];
    const Entity& newHandle = *newDoor.getChildren()[0];
    EXPECT_EQ(newDoor.getComponent<JointComponent>()->connectedEntityId, newFrame.getId());
    EXPECT_EQ(newDoor.getComponent<IKComponent>()->targetEntityId, lamp);
    EXPECT_EQ(newFrame.getComponent<IKComponent>()->targetEntityId, newHandle.getId());
    EXPECT_EQ(newHandle.getComponent<JointComponent>()->connectedEntityId, 0u);
    EXPECT_EQ(door->getComponent<JointComponent>()->connectedEntityId, frame->getId())
        << "the original was changed";
}
