// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file character_test_fixture.h
/// @brief An engine with physics, motion matching, ragdolls and dismemberment, for tests
///        of animated characters.
#pragma once

#include "alloc_counter.h"
#include "gl_test_fixture.h"

#include "animation/skeleton.h"
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "core/engine.h"
#include "core/system_events.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "scripting/action_nodes.h"
#include "scripting/node_type_registry.h"
#include "scripting/script_context.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "systems/animation_event_system.h"
#include "systems/dismemberment_system.h"
#include "systems/motion_matching_system.h"
#include "systems/ragdoll_system.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace Vestige::Test
{

/// @brief Steps an engine the way Engine::run does. The scene has a floor whose
///        top is at height 0.
class CharacterTest : public GLTestFixture
{
protected:
    static constexpr float DT = 1.0f / 60.0f;

    Engine m_engine;
    ResourceManager m_resources;
    Scene* m_scene = nullptr;
    MotionMatchingSystem* m_walkers = nullptr;
    RagdollSystem* m_ragdolls = nullptr;
    DismembermentSystem* m_dismemberment = nullptr;
    AnimationEventSystem* m_clipEvents = nullptr;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_resources.setAssetRoot(std::string(VESTIGE_SOURCE_ROOT) + "/assets");
        m_engine.getSceneManager().attachEventBus(m_engine.getEventBus());
        m_scene = m_engine.getSceneManager().createScene("Characters");
        m_engine.getSceneManager().setActiveScene("Characters");
        ASSERT_TRUE(m_engine.getPhysicsWorld().initialize());
        m_engine.getPhysicsWorld().setEventBus(m_engine.getEventBus());
        registerFirstSystems();
        m_walkers = m_engine.getSystemRegistry().registerSystem<MotionMatchingSystem>();
        m_ragdolls = m_engine.getSystemRegistry().registerSystem<RagdollSystem>();
        m_dismemberment = m_engine.getSystemRegistry().registerSystem<DismembermentSystem>();
        m_clipEvents = m_engine.getSystemRegistry().registerSystem<AnimationEventSystem>();
        ASSERT_TRUE(m_engine.getSystemRegistry().initializeAll(m_engine));
        m_engine.getSystemRegistry().subscribeSceneEvents(m_engine.getEventBus());

        Entity* floor = m_scene->createEntity("Floor");
        floor->transform.position.y = -0.5f;
        floor->addComponent<RigidBody>()->shapeSize = glm::vec3(20.0f, 0.5f, 20.0f);
    }

    /// For a test that needs systems which run before the characters'.
    virtual void registerFirstSystems() {}

    void TearDown() override
    {
        if (!m_ragdolls)
        {
            return;
        }
        m_engine.getSystemRegistry().shutdownAll();
        m_engine.getSystemRegistry().clear();
        {
            Scene::Replacement empty(*m_scene);  // bodies go before their world
        }
        m_engine.getPhysicsWorld().shutdown();
    }

    void frame(float dt = DT)
    {
        m_engine.getJobSystem().drainMainThreadQueue();
        m_engine.getSceneManager().update(dt);
        m_engine.syncPhysicsToScene(*m_scene);
        m_engine.getPhysicsWorld().update(dt);
        m_engine.getSystemRegistry().updateAll(dt);
    }

    void frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            frame();
        }
    }

    /// Runs up to @a limit frames until @a done; false when it never was.
    /// Pauses in each so that a worker thread gets its turn.
    template <typename Done>
    bool framesUntil(int limit, Done done)
    {
        for (int i = 0; i < limit; ++i)
        {
            if (done())
            {
                return true;
            }
            frame();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        return done();
    }

    void setPlaying(bool playing)
    {
        m_engine.getEventBus().publish(ScenePlaybackChangedEvent(playing));
    }

    /// A model from assets/models, standing on the floor.
    Entity* addCharacter(const std::string& fileName, const glm::vec3& position = glm::vec3(0.0f))
    {
        const auto model = m_resources.loadModel("models/" + fileName);
        if (!model)
        {
            return nullptr;
        }
        Entity* character = model->instantiate(*m_scene, nullptr, "Character");
        character->transform.position = position;
        return character;
    }

    /// Our own rig: faces +Z with its left on +X, 1.7 m tall.
    Entity* addBiped(const std::string& clip = "idle")
    {
        Entity* biped = addCharacter("bonedry_biped.glb");
        if (biped)
        {
            biped->getComponent<SkeletonAnimator>()->play(clip);
        }
        return biped;
    }

    /// A ball at @a from that has just been thrown.
    Entity* throwBall(const glm::vec3& from, const glm::vec3& velocity, float mass = 10.0f,
                      float radius = 0.1f)
    {
        Entity* ball = m_scene->createEntity("Ball");
        ball->transform.position = from;
        auto* body = ball->addComponent<RigidBody>();
        body->motionType = BodyMotionType::DYNAMIC;
        body->shapeType = CollisionShapeType::SPHERE;
        body->shapeSize = glm::vec3(radius);
        body->mass = mass;
        m_scene->update(0.0f);
        body->createBody(m_engine.getPhysicsWorld());
        m_engine.getPhysicsWorld().getBodyInterface().SetLinearVelocity(
            body->getBodyId(), JPH::Vec3(velocity.x, velocity.y, velocity.z));
        return ball;
    }

    static MeshRenderer* findRenderer(Entity& entity)
    {
        auto* renderer = entity.getComponent<MeshRenderer>();
        if (renderer && renderer->getMesh())
        {
            return renderer;
        }
        for (const auto& child : entity.getChildren())
        {
            if (MeshRenderer* found = findRenderer(*child))
            {
                return found;
            }
        }
        return nullptr;
    }

    /// Where a joint is drawn, from the matrices the skin gets.
    static glm::vec3 drawnJoint(Entity& character, const std::string& jointName)
    {
        const auto& animator = *character.getComponent<SkeletonAnimator>();
        const auto joint =
            static_cast<std::size_t>(animator.getSkeleton()->findJoint(jointName));
        std::vector<glm::mat4> bind;
        bindPoseInMeshSpace(*animator.getSkeleton(), bind);
        return glm::vec3(findRenderer(character)->getOwner()->getWorldMatrix()
                         * animator.getBoneMatrices()[joint] * bind[joint][3]);
    }

    /// Every physics body that reports this entity.
    int countBodies(std::uint32_t entityId)
    {
        const PhysicsWorld& world = m_engine.getPhysicsWorld();
        JPH::BodyIDVector all;
        world.getSystem()->GetBodies(all);
        int count = 0;
        for (const JPH::BodyID id : all)
        {
            count += world.getBodyEntity(id) == entityId ? 1 : 0;
        }
        return count;
    }

    /// Runs one script node on an entity, as its own script would.
    void runNode(Entity& entity, const std::string& type, const std::string& stringPin = "",
                 const std::string& stringValue = "")
    {
        NodeTypeRegistry nodes;
        registerActionNodeTypes(nodes);
        ScriptGraph graph;
        const std::uint32_t node = graph.addNode(type);
        if (!stringPin.empty())
        {
            graph.findNode(node)->properties[stringPin] = ScriptValue(stringValue);
        }
        ScriptInstance script;
        script.initialize(graph, entity.getId());
        ScriptContext context(script, nodes, &m_engine);
        context.executeNode(node);  // entity 0 means the script's own
    }

    /// Heap allocations the character systems make in a second of play.
    std::size_t allocationsPerSecond()
    {
        std::size_t total = 0;
        for (int i = 0; i < 60; ++i)
        {
            m_engine.getJobSystem().drainMainThreadQueue();
            m_engine.getSceneManager().update(DT);
            m_engine.syncPhysicsToScene(*m_scene);
            m_engine.getPhysicsWorld().update(DT);
            AllocationCounter counter;
            m_walkers->update(DT);
            m_ragdolls->update(DT);
            m_dismemberment->update(DT);
            m_clipEvents->update(DT);
            total += counter.count();
        }
        return total;
    }
};

} // namespace Vestige::Test
