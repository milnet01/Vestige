// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_mesh_colliders.cpp
/// @brief 3D_E-1455: hull and mesh colliders take their shape from the
///        object's own mesh, also after a save and a load.
#include "core/logger.h"
#include "gl_test_fixture.h"
#include "physics/physics_scene_sync.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "utils/entity_serializer.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <memory>

namespace Vestige::Test
{
namespace
{

constexpr CollisionShapeType MESH_SHAPES[] = {CollisionShapeType::CONVEX_HULL,
                                              CollisionShapeType::MESH};

class MeshColliderTest : public GLTestFixture
{
protected:
    PhysicsWorld m_world;
    ResourceManager m_resources;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (!IsSkipped())
        {
            ASSERT_TRUE(m_world.initialize());
        }
    }

    void TearDown() override { m_world.shutdown(); }

    void step(Scene& scene)
    {
        scene.update(1.0f / 60.0f);
        PhysicsSceneSync::step(scene, m_world);
    }

    /// The height of the first thing under this place; -20 for nothing.
    float heightAt(float x, float z) const
    {
        JPH::BodyID hit;
        float distance = 0.0f;
        return m_world.rayCast(glm::vec3(x, 20.0f, z), glm::vec3(0.0f, -1.0f, 0.0f), 40.0f, hit,
                               distance)
            ? 20.0f - distance
            : -20.0f;
    }

    /// A cube of 2 x 4 x 6 m, drawn from the 1 m cube mesh.
    Entity* addBlock(Scene& scene, CollisionShapeType shape)
    {
        Entity* block = scene.createEntity("Block");
        block->transform.scale = glm::vec3(2.0f, 4.0f, 6.0f);
        block->addComponent<MeshRenderer>(m_resources.getCubeMesh(),
                                          std::make_shared<Material>());
        block->addComponent<RigidBody>()->shapeType = shape;
        return block;
    }
};

TEST_F(MeshColliderTest, TheShapeComesFromTheObjectsMeshAndItsScale)
{
    for (const CollisionShapeType shape : MESH_SHAPES)
    {
        SCOPED_TRACE(static_cast<int>(shape));
        Scene scene("Mesh colliders");
        Entity* block = addBlock(scene, shape);
        step(scene);
        ASSERT_TRUE(block->getComponent<RigidBody>()->hasBody());
        EXPECT_NEAR(heightAt(0.9f, 2.9f), 2.0f, 0.02f);
        EXPECT_NEAR(heightAt(1.1f, 0.0f), -20.0f, 0.02f);

        block->transform.scale = glm::vec3(4.0f, 2.0f, -2.0f);  // mirrored, too
        step(scene);
        EXPECT_NEAR(heightAt(1.9f, 0.9f), 1.0f, 0.02f) << "the new size did not reach it";
        EXPECT_NEAR(heightAt(0.0f, 1.1f), -20.0f, 0.02f);
    }
}

TEST_F(MeshColliderTest, ASaveAndALoadKeepTheShape)
{
    for (const CollisionShapeType shape : MESH_SHAPES)
    {
        SCOPED_TRACE(static_cast<int>(shape));
        nlohmann::json saved;
        {
            Scene scene("Saved");
            saved = EntitySerializer::serializeEntity(*addBlock(scene, shape), m_resources);
        }
        Scene scene("Loaded");
        const Entity* block = EntitySerializer::deserializeEntity(saved, scene, m_resources);
        ASSERT_NE(block, nullptr);
        ASSERT_NE(block->getComponent<RigidBody>(), nullptr);
        EXPECT_EQ(block->getComponent<RigidBody>()->shapeType, shape);
        step(scene);
        EXPECT_TRUE(block->getComponent<RigidBody>()->hasBody());
        EXPECT_NEAR(heightAt(0.9f, 2.9f), 2.0f, 0.02f);
    }
}

TEST_F(MeshColliderTest, ATumblingHullKeepsItsBody)
{
    Scene scene("Tumbling");
    Entity* block = addBlock(scene, CollisionShapeType::CONVEX_HULL);
    auto* rigid = block->getComponent<RigidBody>();
    rigid->motionType = BodyMotionType::DYNAMIC;
    step(scene);
    const JPH::BodyID body = rigid->getBodyId();
    ASSERT_FALSE(body.IsInvalid());
    m_world.getSystem()->SetGravity(JPH::Vec3::sZero());
    m_world.getBodyInterface().SetAngularVelocity(body, JPH::Vec3(1.0f, 2.0f, 3.0f));
    for (int i = 0; i < 300; ++i)
    {
        step(scene);
        m_world.update(1.0f / 60.0f);
    }
    EXPECT_EQ(rigid->getBodyId(), body);
}

TEST(MeshColliderWithoutAMesh, IsReportedOnce)
{
    for (const CollisionShapeType shape : MESH_SHAPES)
    {
        PhysicsWorld world;
        ASSERT_TRUE(world.initialize());
        Scene scene("No mesh");
        scene.createEntity("Bare")->addComponent<RigidBody>()->shapeType = shape;
        Logger::clearEntries();
        for (int i = 0; i < 10; ++i)
        {
            scene.update(1.0f / 60.0f);
            PhysicsSceneSync::step(scene, world);
        }
        const auto entries = Logger::getEntries();
        EXPECT_EQ(std::count_if(entries.begin(), entries.end(), [](const LogEntry& entry)
                  {
                      return entry.level >= LogLevel::Warning;
                  }), 1) << static_cast<int>(shape);
        world.shutdown();
    }
}

} // namespace
} // namespace Vestige::Test
