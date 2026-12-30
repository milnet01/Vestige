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
#include "scene/game_templates_2d.h"
#include "scene/scene.h"
#include "scene/shmup_controller_2d_component.h"
#include "scene/tilemap_component.h"
#include "renderer/sprite_atlas.h"
#include "renderer/tilemap_renderer.h"
#include "sprite_test_helpers.h"
#include "systems/physics2d_system.h"
#include "systems/scene_2d_runtime.h"
#include "systems/sprite_system.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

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
    c2d->hasInitialized = true;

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

// 3D_E-1581: in Edit mode nothing had moved the camera yet, and the view stayed
// at (0, 0) wherever its object was.
TEST(Scene2DRuntime, ACameraThatHasNotRunLooksFromItsObject)
{
    Scene scene("s");
    Entity* cam = addCamera(scene);
    cam->transform.position = glm::vec3(10.0f, 0.0f, -10.0f);
    scene.update(0.0f);
    const auto placeInView = [&scene](const glm::vec2& point)
    {
        glm::mat4 vp(1.0f);
        EXPECT_TRUE(computeCamera2DViewProj(scene, 1.0f, vp));
        return glm::vec2(vp * glm::vec4(point, 0.0f, 1.0f));
    };
    EXPECT_NEAR(glm::length(placeInView({10.0f, 0.0f})), 0.0f, 1e-4f);

    auto* c2d = cam->getComponent<Camera2DComponent>();
    c2d->clampToBounds = true;  // as Play will do
    c2d->worldBounds = glm::vec4(-3.0f, 1.0f, 3.0f, 8.0f);
    EXPECT_NEAR(glm::length(placeInView({3.0f, 1.0f})), 0.0f, 1e-4f);

    stepScene2D(scene, nullptr, {}, 0.016f);
    EXPECT_NEAR(glm::length(placeInView({3.0f, 1.0f})), 0.0f, 1e-4f) << "Play starts elsewhere";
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

// 3D_E-1582: a switched-off group went on running.
TEST(Scene2DRuntime, NothingBelowASwitchedOffObjectRuns)
{
    Scene scene("s");
    Entity* group = scene.createEntity("Group");
    auto owned = std::make_unique<Entity>("Child");
    auto* camera = owned->addComponent<Camera2DComponent>();
    auto* map = owned->addComponent<TilemapComponent>();
    map->scrollSpeed = glm::vec2(1.0f, 0.0f);
    owned->transform.position = glm::vec3(4.0f, 0.0f, 0.0f);
    group->addChild(std::move(owned));
    scene.update(0.0f);

    group->setActive(false);
    glm::mat4 vp(1.0f);
    EXPECT_FALSE(computeCamera2DViewProj(scene, 1.0f, vp));
    stepScene2D(scene, nullptr, {}, 0.5f);
    EXPECT_FLOAT_EQ(map->scrollOffset.x, 0.0f);
    EXPECT_FALSE(camera->hasInitialized);

    group->setActive(true);
    EXPECT_TRUE(computeCamera2DViewProj(scene, 1.0f, vp));
    stepScene2D(scene, nullptr, {}, 0.5f);
    EXPECT_FLOAT_EQ(map->scrollOffset.x, 0.5f);
    EXPECT_FLOAT_EQ(camera->position.x, 4.0f);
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
        system.syncBodies(scene);
        system.onSceneUnload(scene);
        world.shutdown();
    }

    /// A box that stays where it is.
    Entity* addSolid(const glm::vec2& centre, const glm::vec2& halfExtents)
    {
        Entity* solid = scene.createEntity("Solid");
        solid->transform.position = glm::vec3(centre, 0.0f);
        solid->addComponent<RigidBody2DComponent>()->type = BodyType2D::Static;
        solid->addComponent<Collider2DComponent>()->halfExtents = halfExtents;
        system.ensureBody(*solid);
        return solid;
    }

    /// One frame as the engine runs it: physics, then the 2D step.
    void frame(const CharacterControl2DInput& in)
    {
        world.update(1.0f / 60.0f);
        system.syncTransforms(scene);
        stepScene2D(scene, &system, in, 1.0f / 60.0f);
    }

    /// Under the hero's feet, which are 0.9 below its middle.
    inline static const glm::vec2 FLOOR = {0.0f, -1.4f};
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
    addSolid(FLOOR, {5.0f, 0.5f});
    CharacterControl2DInput in;
    in.wantsJump = true;
    in.jumpHeld = true;
    stepScene2D(scene, &system, in, 1.0f / 60.0f);
    EXPECT_GT(system.getLinearVelocity(*hero).y, 1.0f);
}

// 3D_E-1577: at the top of a jump the vertical speed is near zero too.
TEST_F(Scene2DRuntimePhysicsTest, NoSecondJumpInMidAir)
{
    addSolid(FLOOR, {5.0f, 0.5f});
    CharacterControl2DInput jump;
    jump.wantsJump = true;
    jump.jumpHeld = true;
    auto* controller = hero->getComponent<CharacterController2DComponent>();
    // A frame takes 0.16 m/s off the speed, so one of these is slower than
    // 0.05 m/s at the top.
    for (const float jumpVelocity : {9.0f, 9.04f, 9.08f, 9.12f})
    {
        SCOPED_TRACE(jumpVelocity);
        controller->jumpVelocity = jumpVelocity;
        system.setTransform(*hero, {0.0f, 0.0f}, 0.0f);
        system.setLinearVelocity(*hero, {0.0f, 0.0f});
        frame(jump);
        ASSERT_FLOAT_EQ(system.getLinearVelocity(*hero).y, jumpVelocity) << "no first jump";

        int fallingFrames = 0;
        for (int i = 0; i < 120 && fallingFrames < 10; ++i)
        {
            const float before = system.getLinearVelocity(*hero).y;
            frame(jump);  // pressed again and again on the way up and over the top
            ASSERT_LE(system.getLinearVelocity(*hero).y, before) << "jumped again in frame " << i;
            EXPECT_FALSE(controller->onGround) << "frame " << i;
            fallingFrames += before < 0.0f ? 1 : 0;
        }
        EXPECT_EQ(fallingFrames, 10) << "never came over the top";
    }
}

TEST_F(Scene2DRuntimePhysicsTest, ALandedPlayerIsOnTheGroundAgain)
{
    addSolid({0.0f, -3.0f}, {5.0f, 0.5f});
    frame({});
    const auto* controller = hero->getComponent<CharacterController2DComponent>();
    EXPECT_FALSE(controller->onGround);
    for (int i = 0; i < 120; ++i)
    {
        frame({});
    }
    EXPECT_TRUE(controller->onGround);
    EXPECT_FALSE(controller->onWall) << "a floor is no wall";
}

TEST_F(Scene2DRuntimePhysicsTest, FallingAgainstAWallSlides)
{
    auto* controller = hero->getComponent<CharacterController2DComponent>();
    // Stacked boxes, as a level is built: their seams are no ground.
    for (int i = 0; i < 10; ++i)
    {
        addSolid({0.9f, 4.0f - 2.0f * static_cast<float>(i)}, {0.5f, 1.0f});
    }
    CharacterControl2DInput right;
    right.inputX = 1.0f;
    for (int i = 0; i < 90; ++i)
    {
        frame(right);
        EXPECT_FALSE(controller->onGround) << "frame " << i;
        EXPECT_EQ(controller->wallDirection, 1) << "frame " << i;
        EXPECT_GE(system.getLinearVelocity(*hero).y, -controller->wallSlideMaxSpeed - 1e-3f);
    }
    EXPECT_LT(system.getLinearVelocity(*hero).y, -1.0f) << "it stuck to the wall";
}

TEST_F(Scene2DRuntimePhysicsTest, ASensorIsNeitherGroundNorWall)
{
    for (const glm::vec2& centre : {FLOOR, glm::vec2(0.9f, 0.0f)})
    {
        Entity* sensor = addSolid(centre, {0.5f, 0.5f});
        sensor->getComponent<Collider2DComponent>()->isSensor = true;
    }
    system.syncBodies(scene);
    stepScene2D(scene, &system, {}, 1.0f / 60.0f);
    const auto* controller = hero->getComponent<CharacterController2DComponent>();
    EXPECT_FALSE(controller->onGround);
    EXPECT_FALSE(controller->onWall);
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

    std::vector<SpriteDrawEntry> entries;
    EXPECT_EQ(SpriteSystem::collectVisible(scene, entries), 1u) << "one layer";
    const auto batches = SpriteSystem::buildBatches(entries);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].instances.size(), 2u);
}

// 3D_E-1580: the shoot-em-up template's player flies and its sky moves.
class ShmupTemplateTest : public ::testing::Test
{
protected:
    PhysicsWorld world;
    Physics2DSystem system;
    Scene scene{"s"};
    Entity* player = nullptr;
    TilemapComponent* backdrop = nullptr;
    TilemapComponent* sky = nullptr;
    Camera2DComponent* camera = nullptr;
    float aspectRatio = 0.0f;  ///< Of the picture; 0 for none.

    void SetUp() override
    {
        ASSERT_TRUE(world.initialize());
        system.setPhysicsWorldForTesting(&world);
        const auto atlas = SpriteAtlas::loadFromJson(
            Testing::writeAtlasJsonScratch("shmup_template", "stars.json", R"JSON({
              "frames": [
                { "filename": "star_small", "frame": {"x":0,"y":0,"w":32,"h":32}},
                { "filename": "star_large", "frame": {"x":32,"y":0,"w":32,"h":32}}
              ],
              "meta": {"image":"stars.png", "size":{"w":64,"h":32}}
            })JSON"));
        ASSERT_NE(atlas, nullptr);
        GameTemplate2DConfig config;
        config.atlas = atlas;
        createShmupTemplate(scene, config);
        scene.forEachEntity([this](Entity& e)
        {
            player = e.getName() == "Player" ? &e : player;
            backdrop = e.getName() == "ScrollingBackdrop"
                ? e.getComponent<TilemapComponent>() : backdrop;
            sky = e.getName() == "Space" ? e.getComponent<TilemapComponent>() : sky;
            camera = e.getName() == "Camera" ? e.getComponent<Camera2DComponent>() : camera;
        });
        ASSERT_NE(player, nullptr);
        ASSERT_NE(backdrop, nullptr);
        ASSERT_NE(sky, nullptr);
        ASSERT_NE(camera, nullptr);
        system.onSceneLoad(scene);
    }

    void TearDown() override
    {
        system.onSceneUnload(scene);
        world.shutdown();
    }

    void hold(float inputX, float inputY, int frames)
    {
        CharacterControl2DInput in;
        in.inputX = inputX;
        in.inputY = inputY;
        for (int i = 0; i < frames; ++i)
        {
            stepScene2D(scene, &system, in, 1.0f / 60.0f, aspectRatio);
            world.update(1.0f / 60.0f);
            system.syncTransforms(scene);
        }
    }

    /// Where a world x is across the picture: -1 at its left side, 1 at its right.
    float acrossThePicture(float worldX)
    {
        glm::mat4 viewProj(1.0f);
        EXPECT_TRUE(computeCamera2DViewProj(scene, aspectRatio, viewProj));
        return (viewProj * glm::vec4(worldX, 0.0f, 0.0f, 1.0f)).x;
    }

    static constexpr float HALF_SHIP = 0.5f;  ///< The drawn ship is one unit wide.
    static constexpr int ACROSS = 600;        ///< Frames enough to fly across any picture here.
};

TEST_F(ShmupTemplateTest, TheMovementKeysFlyThePlayer)
{
    const glm::vec3 start = player->transform.position;
    hold(1.0f, 1.0f, 30);
    const glm::vec3 moved = player->transform.position - start;
    EXPECT_GT(moved.x, 2.0f);
    EXPECT_GT(moved.y, 2.0f);
    EXPECT_LT(glm::length(moved), 5.2f) << "a diagonal is faster than straight on";

    hold(0.0f, 0.0f, 2);
    const glm::vec3 stopped = player->transform.position;
    hold(0.0f, 0.0f, 10);
    EXPECT_NEAR(player->transform.position.x, stopped.x, 1e-3f) << "it drifts with no key held";
}

TEST_F(ShmupTemplateTest, ThePlayerStopsAtTheEdgeOfTheScreen)
{
    hold(-1.0f, -1.0f, 240);
    EXPECT_NEAR(player->transform.position.x, -8.0f, 0.01f);
    EXPECT_NEAR(player->transform.position.y, -7.0f, 0.01f);
}

// 3D_E-1852: it stopped at 8 either way, 56 % of a 16:9 picture.
TEST_F(ShmupTemplateTest, TheShipFliesToTheSidesOfAnyPicture)
{
    for (const float shape : {4.0f / 3.0f, 16.0f / 10.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f})
    {
        SCOPED_TRACE(shape);
        aspectRatio = shape;
        hold(-1.0f, -1.0f, ACROSS);
        EXPECT_NEAR(acrossThePicture(player->transform.position.x - HALF_SHIP), -1.0f, 2e-3f);
        EXPECT_NEAR(player->transform.position.y, -7.0f, 0.01f);
        hold(1.0f, 1.0f, ACROSS);
        EXPECT_NEAR(acrossThePicture(player->transform.position.x + HALF_SHIP), 1.0f, 2e-3f);
        EXPECT_NEAR(player->transform.position.y, 7.0f, 0.01f);
    }
}

TEST_F(ShmupTemplateTest, TheShipComesBackIntoAPictureThatShrinks)
{
    aspectRatio = 32.0f / 9.0f;
    hold(1.0f, 0.0f, ACROSS);
    aspectRatio = 4.0f / 3.0f;
    hold(0.0f, 0.0f, ACROSS);
    EXPECT_NEAR(acrossThePicture(player->transform.position.x + HALF_SHIP), 1.0f, 2e-3f);

    aspectRatio = 0.05f;  // 0.8 wide, less than the ship
    hold(1.0f, 0.0f, ACROSS);
    EXPECT_NEAR(player->transform.position.x, 0.0f, 0.01f);
}

TEST_F(ShmupTemplateTest, TheSidesAreThoseOfWhereTheCameraLooks)
{
    camera->worldBounds = glm::vec4(30.0f, 0.0f, 30.0f, 0.0f);
    aspectRatio = 16.0f / 9.0f;
    hold(1.0f, 0.0f, ACROSS);
    EXPECT_NEAR(player->transform.position.x, 30.0f + 8.0f * aspectRatio - HALF_SHIP, 0.01f);
}

TEST_F(ShmupTemplateTest, AShipFromAnOlderSceneKeepsItsArea)
{
    player->getComponent<ShmupController2DComponent>()->useViewWidth = false;
    aspectRatio = 16.0f / 9.0f;
    hold(1.0f, 0.0f, ACROSS);
    EXPECT_NEAR(player->transform.position.x, 8.0f, 0.01f);
}

// 3D_E-1852: at 32:9 the ship would have flown 8 units past the last star.
TEST_F(ShmupTemplateTest, TheBackdropIsBehindTheShipOnTheWidestScreens)
{
    scene.update(0.0f);
    aspectRatio = 3.0f * 16.0f / 9.0f;  // three screens side by side
    for (const TilemapComponent* map : {backdrop, sky})
    {
        SCOPED_TRACE(map->getOwner()->getName());
        const float left = map->getOwner()->getWorldPosition().x;
        const float right = left + static_cast<float>(map->layers[0].width) * map->tileWorldSize;
        EXPECT_LE(acrossThePicture(left), -1.0f);
        EXPECT_GE(acrossThePicture(right), 1.0f);
    }
}

TEST_F(ShmupTemplateTest, TheStarsMoveDownAndStillFillTheScreen)
{
    const auto instancesNow = [this]
    {
        std::vector<SpriteInstance> out;
        buildTilemapInstances(*backdrop, 0, backdrop->getOwner()->getWorldMatrix(), 0.99f, out);
        return out;
    };
    scene.update(0.0f);
    const auto before = instancesNow();
    ASSERT_GT(before.size(), 20u) << "an empty sky";
    hold(0.0f, 0.0f, 30);  // half a second at 2 units a second
    const auto after = instancesNow();
    ASSERT_EQ(after.size(), before.size());
    for (std::size_t i = 0; i < after.size(); ++i)
    {
        const float fell = before[i].transformRow1.z - after[i].transformRow1.z;
        // 1 down, or the 20 rows less that 1 back up to the top.
        EXPECT_TRUE(std::abs(fell - 1.0f) < 0.01f || std::abs(fell + 19.0f) < 0.01f) << fell;
        EXPECT_FLOAT_EQ(after[i].transformRow0.z, before[i].transformRow0.z);
        EXPECT_GE(after[i].transformRow1.z, -9.5f);
        EXPECT_LT(after[i].transformRow1.z, 10.5f);
    }
}

// 3D_E-1805: the player could walk off the end of the level.
TEST(SideScrollerTemplateWalls, ThePlayerCannotLeaveTheLevelAtEitherEnd)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Physics2DSystem system;
    system.setPhysicsWorldForTesting(&world);
    {
        Scene scene("SideScroller");
        createSideScrollerTemplate(scene);
        system.onSceneLoad(scene);
        Entity* player = nullptr;
        float groundEnd = 0.0f;
        scene.forEachEntity([&](Entity& e)
        {
            player = e.getName() == "Player" ? &e : player;
            groundEnd = e.getName() == "Ground"
                ? e.getComponent<Collider2DComponent>()->halfExtents.x : groundEnd;
        });
        ASSERT_NE(player, nullptr);
        ASSERT_GT(groundEnd, 0.0f);

        for (const float direction : {-1.0f, 1.0f})
        {
            CharacterControl2DInput in;
            in.inputX = direction;
            in.jumpHeld = true;
            for (int i = 0; i < 900; ++i)  // 15 s, jumping all the way
            {
                in.wantsJump = i % 30 == 0;
                stepScene2D(scene, &system, in, 1.0f / 60.0f);
                world.update(1.0f / 60.0f);
                system.syncTransforms(scene);
            }
            const float x = player->transform.position.x * direction;
            EXPECT_LT(x, groundEnd) << "direction " << direction;
            EXPECT_GT(x, groundEnd - 1.0f) << "it never reached the end, direction " << direction;
        }
        system.onSceneUnload(scene);
    }
    world.shutdown();
}

// 3D_E-1805: the push into the wall went on until the body left the ground, and
// the wall's friction took upward speed, more of it the faster the frames came.
TEST(SideScrollerTemplateWalls, AJumpAgainstTheWallIsAsHighAtAnyFrameRate)
{
    const auto jumpHeight = [](int framesPerSecond, bool isPressing)
    {
        const float dt = 1.0f / static_cast<float>(framesPerSecond);
        PhysicsWorld world;
        EXPECT_TRUE(world.initialize());
        Physics2DSystem system;
        system.setPhysicsWorldForTesting(&world);
        float height = 0.0f;
        {
            Scene scene("SideScroller");
            createSideScrollerTemplate(scene);
            system.onSceneLoad(scene);
            Entity* player = nullptr;
            scene.forEachEntity([&player](Entity& e)
                                { player = e.getName() == "Player" ? &e : player; });
            const auto frames = [&](float seconds, const CharacterControl2DInput& in)
            {
                float top = -100.0f;
                const int count = static_cast<int>(std::lround(seconds / dt));
                for (int i = 0; i < count; ++i)
                {
                    CharacterControl2DInput now = in;
                    now.wantsJump = in.wantsJump && i == 0;
                    stepScene2D(scene, &system, now, dt);
                    world.update(dt);
                    system.syncTransforms(scene);
                    top = std::max(top, player->transform.position.y);
                }
                return top;
            };
            // Beside Wall_Right, whose face is at 20; the player is 0.4 wide each way.
            system.setTransform(*player, glm::vec2(19.0f, 1.0f), 0.0f);
            CharacterControl2DInput in;
            in.inputX = 1.0f;
            frames(1.0f, in);
            EXPECT_NEAR(player->transform.position.x, 19.6f, 0.1f) << "not at the wall";
            const float ground = player->transform.position.y;
            in.inputX = isPressing ? 1.0f : 0.0f;
            in.wantsJump = true;
            in.jumpHeld = true;
            height = frames(2.0f, in) - ground;
            system.onSceneUnload(scene);
        }
        world.shutdown();
        return height;
    };

    const float free = jumpHeight(60, false);
    EXPECT_GT(free, 6.5f);
    for (const int rate : {30, 60, 240})
    {
        EXPECT_NEAR(jumpHeight(rate, true), free, 0.2f) << rate << " frames a second";
    }
}
