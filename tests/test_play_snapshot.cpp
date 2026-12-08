// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_play_snapshot.cpp
/// @brief 3D_E-1367: leaving Play puts the scene back as it was on entering
///        it, with every entity's id, and physics is paused in Edit mode.
#include "core/event_bus.h"
#include "core/system_events.h"
#include "editor/command_history.h"
#include "editor/commands/transform_command.h"
#include "editor/play_session.h"
#include "editor/play_snapshot.h"
#include "editor/scene_serializer.h"
#include "physics/physics_world.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <nlohmann/json.hpp>

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

using namespace Vestige;

namespace
{

/// The scene's entities as a save writes them (timestamps left out).
nlohmann::json savedEntities(const Scene& scene, const ResourceManager& resources)
{
    return nlohmann::json::parse(SceneSerializer::serializeToString(scene, resources))["entities"];
}

/// A parent with a child, a lit entity and a spare one to delete.
struct SnapshotScene
{
    Scene scene{"Snap"};
    ResourceManager resources;
    uint32_t parentId = 0;
    uint32_t childId = 0;
    uint32_t lampId = 0;
    uint32_t spareId = 0;

    SnapshotScene()
    {
        Entity* parent = scene.createEntity("Parent");
        parent->transform.position = glm::vec3(1, 2, 3);
        parentId = parent->getId();
        Entity* child = parent->addChild(std::make_unique<Entity>("Child"));
        child->transform.position = glm::vec3(0, 1, 0);
        childId = child->getId();
        Entity* lamp = scene.createEntity("Lamp");
        lamp->addComponent<PointLightComponent>()->light.diffuse = glm::vec3(1, 0, 0);
        lampId = lamp->getId();
        spareId = scene.createEntity("Spare")->getId();
        scene.rebuildEntityIndex();
    }

    /// What a Play run might do: move, delete, create, retune.
    uint32_t play()
    {
        scene.findEntityById(parentId)->transform.position = glm::vec3(9, 9, 9);
        scene.removeEntity(spareId);
        const uint32_t spawned = scene.createEntity("Spawned")->getId();
        scene.findEntityById(lampId)->getComponent<PointLightComponent>()->light.diffuse =
            glm::vec3(0, 0, 1);
        return spawned;
    }
};

} // namespace

// INV-3
TEST(PlaySnapshot, RestoreMatchesCapture)
{
    SnapshotScene s;
    const nlohmann::json before = savedEntities(s.scene, s.resources);

    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(s.scene, s.resources));
    s.play();
    ASSERT_NE(savedEntities(s.scene, s.resources), before);

    ASSERT_TRUE(snapshot.restore(s.scene, s.resources));
    EXPECT_EQ(savedEntities(s.scene, s.resources), before);
    EXPECT_FALSE(snapshot.hasSnapshot());
}

// INV-4
TEST(PlaySnapshot, RestoreKeepsIds)
{
    SnapshotScene s;
    std::map<uint32_t, std::string> names;
    for (uint32_t id : {s.parentId, s.childId, s.lampId, s.spareId})
    {
        names[id] = s.scene.findEntityById(id)->getName();
    }

    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(s.scene, s.resources));
    const uint32_t spawned = s.play();
    ASSERT_TRUE(snapshot.restore(s.scene, s.resources));

    for (const auto& [id, name] : names)
    {
        const Entity* entity = s.scene.findEntityById(id);
        ASSERT_NE(entity, nullptr) << "id " << id << " (" << name << ") is gone";
        EXPECT_EQ(entity->getName(), name);
    }
    const Entity* child = s.scene.findEntityById(s.childId);
    ASSERT_NE(child->getParent(), nullptr);
    EXPECT_EQ(child->getParent()->getId(), s.parentId);
    EXPECT_EQ(s.scene.findEntityById(spawned), nullptr) << "an entity made in Play survived";
    EXPECT_GT(s.scene.createEntity("After")->getId(), spawned) << "an id was handed out twice";
}

// INV-5
TEST(PlaySnapshot, UndoSurvivesRestore)
{
    SnapshotScene s;
    CommandHistory history;
    const glm::vec3 one(1, 2, 3);
    const glm::vec3 moved(4, 5, 6);
    history.execute(std::make_unique<TransformCommand>(
        s.scene, s.parentId, one, glm::vec3(0), glm::vec3(1), moved, glm::vec3(0), glm::vec3(1)));
    ASSERT_EQ(s.scene.findEntityById(s.parentId)->transform.position, moved);

    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(s.scene, s.resources));
    s.play();
    ASSERT_TRUE(snapshot.restore(s.scene, s.resources));
    const Entity* parent = s.scene.findEntityById(s.parentId);
    ASSERT_NE(parent, nullptr) << "the restored entity has another id";
    ASSERT_EQ(parent->transform.position, moved);

    history.undo();
    EXPECT_EQ(parent->transform.position, one) << "the undo missed the restored entity";
}

// INV-6
TEST(PlaySnapshot, SaveCarriesNoIds)
{
    SnapshotScene s;
    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(s.scene, s.resources));
    s.play();
    ASSERT_TRUE(snapshot.restore(s.scene, s.resources));

    const auto saved = nlohmann::json::parse(SceneSerializer::serializeToString(s.scene, s.resources));
    EXPECT_EQ(saved["vestige_scene"]["format_version"].get<int>(),
              SceneSerializer::CURRENT_FORMAT_VERSION);
    std::function<void(const nlohmann::json&)> noIds = [&](const nlohmann::json& list)
    {
        for (const auto& entity : list)
        {
            EXPECT_FALSE(entity.contains("id")) << entity.value("name", std::string());
            if (entity.contains("children"))
            {
                noIds(entity["children"]);
            }
        }
    };
    noIds(saved["entities"]);
}

// INV-7
TEST(PlaySnapshot, RestoreIntoOtherSceneIsRefused)
{
    SnapshotScene s;
    Scene other("Other");
    const uint32_t keptId = other.createEntity("Kept")->getId();

    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(s.scene, s.resources));
    EXPECT_FALSE(snapshot.restore(other, s.resources));
    EXPECT_NE(other.findEntityById(keptId), nullptr);
    EXPECT_EQ(other.findEntityById(s.parentId), nullptr);
    EXPECT_FALSE(snapshot.hasSnapshot());
}

// INV-4: the active flag and the root's id come back too (commands that
// recorded a top-level parent hold the root's id).
TEST(PlaySnapshot, RestoreKeepsActiveFlagAndRootId)
{
    SnapshotScene s;
    s.scene.findEntityById(s.lampId)->setActive(false);
    const uint32_t rootId = s.scene.getRoot()->getId();

    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(s.scene, s.resources));
    s.scene.findEntityById(s.lampId)->setActive(true);
    ASSERT_TRUE(snapshot.restore(s.scene, s.resources));

    EXPECT_FALSE(s.scene.findEntityById(s.lampId)->isActive()) << "an inactive entity came back active";
    EXPECT_EQ(s.scene.getRoot()->getId(), rootId);
    EXPECT_EQ(s.scene.findEntityById(rootId), s.scene.getRoot());
}

// INV-11: a scene opened while Play holds a copy is never overwritten by it.
TEST(PlaySession, SceneOpenedDuringPlayDropsTheCopy)
{
    SceneManager scenes;
    scenes.createScene("Play");
    scenes.setActiveScene("Play");
    Scene& scene = *scenes.getActiveScene();
    scene.createEntity("Crate");
    ResourceManager resources;
    PhysicsWorld physics;
    EventBus bus;
    scenes.attachEventBus(bus);

    PlaySession session(scenes, resources, physics);
    session.attach(bus);
    bus.publish(ScenePlaybackChangedEvent(false));
    bus.publish(ScenePlaybackChangedEvent(true));
    ASSERT_TRUE(session.getSnapshot().hasSnapshot());

    uint32_t openedId = 0;
    {
        Scene::Replacement replacement(scene);  // what File > Open does
        openedId = scene.createEntity("Opened")->getId();
    }
    EXPECT_FALSE(session.getSnapshot().hasSnapshot());

    bus.publish(ScenePlaybackChangedEvent(false));
    EXPECT_NE(scene.findEntityById(openedId), nullptr) << "leaving Play overwrote the opened scene";
}

// INV-8
TEST(PlaySession, ModeChangesDriveSnapshotAndPause)
{
    SceneManager scenes;
    scenes.createScene("Play");
    scenes.setActiveScene("Play");
    Scene& scene = *scenes.getActiveScene();
    const uint32_t crateId = scene.createEntity("Crate")->getId();
    ResourceManager resources;
    PhysicsWorld physics;
    EventBus bus;

    PlaySession session(scenes, resources, physics);
    int restores = 0;
    session.setOnRestored([&restores]() { ++restores; });
    session.attach(bus);
    EXPECT_FALSE(physics.isPaused()) << "no event yet: a game with no editor runs physics";

    bus.publish(ScenePlaybackChangedEvent(false));
    EXPECT_TRUE(physics.isPaused());
    EXPECT_EQ(restores, 0) << "nothing to restore before the first Play";

    bus.publish(ScenePlaybackChangedEvent(true));
    EXPECT_FALSE(physics.isPaused());
    EXPECT_TRUE(session.getSnapshot().hasSnapshot());
    scene.findEntityById(crateId)->transform.position = glm::vec3(0, -10, 0);

    bus.publish(ScenePlaybackChangedEvent(false));
    EXPECT_TRUE(physics.isPaused());
    EXPECT_FALSE(session.getSnapshot().hasSnapshot());
    EXPECT_EQ(restores, 1);
    ASSERT_NE(scene.findEntityById(crateId), nullptr);
    EXPECT_EQ(scene.findEntityById(crateId)->transform.position, glm::vec3(0));
}

// INV-8, a start in Play: no change is announced, so the copy is taken on request.
TEST(PlaySession, StartInPlayCapturesOnRequest)
{
    SceneManager scenes;
    scenes.createScene("Play");
    scenes.setActiveScene("Play");
    ResourceManager resources;
    PhysicsWorld physics;
    EventBus bus;

    PlaySession session(scenes, resources, physics);
    session.attach(bus);
    bus.publish(ScenePlaybackChangedEvent(true));  // the editor announces Play
    EXPECT_FALSE(session.getSnapshot().hasSnapshot());
    session.captureIfPlaying();
    EXPECT_TRUE(session.getSnapshot().hasSnapshot());
}
