// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_blocks_movement.cpp
/// @brief Only meshes marked "Blocks Movement" become camera/player colliders.
///
/// Every mesh used to collide, so the camera bumped into lily pads and small
/// flowers. What is worth colliding with depends on the scene (a pebble
/// matters to a rat), so it is a per-object flag, on by default.
#include "editor/entity_factory.h"
#include "environment/foliage_manager.h"
#include "gl_test_fixture.h"
#include "physics/physics_scene_sync.h"
#include "physics/rigid_body.h"
#include "resource/resource_manager.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "utils/entity_serializer.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace Vestige
{
namespace
{

MeshRenderer* addBoxMesh(Scene& scene, const char* name)
{
    Entity* e = scene.createEntity(name);
    auto* mr = e->addComponent<MeshRenderer>();
    mr->setBounds(AABB{glm::vec3(-0.5f), glm::vec3(0.5f)});
    return mr;
}

TEST(BlocksMovement, MeshesCollideByDefault)
{
    Scene scene;
    const MeshRenderer* mr = addBoxMesh(scene, "Rock");
    EXPECT_TRUE(mr->blocksMovement());
    EXPECT_EQ(scene.collectColliders().size(), 1u);
}

TEST(BlocksMovement, ClearedFlagDropsTheCollider)
{
    Scene scene;
    addBoxMesh(scene, "Rock");
    addBoxMesh(scene, "LilyPad")->setBlocksMovement(false);
    EXPECT_EQ(scene.collectColliders().size(), 1u);
}

TEST(BlocksMovement, FlagSurvivesClone)
{
    MeshRenderer mr;
    mr.setBlocksMovement(false);
    const auto copy = mr.clone();
    const auto* cloned = dynamic_cast<MeshRenderer*>(copy.get());
    ASSERT_NE(cloned, nullptr);
    EXPECT_FALSE(cloned->blocksMovement());
}

// 3D_E-1081: each collider comes with its entity and surface material.
TEST(BlocksMovement, CollidersCarryTheirEntityAndSurfaceMaterial)
{
    Scene scene;
    MeshRenderer* rock = addBoxMesh(scene, "Rock");
    rock->setSurfaceMaterial(SurfaceMaterial::Stone);
    addBoxMesh(scene, "LilyPad")->setBlocksMovement(false);
    addBoxMesh(scene, "Plank")->setSurfaceMaterial(SurfaceMaterial::Wood);

    std::vector<AABB> colliders;
    std::vector<BodyTag> tags = {BodyTag{}};  // stale content is cleared
    scene.collectColliders(colliders, tags);

    ASSERT_EQ(colliders.size(), 2u);
    ASSERT_EQ(tags.size(), 2u);
    EXPECT_EQ(tags[0].entity, scene.findEntity("Rock")->getId());
    EXPECT_EQ(tags[0].material, SurfaceMaterial::Stone);
    EXPECT_EQ(tags[1].entity, scene.findEntity("Plank")->getId());
    EXPECT_EQ(tags[1].material, SurfaceMaterial::Wood);
}

// A moving body stands for its mesh, so the mesh gets no static box. A shape under
// the smallest size makes no body: without its box nothing would stop at it.
TEST(BlocksMovement, OnlyAMadeMovingBodyReplacesTheBox)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene;
    const auto addMoving = [&scene](const char* name, const glm::vec3& halfSize)
    {
        Entity* entity = addBoxMesh(scene, name)->getOwner();
        auto* body = entity->addComponent<RigidBody>();
        body->motionType = BodyMotionType::DYNAMIC;
        body->shapeSize = halfSize;
        return entity;
    };
    addMoving("Crate", glm::vec3(0.5f));
    const Entity* sheet = addMoving("Sheet", glm::vec3(0.5f, 0.0005f, 0.5f));
    PhysicsSceneSync::step(scene, world);

    std::vector<AABB> colliders;
    std::vector<BodyTag> tags;
    scene.collectColliders(colliders, tags);
    ASSERT_EQ(tags.size(), 1u);
    EXPECT_EQ(tags[0].entity, sheet->getId());

    {
        Scene::Replacement empty(scene);  // bodies go before their world
    }
    world.shutdown();
}

TEST(BlocksMovement, SurfaceMaterialSurvivesClone)
{
    MeshRenderer mr;
    mr.setSurfaceMaterial(SurfaceMaterial::Metal);
    const auto copy = mr.clone();
    const auto* cloned = dynamic_cast<MeshRenderer*>(copy.get());
    ASSERT_NE(cloned, nullptr);
    EXPECT_EQ(cloned->surfaceMaterial(), SurfaceMaterial::Metal);
}

TEST(TreeCollision, TrunksAreWood)
{
    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(10.0f, 2.0f, -4.0f);
    foliage.placeTree(tree, 0.0f);

    std::vector<AABB> colliders = {AABB{glm::vec3(0.0f), glm::vec3(1.0f)}};
    std::vector<BodyTag> tags = {BodyTag{3, SurfaceMaterial::Stone}};  // a scene box already there
    foliage.appendTreeTrunkColliders(colliders, tags, 0.3f, 6.0f);

    ASSERT_EQ(colliders.size(), 2u);
    ASSERT_EQ(tags.size(), 2u);
    EXPECT_EQ(tags[0].material, SurfaceMaterial::Stone);
    EXPECT_EQ(tags[1].material, SurfaceMaterial::Wood);
    EXPECT_EQ(tags[1].entity, 0u);
}

TEST(TreeCollision, EachTreeAddsAScaledTrunkBox)
{
    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(10.0f, 2.0f, -4.0f);
    tree.scale = 2.0f;
    foliage.placeTree(tree, 0.0f);

    std::vector<AABB> colliders;
    foliage.appendTreeTrunkColliders(colliders, 0.3f, 6.0f);

    ASSERT_EQ(colliders.size(), 1u);
    EXPECT_FLOAT_EQ(colliders[0].min.x, 9.4f);
    EXPECT_FLOAT_EQ(colliders[0].max.z, -3.4f);
    EXPECT_FLOAT_EQ(colliders[0].min.y, 2.0f);
    EXPECT_FLOAT_EQ(colliders[0].max.y, 14.0f);
}

class MeshSurfaceMaterialSaveTest : public Test::GLTestFixture
{
};

// 3D_E-1081: a mesh's surface material is kept when the scene is saved.
TEST_F(MeshSurfaceMaterialSaveTest, SurfaceMaterialSurvivesSaveAndLoad)
{
    ResourceManager resources;
    Scene scene;
    Entity* cube = EntityFactory::createCube(scene, resources, glm::vec3(0.0f));
    ASSERT_NE(cube, nullptr);
    ASSERT_NE(cube->getComponent<MeshRenderer>(), nullptr);
    cube->getComponent<MeshRenderer>()->setSurfaceMaterial(SurfaceMaterial::Wood);

    const nlohmann::json j = EntitySerializer::serializeEntity(*cube, resources);
    Scene sceneIn;
    Entity* loaded = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(loaded, nullptr);
    const auto* mr = loaded->getComponent<MeshRenderer>();
    ASSERT_NE(mr, nullptr) << j.dump();
    EXPECT_EQ(mr->surfaceMaterial(), SurfaceMaterial::Wood) << j.dump();

    // A file saved before the field existed, or holding a value no
    // SurfaceMaterial has, loads as Default.
    const auto loadWith = [&](const nlohmann::json& value) -> SurfaceMaterial
    {
        nlohmann::json edited = j;
        auto& saved = edited["components"]["MeshRenderer"];
        if (value.is_null())
        {
            saved.erase("surfaceMaterial");
        }
        else
        {
            saved["surfaceMaterial"] = value;
        }
        Scene into;
        Entity* e = EntitySerializer::deserializeEntity(edited, into, resources);
        const MeshRenderer* m = e ? e->getComponent<MeshRenderer>() : nullptr;
        EXPECT_NE(m, nullptr) << edited.dump();
        return m ? m->surfaceMaterial() : SurfaceMaterial::Glass;
    };
    EXPECT_EQ(loadWith(nullptr), SurfaceMaterial::Default) << "no surfaceMaterial key";
    EXPECT_EQ(loadWith(99), SurfaceMaterial::Default) << "past the last member";
    EXPECT_EQ(loadWith(-1), SurfaceMaterial::Default) << "negative";
}

} // namespace
} // namespace Vestige
