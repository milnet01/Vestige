// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file game_templates_2d.cpp
/// @brief Side-Scroller + Shmup starter scenes (Phase 9F-5).
#include "scene/game_templates_2d.h"

#include "scene/camera_2d_component.h"
#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/shmup_controller_2d_component.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"

#include <algorithm>
#include <random>

namespace Vestige
{

namespace
{

/// @brief A box that never moves and is not drawn.
Entity* addSolid(Entity& parent, const std::string& name,
                 const glm::vec2& centre, const glm::vec2& halfExtents)
{
    auto child = std::make_unique<Entity>(name);
    child->transform.position = glm::vec3(centre, 0.0f);
    auto* rb = child->addComponent<RigidBody2DComponent>();
    rb->type = BodyType2D::Static;
    auto* cc = child->addComponent<Collider2DComponent>();
    cc->shape = ColliderShape2D::Box;
    cc->halfExtents = halfExtents;
    return parent.addChild(std::move(child));
}

Entity* addPlatform(Entity& parent, const std::string& name,
                    const glm::vec2& centre, const glm::vec2& halfExtents,
                    const GameTemplate2DConfig& config)
{
    Entity* platform = addSolid(parent, name, centre, halfExtents);
    if (config.atlas)
    {
        auto* sprite = platform->addComponent<SpriteComponent>();
        sprite->atlas = config.atlas;
        sprite->frameName = config.platformFrameName;
        sprite->pixelsPerUnit = config.pixelsPerUnit;
        sprite->sortingLayer = 0;
        sprite->orderInLayer = 0;
    }
    return platform;
}

/// @brief Lays one row of floor tiles over a floor of @p halfExtents.
void addGroundTiles(Entity& ground, const glm::vec2& halfExtents,
                    const GameTemplate2DConfig& config)
{
    auto tiles = std::make_unique<Entity>("GroundTiles");
    // A tilemap starts at its entity, so that goes to the floor's lower left.
    tiles->transform.position = glm::vec3(-halfExtents, 0.0f);
    auto* tm = tiles->addComponent<TilemapComponent>();
    tm->atlas = config.atlas;
    tm->tileWorldSize = 2.0f * halfExtents.y;
    tm->pixelsPerUnit = config.pixelsPerUnit;
    tm->tileDefs = {{}, {config.groundFrameName, false, 0}};
    const int columns = static_cast<int>(2.0f * halfExtents.x / tm->tileWorldSize);
    TilemapLayer& floor = tm->layers[tm->addLayer("ground", columns, 1)];
    std::fill(floor.tiles.begin(), floor.tiles.end(), TileId{1});
    ground.addChild(std::move(tiles));
}

/// @brief Puts a star in about one cell in ten, the same ones each time.
/// Tile 1 is the small star and tile 2, one star in four, the large one.
void scatterStars(TilemapLayer& layer)
{
    std::minstd_rand random(7);
    for (TileId& tile : layer.tiles)
    {
        if (random() % 10 == 0)
        {
            tile = random() % 4 == 0 ? TileId{2} : TileId{1};
        }
    }
}

} // namespace

Entity* createSideScrollerTemplate(Scene& scene, const GameTemplate2DConfig& config)
{
    // Root anchor so the template lives as a single subtree — easier to
    // delete or duplicate later.
    auto* root = scene.createEntity("SideScrollerWorld");
    if (!root)
    {
        return nullptr;
    }

    // --- Player ---
    auto playerOwned = std::make_unique<Entity>("Player");
    playerOwned->transform.position = glm::vec3(0.0f, 3.0f, 0.0f);
    {
        auto* rb = playerOwned->addComponent<RigidBody2DComponent>();
        rb->type = BodyType2D::Dynamic;
        rb->mass = 1.0f;
        rb->fixedRotation = true;
        rb->linearDamping = 0.0f;
        rb->gravityScale = 2.0f;  // a quicker fall than the world's

        auto* cc = playerOwned->addComponent<Collider2DComponent>();
        cc->shape = ColliderShape2D::Capsule;
        cc->radius = 0.4f;
        cc->height = 1.8f;

        // 12 m/s times the square root of the gravity scale: about 1.7 s in
        // the air, and 7.3 m high.
        auto* controller = playerOwned->addComponent<CharacterController2DComponent>();
        controller->jumpVelocity = 16.97f;

        if (config.atlas)
        {
            auto* sprite = playerOwned->addComponent<SpriteComponent>();
            sprite->atlas = config.atlas;
            sprite->frameName = config.playerFrameName;
            sprite->pixelsPerUnit = config.pixelsPerUnit;
            sprite->sortingLayer = 10;
            sprite->orderInLayer = 0;
        }
    }
    Entity* player = root->addChild(std::move(playerOwned));

    // --- Ground: wide static box (frictional floor) ---
    constexpr float GROUND_HALF_WIDTH = 20.0f;
    {
        auto ground = std::make_unique<Entity>("Ground");
        ground->transform.position = glm::vec3(0.0f, -0.5f, 0.0f);
        auto* rb = ground->addComponent<RigidBody2DComponent>();
        rb->type = BodyType2D::Static;
        auto* cc = ground->addComponent<Collider2DComponent>();
        cc->shape = ColliderShape2D::Box;
        cc->halfExtents = glm::vec2(GROUND_HALF_WIDTH, 0.5f);
        cc->zThickness = 0.2f;
        if (config.atlas)
        {
            addGroundTiles(*ground, cc->halfExtents, config);
        }
        root->addChild(std::move(ground));
    }

    // --- End walls: past them the player would fall for ever. Taller than a full jump from the highest platform.
    constexpr float WALL_HALF_WIDTH = 0.5f;
    constexpr float WALL_HALF_HEIGHT = 10.0f;
    constexpr float WALL_X = GROUND_HALF_WIDTH + WALL_HALF_WIDTH;
    addSolid(*root, "Wall_Left", {-WALL_X, WALL_HALF_HEIGHT}, {WALL_HALF_WIDTH, WALL_HALF_HEIGHT});
    addSolid(*root, "Wall_Right", {WALL_X, WALL_HALF_HEIGHT}, {WALL_HALF_WIDTH, WALL_HALF_HEIGHT});

    // --- Two starter platforms a designer can move / duplicate ---
    addPlatform(*root, "Platform_A", glm::vec2(5.0f, 1.5f), glm::vec2(1.5f, 0.25f), config);
    addPlatform(*root, "Platform_B", glm::vec2(10.0f, 3.0f), glm::vec2(1.5f, 0.25f), config);

    // --- Camera2D — follows Player ---
    {
        auto cam = std::make_unique<Entity>("Camera");
        cam->transform.position = glm::vec3(0.0f, 2.0f, -10.0f);
        auto* c2d = cam->addComponent<Camera2DComponent>();
        c2d->orthoHalfHeight = 5.0f;
        c2d->followOffset = glm::vec2(0.0f, 2.0f);
        c2d->deadzoneHalfSize = glm::vec2(1.5f, 0.5f);
        c2d->smoothTimeSec = 0.2f;
        c2d->clampToBounds = true;
        c2d->worldBounds = glm::vec4(-GROUND_HALF_WIDTH, -2.0f, GROUND_HALF_WIDTH, 15.0f);
        c2d->keepViewInBoundsX = true;  // or the emptiness past the end walls shows
        root->addChild(std::move(cam));
    }

    // Player pointer used by callers wanting to name the target entity.
    (void)player;
    // Children were added with Entity::addChild, which the scene does not
    // see; index the whole subtree so findEntityById reaches them.
    scene.registerEntityRecursive(root);
    return root;
}

Entity* createShmupTemplate(Scene& scene, const GameTemplate2DConfig& config)
{
    auto* root = scene.createEntity("ShmupWorld");
    if (!root)
    {
        return nullptr;
    }

    // --- Player (kinematic: its controller sets the velocity) ---
    {
        auto owned = std::make_unique<Entity>("Player");
        owned->transform.position = glm::vec3(0.0f, -5.0f, 0.0f);

        auto* rb = owned->addComponent<RigidBody2DComponent>();
        rb->type = BodyType2D::Kinematic;
        rb->gravityScale = 0.0f;

        auto* cc = owned->addComponent<Collider2DComponent>();
        cc->shape = ColliderShape2D::Box;
        cc->halfExtents = glm::vec2(0.4f, 0.4f);

        owned->addComponent<ShmupController2DComponent>()->useViewWidth = true;

        if (config.atlas)
        {
            auto* sprite = owned->addComponent<SpriteComponent>();
            sprite->atlas = config.atlas;
            sprite->frameName = config.playerFrameName;
            sprite->pixelsPerUnit = config.pixelsPerUnit;
            sprite->sortingLayer = 10;
        }
        root->addChild(std::move(owned));
    }

    // The view is 16 units high and as wide as the window makes it, and the ship
    // flies to its sides. This covers three 16:9 screens side by side (85 units),
    // with the spare rows that scrolling needs.
    constexpr int COLUMNS = 96;
    constexpr int ROWS = 20;

    // --- The sky, which stands still behind the stars ---
    {
        auto owned = std::make_unique<Entity>("Space");
        owned->transform.position = glm::vec3(-0.5f * COLUMNS, -0.5f * COLUMNS, 0.0f);
        auto* tm = owned->addComponent<TilemapComponent>();
        tm->atlas = config.atlas;
        tm->tileWorldSize = static_cast<float>(COLUMNS);
        tm->pixelsPerUnit = config.pixelsPerUnit;
        tm->sortingLayer = -101;
        tm->tileDefs = {{}, {config.spaceFrameName, false, 0}};
        tm->layers[tm->addLayer("space", 1, 1)].set(0, 0, 1);
        root->addChild(std::move(owned));
    }

    // --- Scrolling backdrop ---
    {
        auto owned = std::make_unique<Entity>("ScrollingBackdrop");
        auto* tm = owned->addComponent<TilemapComponent>();
        tm->atlas = config.atlas;
        tm->tileWorldSize = 1.0f;
        tm->pixelsPerUnit = config.pixelsPerUnit;
        tm->sortingLayer = -100;  // behind everything
        tm->tileDefs = {{}, {config.smallStarFrameName, false, 0},
                        {config.largeStarFrameName, false, 0}};
        tm->scrollSpeed = glm::vec2(0.0f, -2.0f);  // the ship seems to fly up
        owned->transform.position = glm::vec3(-0.5f * COLUMNS, -0.5f * ROWS, 0.0f);
        scatterStars(tm->layers[tm->addLayer("stars", COLUMNS, ROWS)]);
        root->addChild(std::move(owned));
    }

    // --- Camera2D — fixed, world-bounded ---
    {
        auto cam = std::make_unique<Entity>("Camera");
        cam->transform.position = glm::vec3(0.0f, 0.0f, -10.0f);
        auto* c2d = cam->addComponent<Camera2DComponent>();
        c2d->orthoHalfHeight = 8.0f;
        c2d->smoothTimeSec = 0.0f;      // locked — shmup camera doesn't follow
        c2d->clampToBounds = true;
        c2d->worldBounds = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);  // pinned to (0,0)
        root->addChild(std::move(cam));
    }

    // Children were added with Entity::addChild, which the scene does not
    // see; index the whole subtree so findEntityById reaches them.
    scene.registerEntityRecursive(root);
    return root;
}

} // namespace Vestige
