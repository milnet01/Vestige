// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_2d_runtime.cpp
/// @brief The 2D runtime the frame loop calls: camera view-projection,
/// platformer step and camera follow (3D_E-1053, finding D-10).
#include "physics/physics_world.h"
#include "scene/camera_2d_component.h"
#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/tilemap_component.h"
#include "renderer/sprite_atlas.h"
#include "sprite_test_helpers.h"
#include "systems/physics2d_system.h"
#include "systems/scene_2d_runtime.h"
#include "systems/sprite_system.h"

#include <gtest/gtest.h>

using namespace Vestige;

namespace
{
Entity* addCamera(Scene& scene, glm::vec2 followOffset = glm::vec2(0.0f))
{
    Entity* cam = scene.createEntity("Camera");
    auto* c2d = cam->addComponent<Camera2DComponent>();
    c2d->orthoHalfHeight = 5.0f;
    c2d->followOffset = followOffset;
    c2d->smoothTimeSec = 0.0f;   // snap, so one step lands on the target
    return cam;
}
} // namespace

TEST(Scene2DRuntime, NoCamera2DMeansNoSpritePass)
{
    Scene scene("s");
    glm::mat4 vp(7.0f);
    EXPECT_FALSE(computeCamera2DViewProj(scene, 1.5f, vp));
    EXPECT_FLOAT_EQ(vp[0][0], 7.0f);   // untouched
}

TEST(Scene2DRuntime, ViewProjFramesTheCameraPosition)
{
    Scene scene("s");
    Entity* cam = addCamera(scene);
    auto* c2d = cam->getComponent<Camera2DComponent>();
    c2d->position = glm::vec2(10.0f, 2.0f);

    glm::mat4 vp(1.0f);
    ASSERT_TRUE(computeCamera2DViewProj(scene, 2.0f, vp));

    // The camera centre lands mid-screen; a point half-height above lands at the top;
    // a point half-width (aspect 2 x 5) to the right lands at the right edge.
    const glm::vec4 centre = vp * glm::vec4(10.0f, 2.0f, 0.0f, 1.0f);
    const glm::vec4 top    = vp * glm::vec4(10.0f, 7.0f, 0.0f, 1.0f);
    const glm::vec4 right  = vp * glm::vec4(20.0f, 2.0f, 0.0f, 1.0f);
    EXPECT_NEAR(centre.x, 0.0f, 1e-4f);
    EXPECT_NEAR(centre.y, 0.0f, 1e-4f);
    EXPECT_NEAR(top.y, 1.0f, 1e-4f);
    EXPECT_NEAR(right.x, 1.0f, 1e-4f);
}

TEST(Scene2DRuntime, CameraFollowsThePlayerEntity)
{
    Scene scene("s");
    Entity* player = scene.createEntity("Player");
    player->addComponent<CharacterController2DComponent>();
    player->transform.position = glm::vec3(10.0f, 3.0f, 0.0f);
    Entity* cam = addCamera(scene, glm::vec2(0.0f, 2.0f));
    scene.update(0.0f);   // refresh world matrices, as the frame loop does

    stepScene2D(scene, nullptr, CharacterControl2DInput{}, 0.016f);

    const auto* c2d = cam->getComponent<Camera2DComponent>();
    EXPECT_NEAR(c2d->position.x, 10.0f, 1e-3f);
    EXPECT_NEAR(c2d->position.y, 5.0f, 1e-3f);
}

class Scene2DRuntimePhysicsTest : public ::testing::Test
{
protected:
    PhysicsWorld world;
    Physics2DSystem system;
    Scene scene{"s"};
    Entity* hero = nullptr;

    void SetUp() override
    {
        ASSERT_TRUE(world.initialize());
        system.setPhysicsWorldForTesting(&world);
        hero = scene.createEntity("Player");
        auto* rb = hero->addComponent<RigidBody2DComponent>();
        rb->type = BodyType2D::Dynamic;
        rb->mass = 1.0f;
        rb->fixedRotation = true;
        auto* cc = hero->addComponent<Collider2DComponent>();
        cc->shape = ColliderShape2D::Capsule;
        cc->radius = 0.4f;
        cc->height = 1.8f;
        hero->addComponent<CharacterController2DComponent>();
        system.ensureBody(*hero);
    }

    void TearDown() override
    {
        system.removeBody(*hero);
        world.shutdown();
    }
};

TEST_F(Scene2DRuntimePhysicsTest, HeldRightDrivesThePlayerRight)
{
    CharacterControl2DInput in;
    in.inputX = 1.0f;
    for (int i = 0; i < 5; ++i)
    {
        stepScene2D(scene, &system, in, 1.0f / 60.0f);
    }
    EXPECT_GT(system.getLinearVelocity(*hero).x, 0.5f);
}

TEST_F(Scene2DRuntimePhysicsTest, JumpPressLaunchesAGroundedPlayer)
{
    // A body at rest has no vertical speed, which the step reads as grounded.
    CharacterControl2DInput in;
    in.wantsJump = true;
    in.jumpHeld = true;
    stepScene2D(scene, &system, in, 1.0f / 60.0f);
    EXPECT_GT(system.getLinearVelocity(*hero).y, 1.0f);
}

TEST(Scene2DRuntime, TilemapsBecomeDrawBatches)
{
    const std::string path = Testing::writeAtlasJsonScratch("scene2d", "t.json", R"JSON({
      "frames": [
        { "filename": "grass", "frame": {"x":0,"y":0,"w":32,"h":32}, "sourceSize": {"w":32,"h":32}}
      ],
      "meta": {"image":"t.png", "size":{"w":32,"h":32}}
    })JSON");
    Scene scene("s");
    Entity* e = scene.createEntity("Ground");
    auto* tm = e->addComponent<TilemapComponent>();
    tm->atlas = SpriteAtlas::loadFromJson(path);
    tm->tileDefs = {{}, {"grass", false, 0}};
    tm->addLayer("base", 2, 2);
    tm->layers[0].tiles[0] = 1;
    tm->layers[0].tiles[3] = 1;

    std::vector<SpriteSystem::Batch> batches;
    EXPECT_EQ(SpriteSystem::collectTilemapBatches(scene, batches), 2u);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].instances.size(), 2u);
}
