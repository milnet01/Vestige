// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_tween_wiring.cpp
/// @brief Tweens as a game uses them: from script nodes, Add Component and a
///        saved scene, and when their entity goes away in mid-tween (C-171).
#include "animation/tween.h"
#include "core/engine.h"
#include "editor/panels/add_component.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "scripting/action_nodes.h"
#include "scripting/node_type_registry.h"
#include "scripting/script_context.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "utils/entity_serializer.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>

namespace Vestige::Test
{

class TweenWiringTest : public ::testing::Test
{
protected:
    Engine m_engine;
    ResourceManager m_resources;
    NodeTypeRegistry m_nodes;
    Scene* m_scene = nullptr;

    void SetUp() override
    {
        registerActionNodeTypes(m_nodes);
        m_scene = m_engine.getSceneManager().createScene("Tweens");
        m_engine.getSceneManager().setActiveScene("Tweens");
    }

    /// Runs one node of @a type on @a entity, with the inputs given.
    void run(const std::string& type, const Entity& entity,
             const std::unordered_map<std::string, ScriptValue>& inputs = {})
    {
        ScriptGraph graph;
        const std::uint32_t node = graph.addNode(type);
        for (const auto& [pin, value] : inputs)
        {
            graph.findNode(node)->properties[pin] = value;
        }
        ScriptInstance script;
        script.initialize(graph, entity.getId());
        ScriptContext context(script, m_nodes, &m_engine);
        context.executeNode(node);
    }
};

TEST_F(TweenWiringTest, ScriptNodesStartAndStopTweens)
{
    Entity* door = m_scene->createEntity("Door");
    run("TweenPosition", *door, {{"target", ScriptValue(glm::vec3(8.0f, 0.0f, 0.0f))},
                                 {"duration", ScriptValue(2.0f)},
                                 {"ease", ScriptValue(std::string("EaseInQuad"))}});
    run("TweenRotation", *door, {{"target", ScriptValue(glm::vec3(0.0f, 90.0f, 0.0f))}});
    run("TweenScale", *door, {{"target", ScriptValue(glm::vec3(2.0f))},
                              {"loop", ScriptValue(std::string("PingPong"))}});
    m_scene->update(1.0f);
    EXPECT_NEAR(door->transform.position.x, 2.0f, 1e-4f);
    EXPECT_NEAR(door->transform.rotation.y, 90.0f, 1e-3f);
    EXPECT_NEAR(door->transform.scale.x, 2.0f, 1e-4f);
    m_scene->update(0.5f);
    EXPECT_NEAR(door->transform.scale.x, 1.5f, 1e-4f);

    run("StopTweens", *door);
    const glm::vec3 stoppedAt = door->transform.position;
    m_scene->update(0.5f);
    EXPECT_EQ(door->transform.position, stoppedAt);
    EXPECT_NEAR(door->transform.scale.x, 1.5f, 1e-4f);
}

TEST_F(TweenWiringTest, AnUnknownEaseOrLoopPlaysPlainly)
{
    Entity* door = m_scene->createEntity("Door");
    run("TweenPosition", *door, {{"target", ScriptValue(glm::vec3(8.0f, 0.0f, 0.0f))},
                                 {"ease", ScriptValue(std::string("Wobble"))},
                                 {"loop", ScriptValue(std::string("Sometimes"))}});
    m_scene->update(0.5f);
    EXPECT_NEAR(door->transform.position.x, 4.0f, 1e-4f);
    m_scene->update(1.0f);
    EXPECT_NEAR(door->transform.position.x, 8.0f, 1e-4f);
}

TEST_F(TweenWiringTest, RemovingTheEntityInMidTweenIsSafe)
{
    Entity* door = m_scene->createEntity("Door");
    Entity* other = m_scene->createEntity("Other");
    const std::uint32_t id = door->getId();
    run("TweenPosition", *door, {{"target", ScriptValue(glm::vec3(8.0f))}});
    run("TweenPosition", *other, {{"target", ScriptValue(glm::vec3(8.0f))}});
    m_scene->update(0.25f);
    ASSERT_TRUE(m_scene->removeEntity(id));
    m_scene->update(0.25f);
    EXPECT_EQ(m_scene->findEntityById(id), nullptr);
    EXPECT_NEAR(other->transform.position.x, 4.0f, 1e-4f);
}

TEST_F(TweenWiringTest, AddComponentAndSaveRoundTrip)
{
    Entity* fan = m_scene->createEntity("Fan");
    ASSERT_TRUE(AddComponent::addByName("Tween", *fan, m_resources));
    TransformTweenSettings& settings = fan->getComponent<TweenManager>()->startTween;
    settings.property = TransformProperty::ROTATION;
    settings.change = glm::vec3(0.0f, 360.0f, 0.0f);
    settings.duration = 2.5f;
    settings.ease = EaseType::EASE_OUT_BOUNCE;
    settings.playback = TweenPlayback::LOOP;

    const nlohmann::json saved = EntitySerializer::serializeEntity(*fan, m_resources);
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const auto* tweens = loaded->getComponent<TweenManager>();
    ASSERT_NE(tweens, nullptr);
    EXPECT_EQ(tweens->startTween.property, TransformProperty::ROTATION);
    EXPECT_EQ(tweens->startTween.change, glm::vec3(0.0f, 360.0f, 0.0f));
    EXPECT_FLOAT_EQ(tweens->startTween.duration, 2.5f);
    EXPECT_EQ(tweens->startTween.ease, EaseType::EASE_OUT_BOUNCE);
    EXPECT_EQ(tweens->startTween.playback, TweenPlayback::LOOP);
}

TEST_F(TweenWiringTest, ABadSceneFileCannotSetAbsurdValues)
{
    Entity* fan = m_scene->createEntity("Fan");
    ASSERT_TRUE(AddComponent::addByName("Tween", *fan, m_resources));
    nlohmann::json saved = EntitySerializer::serializeEntity(*fan, m_resources);
    saved["components"]["Tween"] = {{"property", 99}, {"change", {1e300, 0, 0}},
                                    {"duration", -4.0}, {"ease", 12}, {"playback", -7}};
    Entity* loaded = EntitySerializer::deserializeEntity(saved, *m_scene, m_resources);
    ASSERT_NE(loaded, nullptr);
    const TransformTweenSettings& s = loaded->getComponent<TweenManager>()->startTween;
    EXPECT_EQ(s.property, TransformProperty::SCALE);
    EXPECT_EQ(s.change, glm::vec3(0.0f));
    EXPECT_FLOAT_EQ(s.duration, 0.0f);
    EXPECT_EQ(s.ease, EaseType::LINEAR);
    EXPECT_EQ(s.playback, TweenPlayback::ONCE);
}

} // namespace Vestige::Test
