// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_component_serializers.cpp
/// @brief 3D_E-1574 — saving and reopening a scene, and Play then Stop, keep
///        the camera, pressure plate and every 2D component.
#include "animation/sprite_animation.h"
#include "editor/play_snapshot.h"
#include "mind/mind_component.h"
#include "mind/people_library.h"
#include "navigation/nav_agent_component.h"
#include "renderer/sprite_atlas.h"
#include "resource/resource_manager.h"
#include "scene/camera_2d_component.h"
#include "scene/camera_component.h"
#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/pressure_plate_component.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/shmup_controller_2d_component.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "sprite_test_helpers.h"
#include "utils/entity_serializer.h"
#include "utils/json_field.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

constexpr const char* kAtlas = R"({"frames":[{"filename":"idle","frame":{"x":0,"y":0,"w":8,"h":8}}],
"meta":{"image":"a.png","size":{"w":16,"h":16}}})";

void fillSprite(SpriteComponent& sprite, const std::string& atlasPath)
{
    sprite.atlas = SpriteAtlas::loadFromJson(atlasPath);
    sprite.frameName = "idle";
    sprite.tint = glm::vec4(0.1f, 0.2f, 0.3f, 0.4f);
    sprite.pivot = glm::vec2(0.25f, 0.75f);
    sprite.flipX = true;
    sprite.flipY = true;
    sprite.pixelsPerUnit = 32.0f;
    sprite.sortingLayer = -3;
    sprite.orderInLayer = 4;
    sprite.sortByY = true;
    sprite.isTransparent = false;
    sprite.animation = std::make_shared<SpriteAnimation>();
    sprite.animation->addClip({"walk", {{"w0", 80.0f}, {"w1", 90.0f}},
                               SpriteAnimationDirection::PingPong, false});
    sprite.animation->addClip({"rest", {{"r0", 70.0f}}, SpriteAnimationDirection::Reverse, true});
    sprite.animation->play("walk");
}

void fillTilemap(TilemapComponent& map, const std::shared_ptr<SpriteAtlas>& atlas)
{
    map.atlas = atlas;
    map.tileDefs = {{}, {"grass", false, 0}, {"water", true, 0}};
    map.animations = {{2, {"water_0", "water_1"}, 0.4f, true}};
    map.tileWorldSize = 2.0f;
    map.pixelsPerUnit = 16.0f;
    map.sortingLayer = 5;
    map.orderInLayer = 6;
    map.scrollSpeed = glm::vec2(0.5f, -2.0f);
    TilemapLayer& layer = map.layers[map.addLayer("Ground", 3, 2)];
    layer.zOrder = 9;
    layer.set(0, 0, 1);
    layer.set(2, 1, 2);
}

/// All nine components on one entity, no field at its default.
Entity* fill(Scene& scene, const std::string& atlasPath)
{
    Entity* e = scene.createEntity("Everything");

    auto* camera = e->addComponent<CameraComponent>();
    camera->fov = 61.0f;
    camera->nearPlane = 0.25f;
    camera->farPlane = 321.0f;
    camera->orthoSize = 7.0f;
    camera->projectionType = ProjectionType::ORTHOGRAPHIC;

    auto* plate = e->addComponent<PressurePlateComponent>();
    plate->detectionRadius = 2.5f;
    plate->detectionHeight = 0.75f;
    plate->queryInterval = 0.3f;
    plate->inverted = true;

    auto* sprite = e->addComponent<SpriteComponent>();
    fillSprite(*sprite, atlasPath);
    fillTilemap(*e->addComponent<TilemapComponent>(), sprite->atlas);

    auto* body = e->addComponent<RigidBody2DComponent>();
    body->type = BodyType2D::Kinematic;
    body->mass = 3.0f;
    body->friction = 0.9f;
    body->restitution = 0.4f;
    body->linearDamping = 0.1f;
    body->angularDamping = 0.2f;
    body->gravityScale = -0.5f;
    body->fixedRotation = true;
    body->categoryBits = 0x8;
    body->maskBits = 0xF0000001u;

    auto* collider = e->addComponent<Collider2DComponent>();
    collider->shape = ColliderShape2D::Polygon;
    collider->halfExtents = glm::vec2(1.5f, 2.5f);
    collider->radius = 0.7f;
    collider->height = 3.0f;
    collider->vertices = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}};
    collider->isSensor = true;
    collider->zThickness = 0.3f;
    collider->zOffset = -1.0f;

    auto* follow = e->addComponent<Camera2DComponent>();
    follow->orthoHalfHeight = 6.0f;
    follow->cameraZDistance = -20.0f;
    follow->followOffset = glm::vec2(1.0f, 2.0f);
    follow->deadzoneHalfSize = glm::vec2(0.5f, 0.6f);
    follow->smoothTimeSec = 0.35f;
    follow->maxSpeed = 12.0f;
    follow->clampToBounds = true;
    follow->worldBounds = glm::vec4(-1.0f, -2.0f, 3.0f, 4.0f);
    follow->keepViewInBoundsX = true;

    auto* controller = e->addComponent<CharacterController2DComponent>();
    controller->maxSpeed = 1.0f;
    controller->acceleration = 2.0f;
    controller->airAcceleration = 3.0f;
    controller->groundFriction = 4.0f;
    controller->jumpVelocity = 5.0f;
    controller->variableJumpCut = 0.6f;
    controller->coyoteTimeSec = 0.7f;
    controller->jumpBufferSec = 0.8f;
    controller->wallSlideMaxSpeed = 0.9f;

    auto* ship = e->addComponent<ShmupController2DComponent>();
    ship->moveSpeed = 3.0f;
    ship->areaMin = glm::vec2(-1.0f, -2.0f);
    ship->areaMax = glm::vec2(4.0f, 5.0f);
    ship->useViewWidth = true;
    ship->viewSideMargin = 0.25f;
    return e;
}

void expectSprite(const Entity& e, const std::string& atlasPath)
{
    const auto* sprite = e.getComponent<SpriteComponent>();
    ASSERT_NE(sprite, nullptr);
    ASSERT_NE(sprite->atlas, nullptr);
    EXPECT_EQ(sprite->atlas->sourcePath(), atlasPath);
    EXPECT_NE(sprite->atlas->find("idle"), nullptr) << "the atlas came back without its frames";
    EXPECT_EQ(sprite->frameName, "idle");
    EXPECT_EQ(sprite->tint, glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));
    EXPECT_EQ(sprite->pivot, glm::vec2(0.25f, 0.75f));
    EXPECT_TRUE(sprite->flipX);
    EXPECT_TRUE(sprite->flipY);
    EXPECT_FLOAT_EQ(sprite->pixelsPerUnit, 32.0f);
    EXPECT_EQ(sprite->sortingLayer, -3);
    EXPECT_EQ(sprite->orderInLayer, 4);
    EXPECT_TRUE(sprite->sortByY);
    EXPECT_FALSE(sprite->isTransparent);
    ASSERT_NE(sprite->animation, nullptr);
    EXPECT_EQ(sprite->animation->clipNames(), (std::vector<std::string>{"walk", "rest"}));
    EXPECT_TRUE(sprite->animation->isPlayingClip("walk"));
    const SpriteAnimationClip* walk = sprite->animation->findClip("walk");
    ASSERT_NE(walk, nullptr);
    ASSERT_EQ(walk->frames.size(), 2u);
    EXPECT_EQ(walk->frames[1].name, "w1");
    EXPECT_FLOAT_EQ(walk->frames[1].durationMs, 90.0f);
    EXPECT_EQ(walk->direction, SpriteAnimationDirection::PingPong);
    EXPECT_FALSE(walk->loop);

    const auto* map = e.getComponent<TilemapComponent>();
    ASSERT_NE(map, nullptr);
    EXPECT_EQ(map->atlas, sprite->atlas) << "the two components no longer share one atlas";
}

void expectTilemap(const Entity& e)
{
    const auto* map = e.getComponent<TilemapComponent>();
    ASSERT_NE(map, nullptr);
    ASSERT_EQ(map->tileDefs.size(), 3u);
    EXPECT_EQ(map->tileDefs[1].atlasFrameName, "grass");
    EXPECT_TRUE(map->tileDefs[2].isAnimated);
    ASSERT_EQ(map->animations.size(), 1u);
    EXPECT_EQ(map->animations[0].firstTileId, 2);
    EXPECT_EQ(map->animations[0].frames, (std::vector<std::string>{"water_0", "water_1"}));
    EXPECT_FLOAT_EQ(map->animations[0].framePeriodSec, 0.4f);
    EXPECT_TRUE(map->animations[0].pingPong);
    EXPECT_FLOAT_EQ(map->tileWorldSize, 2.0f);
    EXPECT_FLOAT_EQ(map->pixelsPerUnit, 16.0f);
    EXPECT_EQ(map->sortingLayer, 5);
    EXPECT_EQ(map->orderInLayer, 6);
    EXPECT_EQ(map->scrollSpeed, glm::vec2(0.5f, -2.0f));
    ASSERT_EQ(map->layers.size(), 1u);
    EXPECT_EQ(map->layers[0].name, "Ground");
    EXPECT_EQ(map->layers[0].width, 3);
    EXPECT_EQ(map->layers[0].height, 2);
    EXPECT_EQ(map->layers[0].zOrder, 9);
    EXPECT_EQ(map->layers[0].tiles, (std::vector<TileId>{1, 0, 0, 0, 0, 2}));
}

void expectCameraAndPlate(const Entity& e)
{
    const auto* camera = e.getComponent<CameraComponent>();
    ASSERT_NE(camera, nullptr);
    EXPECT_FLOAT_EQ(camera->fov, 61.0f);
    EXPECT_FLOAT_EQ(camera->nearPlane, 0.25f);
    EXPECT_FLOAT_EQ(camera->farPlane, 321.0f);
    EXPECT_FLOAT_EQ(camera->orthoSize, 7.0f);
    EXPECT_EQ(camera->projectionType, ProjectionType::ORTHOGRAPHIC);

    const auto* plate = e.getComponent<PressurePlateComponent>();
    ASSERT_NE(plate, nullptr);
    EXPECT_FLOAT_EQ(plate->detectionRadius, 2.5f);
    EXPECT_FLOAT_EQ(plate->detectionHeight, 0.75f);
    EXPECT_FLOAT_EQ(plate->queryInterval, 0.3f);
    EXPECT_TRUE(plate->inverted);
}

void expectPhysics2D(const Entity& e)
{
    const auto* body = e.getComponent<RigidBody2DComponent>();
    ASSERT_NE(body, nullptr);
    EXPECT_EQ(body->type, BodyType2D::Kinematic);
    EXPECT_FLOAT_EQ(body->mass, 3.0f);
    EXPECT_FLOAT_EQ(body->friction, 0.9f);
    EXPECT_FLOAT_EQ(body->restitution, 0.4f);
    EXPECT_FLOAT_EQ(body->linearDamping, 0.1f);
    EXPECT_FLOAT_EQ(body->angularDamping, 0.2f);
    EXPECT_FLOAT_EQ(body->gravityScale, -0.5f);
    EXPECT_TRUE(body->fixedRotation);
    EXPECT_EQ(body->categoryBits, 0x8u);
    EXPECT_EQ(body->maskBits, 0xF0000001u);

    const auto* collider = e.getComponent<Collider2DComponent>();
    ASSERT_NE(collider, nullptr);
    EXPECT_EQ(collider->shape, ColliderShape2D::Polygon);
    EXPECT_EQ(collider->halfExtents, glm::vec2(1.5f, 2.5f));
    EXPECT_FLOAT_EQ(collider->radius, 0.7f);
    EXPECT_FLOAT_EQ(collider->height, 3.0f);
    ASSERT_EQ(collider->vertices.size(), 3u);
    EXPECT_EQ(collider->vertices[2], glm::vec2(0.0f, 1.0f));
    EXPECT_TRUE(collider->isSensor);
    EXPECT_FLOAT_EQ(collider->zThickness, 0.3f);
    EXPECT_FLOAT_EQ(collider->zOffset, -1.0f);
}

void expectPlayer2D(const Entity& e)
{
    const auto* follow = e.getComponent<Camera2DComponent>();
    ASSERT_NE(follow, nullptr);
    EXPECT_FLOAT_EQ(follow->orthoHalfHeight, 6.0f);
    EXPECT_FLOAT_EQ(follow->cameraZDistance, -20.0f);
    EXPECT_EQ(follow->followOffset, glm::vec2(1.0f, 2.0f));
    EXPECT_EQ(follow->deadzoneHalfSize, glm::vec2(0.5f, 0.6f));
    EXPECT_FLOAT_EQ(follow->smoothTimeSec, 0.35f);
    EXPECT_FLOAT_EQ(follow->maxSpeed, 12.0f);
    EXPECT_TRUE(follow->clampToBounds);
    EXPECT_EQ(follow->worldBounds, glm::vec4(-1.0f, -2.0f, 3.0f, 4.0f));
    EXPECT_TRUE(follow->keepViewInBoundsX);

    const auto* controller = e.getComponent<CharacterController2DComponent>();
    ASSERT_NE(controller, nullptr);
    EXPECT_FLOAT_EQ(controller->maxSpeed, 1.0f);
    EXPECT_FLOAT_EQ(controller->acceleration, 2.0f);
    EXPECT_FLOAT_EQ(controller->airAcceleration, 3.0f);
    EXPECT_FLOAT_EQ(controller->groundFriction, 4.0f);
    EXPECT_FLOAT_EQ(controller->jumpVelocity, 5.0f);
    EXPECT_FLOAT_EQ(controller->variableJumpCut, 0.6f);
    EXPECT_FLOAT_EQ(controller->coyoteTimeSec, 0.7f);
    EXPECT_FLOAT_EQ(controller->jumpBufferSec, 0.8f);
    EXPECT_FLOAT_EQ(controller->wallSlideMaxSpeed, 0.9f);
    const auto* ship = e.getComponent<ShmupController2DComponent>();
    ASSERT_NE(ship, nullptr);
    EXPECT_FLOAT_EQ(ship->moveSpeed, 3.0f);
    EXPECT_EQ(ship->areaMin, glm::vec2(-1.0f, -2.0f));
    EXPECT_EQ(ship->areaMax, glm::vec2(4.0f, 5.0f));
    EXPECT_TRUE(ship->useViewWidth);
    EXPECT_FLOAT_EQ(ship->viewSideMargin, 0.25f);
}

void expectFilled(const Entity& e, const std::string& atlasPath)
{
    expectCameraAndPlate(e);
    expectSprite(e, atlasPath);
    expectTilemap(e);
    expectPhysics2D(e);
    expectPlayer2D(e);
}

std::string atlasFile()
{
    return Testing::writeAtlasJsonScratch("scene_component_serializers", "atlas.json", kAtlas);
}

} // namespace

TEST(SceneComponentSerializers, SavingAndReopeningKeepsEveryField)
{
    const std::string atlas = atlasFile();
    ResourceManager resources;
    Scene scene("Save");
    const Entity* saved = fill(scene, atlas);
    // Through text, as a scene file is.
    const auto json = nlohmann::json::parse(
        EntitySerializer::serializeEntity(*saved, resources).dump());

    Scene reopened("Open");
    const Entity* loaded = EntitySerializer::deserializeEntity(json, reopened, resources);
    ASSERT_NE(loaded, nullptr);
    expectFilled(*loaded, atlas);
}

TEST(SceneComponentSerializers, PlayThenStopKeepsEveryField)
{
    const std::string atlas = atlasFile();
    ResourceManager resources;
    Scene scene("Play");
    const std::uint32_t id = fill(scene, atlas)->getId();
    scene.rebuildEntityIndex();

    PlaySnapshot snapshot;
    ASSERT_TRUE(snapshot.capture(scene, resources));
    scene.findEntityById(id)->getComponent<SpriteComponent>()->frameName = "changed";
    ASSERT_TRUE(snapshot.restore(scene, resources));

    const Entity* restored = scene.findEntityById(id);
    ASSERT_NE(restored, nullptr);
    expectFilled(*restored, atlas);
}

TEST(SceneComponentSerializers, WhereACharacterGoesIsKept_1843)
{
    ResourceManager resources;
    Scene scene("Save");
    Entity* figure = scene.createEntity("Figure");
    auto* agent = figure->addComponent<NavAgentComponent>();
    agent->radius = 0.3f;
    agent->height = 1.5f;
    agent->maxSpeed = 1.2f;
    agent->maxAcceleration = 6.0f;
    agent->restSeconds = 4.0f;
    agent->rounds = {{1.0f, 0.5f, -2.0f}, {3.0f, 0.0f, 4.0f}};
    agent->walkTo({9.0f, 0.0f, 9.0f});
    agent->state = NavWalkState::WALKING;
    const auto saved = nlohmann::json::parse(
        EntitySerializer::serializeEntity(*figure, resources).dump());

    Scene reopened("Open");
    const JsonField::Scope scope("the reopened scene");
    const Entity* loaded = EntitySerializer::deserializeEntity(saved, reopened, resources);
    ASSERT_NE(loaded, nullptr);
    const auto* kept = loaded->getComponent<NavAgentComponent>();
    ASSERT_NE(kept, nullptr) << "it is not saved";
    EXPECT_EQ(scope.warnings(), 0);
    EXPECT_EQ(kept->radius, 0.3f);
    EXPECT_EQ(kept->height, 1.5f);
    EXPECT_EQ(kept->maxSpeed, 1.2f);
    EXPECT_EQ(kept->maxAcceleration, 6.0f);
    EXPECT_EQ(kept->restSeconds, 4.0f);
    EXPECT_EQ(kept->rounds, agent->rounds);
    // Where it was going belongs to the Play that sent it there.
    EXPECT_FALSE(kept->getGoal().has_value());
    EXPECT_EQ(kept->state, NavWalkState::STANDING);
}

TEST(SceneComponentSerializers, BadValuesOfACharactersWalkAreLimitedOrLeftOut_1843)
{
    ResourceManager resources;
    Scene scene("Save");
    Entity* figure = scene.createEntity("Figure");
    figure->addComponent<NavAgentComponent>();
    auto saved = EntitySerializer::serializeEntity(*figure, resources);
    ASSERT_TRUE(saved["components"].contains("NavAgent")) << "it is not saved";
    auto& values = saved["components"]["NavAgent"];
    values["radius"] = -1.0;
    values["height"] = "tall";
    values["maxSpeed"] = 1.0e6;
    values["maxAcceleration"] = -5.0;
    values["restSeconds"] = -2.0;
    values["rounds"] = nlohmann::json::parse(
        R"([[1, 2], [1, 2, "x"], 7, [1, 2, 3], [1e9, 0, 0], [null, 0, 0]])");

    Scene reopened("Open");
    {
        const JsonField::Scope scope("the bad scene");
        const Entity* loaded = EntitySerializer::deserializeEntity(saved, reopened, resources);
        ASSERT_NE(loaded, nullptr);
        const auto& agent = *loaded->getComponent<NavAgentComponent>();
        EXPECT_GE(scope.warnings(), 9);
        EXPECT_EQ(agent.radius, NavWalkerBody::MIN_RADIUS);
        EXPECT_EQ(agent.height, NavAgentComponent().height);
        EXPECT_EQ(agent.maxSpeed, NavWalkerBody::MAX_SPEED);
        EXPECT_EQ(agent.maxAcceleration, 0.0f);
        EXPECT_EQ(agent.restSeconds, 0.0f);
        ASSERT_EQ(agent.rounds.size(), 2u);
        EXPECT_EQ(agent.rounds[0], glm::vec3(1.0f, 2.0f, 3.0f));
        EXPECT_EQ(agent.rounds[1], glm::vec3(NavAgentComponent::MAX_COORDINATE, 0.0f, 0.0f));
    }

    values["rounds"] = nlohmann::json::array();
    for (std::size_t i = 0; i < NavAgentComponent::MAX_ROUNDS + 5; ++i)
    {
        values["rounds"].push_back({1.0, 0.0, 0.0});
    }
    const Entity* loaded = EntitySerializer::deserializeEntity(saved, reopened, resources);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->getComponent<NavAgentComponent>()->rounds.size(),
              NavAgentComponent::MAX_ROUNDS);
}

// INV-11 of 3D_E-1843: what a person went through in Play is not saved.
TEST(SceneComponentSerializers, OfAMindOnlyThePersonalityIsKept_1843)
{
    PeopleLibrary people;
    ASSERT_TRUE(people.loadFromJson(nlohmann::json::parse(R"({"deeds": [{"name": "theft"}]})")));
    ResourceManager resources;
    Scene scene("Save");
    Entity* figure = scene.createEntity("Figure");
    auto* mind = figure->addComponent<MindComponent>();
    mind->personality = "somebody nobody defined";
    mind->state.play = 4;
    mind->state.mood.excitement = 0.8f;
    mind->state.reaction.emplace();
    ASSERT_TRUE(mind->state.memory.remember(MemoryNote(), people, 0.0f, 0));

    const auto saved = EntitySerializer::serializeEntity(*figure, resources);
    EXPECT_EQ(saved["components"]["Mind"],
              nlohmann::json::object({{"personality", "somebody nobody defined"}}));

    Scene reopened("Open");
    const JsonField::Scope scope("the reopened scene");
    const Entity* loaded = EntitySerializer::deserializeEntity(saved, reopened, resources);
    ASSERT_NE(loaded, nullptr);
    const auto* kept = loaded->getComponent<MindComponent>();
    ASSERT_NE(kept, nullptr);
    EXPECT_EQ(scope.warnings(), 0);
    EXPECT_EQ(kept->personality, "somebody nobody defined");
    EXPECT_EQ(kept->state.memory.size(), 0u);
}

// 3D_E-1852: 2D scenes saved before the camera could stop at the level's ends
// and the ship could use the whole picture.
TEST(SceneComponentSerializers, AnOlder2DSceneKeepsItsCameraAndItsShip)
{
    ResourceManager resources;
    Scene scene("Older");
    const auto json = nlohmann::json::parse(
        R"({"name":"C","components":{"Camera2D":{"clampToBounds":true,
            "worldBounds":[-20,-2,20,15]},
            "ShmupController2D":{"areaMin":[-8,-7],"areaMax":[8,7]}}})");
    const Entity* loaded = EntitySerializer::deserializeEntity(json, scene, resources);
    ASSERT_NE(loaded, nullptr);
    const auto* camera = loaded->getComponent<Camera2DComponent>();
    ASSERT_NE(camera, nullptr);
    EXPECT_FALSE(camera->keepViewInBoundsX);
    const auto* ship = loaded->getComponent<ShmupController2DComponent>();
    ASSERT_NE(ship, nullptr);
    EXPECT_FALSE(ship->useViewWidth);
}

TEST(SceneComponentSerializers, AMissingAtlasKeepsItsPath)
{
    ResourceManager resources;
    Scene scene("Missing");
    const auto json = nlohmann::json::parse(
        R"({"name":"S","components":{"Sprite":{"atlas":"no/such/atlas.json"}}})");
    const Entity* loaded = EntitySerializer::deserializeEntity(json, scene, resources);
    ASSERT_NE(loaded, nullptr);
    const auto* sprite = loaded->getComponent<SpriteComponent>();
    ASSERT_NE(sprite, nullptr);
    ASSERT_NE(sprite->atlas, nullptr);
    EXPECT_EQ(sprite->atlas->frameCount(), 0u);
    const auto again = EntitySerializer::serializeEntity(*loaded, resources);
    EXPECT_EQ(again["components"]["Sprite"]["atlas"], "no/such/atlas.json");
}

TEST(SceneComponentSerializers, ATilemapIsNoLargerThanItsCells)
{
    ResourceManager resources;
    Scene scene("Huge");
    const auto json = nlohmann::json::parse(
        R"({"name":"T","components":{"Tilemap":{"layers":[
            {"width":2,"height":32767,"cells":[1,2,3,4,5]}]}}})");
    const Entity* loaded = EntitySerializer::deserializeEntity(json, scene, resources);
    ASSERT_NE(loaded, nullptr);
    const auto* map = loaded->getComponent<TilemapComponent>();
    ASSERT_NE(map, nullptr);
    ASSERT_EQ(map->layers.size(), 1u);
    EXPECT_EQ(map->layers[0].height, 2);
    EXPECT_EQ(map->layers[0].tiles, (std::vector<TileId>{1, 2, 3, 4}));
}
