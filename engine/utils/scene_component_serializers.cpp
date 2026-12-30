// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_component_serializers.cpp
/// @brief JSON read/write for Camera, PressurePlate and the 2D components.
#include "utils/scene_component_serializers.h"

#include "animation/sprite_animation.h"
#include "core/logger.h"
#include "renderer/sprite_atlas.h"
#include "resource/resource_manager.h"
#include "scene/camera_2d_component.h"
#include "scene/camera_component.h"
#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/component_limits.h"
#include "scene/entity.h"
#include "scene/pressure_plate_component.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/shmup_controller_2d_component.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "utils/component_serializer_registry.h"
#include "utils/json_field.h"
#include "utils/json_number.h"
#include "utils/path_sandbox.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace Vestige
{

namespace
{

using json = nlohmann::json;

// A scene file can hold any number; keep each read to what the engine can use.
constexpr float kMaxExtent = ComponentLimits::MAX_EXTENT;
constexpr float kMaxSeconds = ComponentLimits::MAX_SECONDS;
constexpr float kMinSize = ComponentLimits::MIN_SIZE;

template <typename Vec>
json vecJson(const Vec& v)
{
    json out = json::array();
    for (int i = 0; i < Vec::length(); ++i)
    {
        out.push_back(v[i]);
    }
    return out;
}

/// @brief Reads the finite numbers @a v, found at @a key, each kept from @a low to
///        kMaxExtent. Warns when it changes one, and when @a v is anything else,
///        which leaves @a out unchanged.
template <typename Vec>
void readNumbers(const json& v, const char* key, Vec& out, float low = -kMaxExtent)
{
    if (!v.is_array() || v.size() != static_cast<size_t>(Vec::length()))
    {
        JsonField::warnUnusable(key);
        return;
    }
    Vec numbers;
    bool limited = false;
    for (int i = 0; i < Vec::length(); ++i)
    {
        float number = 0.0f;
        if (!JsonNumber::toFloat(v[static_cast<size_t>(i)], number))
        {
            JsonField::warnUnusable(key);
            return;
        }
        limited = limited || number < low || number > kMaxExtent;
        numbers[i] = std::clamp(number, low, kMaxExtent);
    }
    if (limited)
    {
        JsonField::warnLimited(key);
    }
    out = numbers;
}

template <typename Vec>
Vec readVec(const json& j, const char* key, const Vec& fallback, float low = -kMaxExtent)
{
    Vec out = fallback;
    if (const auto it = j.find(key); it != j.end())
    {
        readNumbers(*it, key, out, low);
    }
    return out;
}

/// @brief An enum stored as its number; @a fallback when it names no value.
template <typename E>
E readEnum(const json& j, const char* key, E fallback, E last)
{
    return JsonField::readEnumOr(j, key, fallback, static_cast<int>(last));
}

// --- Sprite atlas ---
json writeAtlas(const std::shared_ptr<SpriteAtlas>& atlas, const Entity& owner)
{
    if (!atlas)
    {
        return "";
    }
    if (atlas->sourcePath().empty())
    {
        Logger::warning("scene: the sprite atlas of '" + owner.getName()
                        + "' was not loaded from a file, so it cannot be saved");
    }
    return atlas->sourcePath();
}

/// @brief The atlas the file names. One that cannot be read comes back empty
///        but keeps its path, so saving again does not lose the reference.
std::shared_ptr<SpriteAtlas> readAtlas(const json& j, const Entity& owner,
                                       ResourceManager& resources)
{
    const std::string path = JsonField::readOr(j, "atlas", std::string());
    if (path.empty())
    {
        return nullptr;
    }
    if (auto inUse = SpriteAtlas::findInUse(path))
    {
        return inUse;
    }
    std::shared_ptr<SpriteAtlas> atlas;
    if (PathSandbox::isSafeRelativeAsset(path))
    {
        atlas = resources.getSpriteAtlas(path);
    }
    if (!atlas)
    {
        Logger::warning("Entity '" + owner.getName() + "': sprite atlas '"
                        + Logger::fileNameForLog(path)
                        + "' could not be loaded; it is kept for when the file is back");
        atlas = SpriteAtlas::makeMissing(path);
    }
    return atlas;
}

// --- Camera ---
json writeCamera(const CameraComponent& c)
{
    return {
        {"fov", c.fov},
        {"nearPlane", c.nearPlane},
        {"farPlane", c.farPlane},
        {"orthoSize", c.orthoSize},
        {"projection", static_cast<int>(c.projectionType)}
    };
}

void readCamera(const json& j, Entity& e)
{
    auto* c = e.addComponent<CameraComponent>();
    c->fov = JsonField::readInRange(j, "fov", c->fov,
                                    ComponentLimits::MIN_FOV, ComponentLimits::MAX_FOV);
    c->nearPlane = JsonField::readInRange(j, "nearPlane", c->nearPlane, kMinSize, kMaxExtent);
    c->farPlane = JsonField::readInRange(j, "farPlane", c->farPlane,
                                         c->nearPlane + kMinSize, ComponentLimits::MAX_FAR_PLANE);
    c->orthoSize = JsonField::readInRange(j, "orthoSize", c->orthoSize, kMinSize, kMaxExtent);
    c->projectionType = readEnum(j, "projection", c->projectionType, ProjectionType::ORTHOGRAPHIC);
}

// --- PressurePlate ---
json writePressurePlate(const PressurePlateComponent& c)
{
    return {
        {"detectionRadius", c.detectionRadius},
        {"detectionHeight", c.detectionHeight},
        {"queryInterval", c.queryInterval},
        {"inverted", c.inverted}
    };
}

void readPressurePlate(const json& j, Entity& e)
{
    auto* c = e.addComponent<PressurePlateComponent>();
    c->detectionRadius = JsonField::readInRange(j, "detectionRadius", c->detectionRadius,
                                                kMinSize, kMaxExtent);
    c->detectionHeight = JsonField::readInRange(j, "detectionHeight", c->detectionHeight,
                                                -kMaxExtent, kMaxExtent);
    c->queryInterval = JsonField::readInRange(j, "queryInterval", c->queryInterval,
                                              0.0f, kMaxSeconds);
    c->inverted = JsonField::readOr(j, "inverted", c->inverted);
}

// --- Sprite ---
json writeSpriteAnimation(const SpriteAnimation& animation)
{
    json clips = json::array();
    for (const std::string& name : animation.clipNames())
    {
        const SpriteAnimationClip* clip = animation.findClip(name);
        if (clip == nullptr)
        {
            continue;
        }
        json frames = json::array();
        for (const SpriteAnimationFrame& frame : clip->frames)
        {
            frames.push_back({{"name", frame.name}, {"ms", frame.durationMs}});
        }
        clips.push_back({
            {"name", clip->name},
            {"direction", static_cast<int>(clip->direction)},
            {"loop", clip->loop},
            {"frames", std::move(frames)}
        });
    }
    return {
        {"clips", std::move(clips)},
        {"current", animation.currentClipName()},
        {"playing", animation.isPlaying()}
    };
}

std::shared_ptr<SpriteAnimation> readSpriteAnimation(const json& j)
{
    auto animation = std::make_shared<SpriteAnimation>();
    for (const json& entry : JsonField::arrayAt(j, "clips"))
    {
        if (!entry.is_object())
        {
            JsonField::warn("a \"clips\" entry is no object; it is left out");
            continue;
        }
        SpriteAnimationClip clip;
        clip.name = JsonField::readOr(entry, "name", std::string());
        clip.direction = readEnum(entry, "direction", clip.direction,
                                  SpriteAnimationDirection::PingPong);
        clip.loop = JsonField::readOr(entry, "loop", clip.loop);
        for (const json& frameJson : JsonField::arrayAt(entry, "frames"))
        {
            SpriteAnimationFrame frame;
            if (frameJson.is_object())
            {
                frame.name = JsonField::readOr(frameJson, "name", std::string());
                frame.durationMs = JsonField::readInRange(frameJson, "ms", frame.durationMs,
                                                          1.0f, kMaxSeconds * 1000.0f);
            }
            else
            {
                JsonField::warn("a \"frames\" entry is no object; it is an empty frame");
            }
            clip.frames.push_back(std::move(frame));
        }
        animation->addClip(std::move(clip));
    }
    const std::string current = JsonField::readOr(j, "current", std::string());
    if (animation->findClip(current) != nullptr)
    {
        animation->play(current);
        if (!JsonField::readOr(j, "playing", true))
        {
            animation->stop();
        }
    }
    else if (!current.empty())
    {
        JsonField::warn("\"current\" names no clip there is: '" + current + "'");
    }
    return animation;
}

json writeSprite(const SpriteComponent& c)
{
    json out = {
        {"atlas", writeAtlas(c.atlas, *c.getOwner())},
        {"frame", c.frameName},
        {"tint", vecJson(c.tint)},
        {"pivot", vecJson(c.pivot)},
        {"flipX", c.flipX},
        {"flipY", c.flipY},
        {"pixelsPerUnit", c.pixelsPerUnit},
        {"sortingLayer", c.sortingLayer},
        {"orderInLayer", c.orderInLayer},
        {"sortByY", c.sortByY},
        {"transparent", c.isTransparent}
    };
    if (c.animation)
    {
        out["animation"] = writeSpriteAnimation(*c.animation);
    }
    return out;
}

void readSprite(const json& j, Entity& e, ResourceManager& resources)
{
    auto* c = e.addComponent<SpriteComponent>();
    c->atlas = readAtlas(j, e, resources);
    c->frameName = JsonField::readOr(j, "frame", c->frameName);
    c->tint = readVec(j, "tint", c->tint);
    c->pivot = readVec(j, "pivot", c->pivot);
    c->flipX = JsonField::readOr(j, "flipX", c->flipX);
    c->flipY = JsonField::readOr(j, "flipY", c->flipY);
    c->pixelsPerUnit = JsonField::readInRange(j, "pixelsPerUnit", c->pixelsPerUnit,
                                              kMinSize, kMaxExtent);
    c->sortingLayer = JsonField::readOr(j, "sortingLayer", c->sortingLayer);
    c->orderInLayer = JsonField::readOr(j, "orderInLayer", c->orderInLayer);
    c->sortByY = JsonField::readOr(j, "sortByY", c->sortByY);
    c->isTransparent = JsonField::readOr(j, "transparent", c->isTransparent);
    const auto animation = j.find("animation");
    if (animation != j.end() && animation->is_object())
    {
        c->animation = readSpriteAnimation(*animation);
    }
    else if (animation != j.end())
    {
        JsonField::warnUnusable("animation");
    }
}

// --- Tilemap ---
json writeTilemap(const TilemapComponent& c)
{
    json tiles = json::array();
    for (const TilemapTileDefinition& def : c.tileDefs)
    {
        tiles.push_back({
            {"frame", def.atlasFrameName},
            {"animated", def.isAnimated},
            {"animation", def.animationIndex}
        });
    }
    json animations = json::array();
    for (const TilemapAnimatedTile& animation : c.animations)
    {
        animations.push_back({
            {"firstTile", animation.firstTileId},
            {"frames", animation.frames},
            {"framePeriod", animation.framePeriodSec},
            {"pingPong", animation.pingPong}
        });
    }
    json layers = json::array();
    for (const TilemapLayer& layer : c.layers)
    {
        layers.push_back({
            {"name", layer.name},
            {"width", layer.width},
            {"height", layer.height},
            {"zOrder", layer.zOrder},
            {"cells", layer.tiles}
        });
    }
    return {
        {"atlas", writeAtlas(c.atlas, *c.getOwner())},
        {"tiles", std::move(tiles)},
        {"animations", std::move(animations)},
        {"tileWorldSize", c.tileWorldSize},
        {"pixelsPerUnit", c.pixelsPerUnit},
        {"layers", std::move(layers)},
        {"scrollSpeed", vecJson(c.scrollSpeed)},
        {"sortingLayer", c.sortingLayer},
        {"orderInLayer", c.orderInLayer}
    };
}

TilemapLayer readTilemapLayer(const json& j)
{
    TilemapLayer layer;
    layer.name = JsonField::readOr(j, "name", layer.name);
    layer.zOrder = JsonField::readOr(j, "zOrder", layer.zOrder);

    // The grid is never larger than the cells the file really holds, so a
    // false width or height cannot ask for the memory.
    const json& cells = JsonField::arrayAt(j, "cells");
    const int width = JsonField::readInRange(j, "width", 0, 0, 0x7FFF);
    const int height = JsonField::readInRange(j, "height", 0, 0, 0x7FFF);
    const size_t rowsHeld = width > 0 ? cells.size() / static_cast<size_t>(width) : 0;
    const int rows = static_cast<int>(std::min(rowsHeld, static_cast<size_t>(height)));
    if (static_cast<size_t>(width) * static_cast<size_t>(height) != cells.size())
    {
        JsonField::warn("tilemap layer '" + layer.name
                        + "' does not hold the number of cells its size needs; "
                        + std::to_string(rows) + " rows are read");
    }
    layer.resize(width, rows);
    size_t unusable = 0;
    for (size_t i = 0; i < layer.tiles.size(); ++i)
    {
        TileId id = kEmptyTile;
        if (JsonNumber::toInt(cells[i], id))
        {
            layer.tiles[i] = id;
        }
        else
        {
            ++unusable;
        }
    }
    if (unusable > 0)
    {
        JsonField::warn("tilemap layer '" + layer.name + "' has " + std::to_string(unusable)
                        + " cells that are no tile number; they are left empty");
    }
    return layer;
}

void readTilemap(const json& j, Entity& e, ResourceManager& resources)
{
    auto* c = e.addComponent<TilemapComponent>();
    c->atlas = readAtlas(j, e, resources);
    // Tiles are numbered by their place, so an entry of the wrong type still
    // takes one.
    for (const json& tile : JsonField::arrayAt(j, "tiles"))
    {
        TilemapTileDefinition def;
        if (tile.is_object())
        {
            def.atlasFrameName = JsonField::readOr(tile, "frame", std::string());
            def.isAnimated = JsonField::readOr(tile, "animated", def.isAnimated);
            def.animationIndex = JsonField::readOr(tile, "animation", def.animationIndex);
        }
        else
        {
            JsonField::warn("a \"tiles\" entry is no object; it is an empty tile");
        }
        c->tileDefs.push_back(std::move(def));
    }
    for (const json& entry : JsonField::arrayAt(j, "animations"))
    {
        TilemapAnimatedTile animation;
        if (entry.is_object())
        {
            animation.firstTileId = JsonField::readOr(entry, "firstTile", animation.firstTileId);
            for (const json& frame : JsonField::arrayAt(entry, "frames"))
            {
                if (!frame.is_string())
                {
                    JsonField::warnUnusable("frames");
                }
                animation.frames.push_back(frame.is_string() ? frame.get<std::string>()
                                                             : std::string());
            }
            animation.framePeriodSec = JsonField::readInRange(entry, "framePeriod",
                                                              animation.framePeriodSec,
                                                              kMinSize, kMaxSeconds);
            animation.pingPong = JsonField::readOr(entry, "pingPong", animation.pingPong);
        }
        else
        {
            JsonField::warn("an \"animations\" entry is no object; it is an empty animation");
        }
        c->animations.push_back(std::move(animation));
    }
    c->tileWorldSize = JsonField::readInRange(j, "tileWorldSize", c->tileWorldSize,
                                              kMinSize, kMaxExtent);
    c->pixelsPerUnit = JsonField::readInRange(j, "pixelsPerUnit", c->pixelsPerUnit,
                                              kMinSize, kMaxExtent);
    for (const json& layer : JsonField::arrayAt(j, "layers"))
    {
        if (layer.is_object())
        {
            c->layers.push_back(readTilemapLayer(layer));
        }
        else
        {
            JsonField::warn("a \"layers\" entry is no object; it is left out");
        }
    }
    c->sortingLayer = JsonField::readOr(j, "sortingLayer", c->sortingLayer);
    c->orderInLayer = JsonField::readOr(j, "orderInLayer", c->orderInLayer);
    c->scrollSpeed = readVec(j, "scrollSpeed", c->scrollSpeed);
}

// --- RigidBody2D ---
json writeRigidBody2D(const RigidBody2DComponent& c)
{
    return {
        {"type", static_cast<int>(c.type)},
        {"mass", c.mass},
        {"friction", c.friction},
        {"restitution", c.restitution},
        {"linearDamping", c.linearDamping},
        {"angularDamping", c.angularDamping},
        {"gravityScale", c.gravityScale},
        {"fixedRotation", c.fixedRotation},
        {"categoryBits", c.categoryBits},
        {"maskBits", c.maskBits}
    };
}

void readRigidBody2D(const json& j, Entity& e)
{
    auto* c = e.addComponent<RigidBody2DComponent>();
    c->type = readEnum(j, "type", c->type, BodyType2D::Dynamic);
    c->mass = JsonField::readInRange(j, "mass", c->mass, kMinSize, kMaxExtent);
    c->friction = JsonField::readInRange(j, "friction", c->friction, 0.0f, 10.0f);
    c->restitution = JsonField::readInRange(j, "restitution", c->restitution, 0.0f, 1.0f);
    c->linearDamping = JsonField::readInRange(j, "linearDamping", c->linearDamping, 0.0f, 1000.0f);
    c->angularDamping = JsonField::readInRange(j, "angularDamping", c->angularDamping,
                                               0.0f, 1000.0f);
    c->gravityScale = JsonField::readInRange(j, "gravityScale", c->gravityScale, -1000.0f, 1000.0f);
    c->fixedRotation = JsonField::readOr(j, "fixedRotation", c->fixedRotation);
    c->categoryBits = JsonField::readOr(j, "categoryBits", c->categoryBits);
    c->maskBits = JsonField::readOr(j, "maskBits", c->maskBits);
}

// --- Collider2D ---
json writeCollider2D(const Collider2DComponent& c)
{
    json vertices = json::array();
    for (const glm::vec2& vertex : c.vertices)
    {
        vertices.push_back(vecJson(vertex));
    }
    return {
        {"shape", static_cast<int>(c.shape)},
        {"halfExtents", vecJson(c.halfExtents)},
        {"radius", c.radius},
        {"height", c.height},
        {"vertices", std::move(vertices)},
        {"sensor", c.isSensor},
        {"zThickness", c.zThickness},
        {"zOffset", c.zOffset}
    };
}

void readCollider2D(const json& j, Entity& e)
{
    auto* c = e.addComponent<Collider2DComponent>();
    c->shape = readEnum(j, "shape", c->shape, ColliderShape2D::EdgeChain);
    c->halfExtents = readVec(j, "halfExtents", c->halfExtents, kMinSize);
    c->radius = JsonField::readInRange(j, "radius", c->radius, kMinSize, kMaxExtent);
    c->height = JsonField::readInRange(j, "height", c->height, kMinSize, kMaxExtent);
    for (const json& vertex : JsonField::arrayAt(j, "vertices"))
    {
        glm::vec2 point(0.0f);
        readNumbers(vertex, "vertices", point);
        c->vertices.push_back(point);
    }
    c->isSensor = JsonField::readOr(j, "sensor", c->isSensor);
    c->zThickness = JsonField::readInRange(j, "zThickness", c->zThickness, kMinSize, kMaxExtent);
    c->zOffset = JsonField::readInRange(j, "zOffset", c->zOffset, -kMaxExtent, kMaxExtent);
}

// --- Camera2D ---
json writeCamera2D(const Camera2DComponent& c)
{
    return {
        {"orthoHalfHeight", c.orthoHalfHeight},
        {"zDistance", c.cameraZDistance},
        {"followOffset", vecJson(c.followOffset)},
        {"deadzoneHalfSize", vecJson(c.deadzoneHalfSize)},
        {"smoothTime", c.smoothTimeSec},
        {"maxSpeed", c.maxSpeed},
        {"clampToBounds", c.clampToBounds},
        {"worldBounds", vecJson(c.worldBounds)},
        {"keepViewInBoundsX", c.keepViewInBoundsX}
    };
}

void readCamera2D(const json& j, Entity& e)
{
    auto* c = e.addComponent<Camera2DComponent>();
    c->orthoHalfHeight = JsonField::readInRange(j, "orthoHalfHeight", c->orthoHalfHeight,
                                                kMinSize, kMaxExtent);
    c->cameraZDistance = JsonField::readInRange(j, "zDistance", c->cameraZDistance,
                                                -kMaxExtent, kMaxExtent);
    c->followOffset = readVec(j, "followOffset", c->followOffset);
    c->deadzoneHalfSize = readVec(j, "deadzoneHalfSize", c->deadzoneHalfSize, 0.0f);
    c->smoothTimeSec = JsonField::readInRange(j, "smoothTime", c->smoothTimeSec, 0.0f, kMaxSeconds);
    c->maxSpeed = JsonField::readInRange(j, "maxSpeed", c->maxSpeed, 0.0f, kMaxExtent);
    c->clampToBounds = JsonField::readOr(j, "clampToBounds", c->clampToBounds);
    c->keepViewInBoundsX = JsonField::readOr(j, "keepViewInBoundsX", c->keepViewInBoundsX);
    const glm::vec4 bounds = readVec(j, "worldBounds", c->worldBounds);
    // Clamping to a box whose minimum is over its maximum is undefined.
    if (bounds.x <= bounds.z && bounds.y <= bounds.w)
    {
        c->worldBounds = bounds;
    }
    else
    {
        JsonField::warnUnusable("worldBounds");
    }
}

// --- CharacterController2D ---
json writeCharacterController2D(const CharacterController2DComponent& c)
{
    return {
        {"maxSpeed", c.maxSpeed},
        {"acceleration", c.acceleration},
        {"airAcceleration", c.airAcceleration},
        {"groundFriction", c.groundFriction},
        {"jumpVelocity", c.jumpVelocity},
        {"variableJumpCut", c.variableJumpCut},
        {"coyoteTime", c.coyoteTimeSec},
        {"jumpBuffer", c.jumpBufferSec},
        {"wallSlideMaxSpeed", c.wallSlideMaxSpeed}
    };
}

void readCharacterController2D(const json& j, Entity& e)
{
    auto* c = e.addComponent<CharacterController2DComponent>();
    const auto read = [&j](const char* key, float& value, float high)
    {
        value = JsonField::readInRange(j, key, value, 0.0f, high);
    };
    read("maxSpeed", c->maxSpeed, kMaxExtent);
    read("acceleration", c->acceleration, kMaxExtent);
    read("airAcceleration", c->airAcceleration, kMaxExtent);
    read("groundFriction", c->groundFriction, kMaxExtent);
    read("jumpVelocity", c->jumpVelocity, kMaxExtent);
    read("variableJumpCut", c->variableJumpCut, 1.0f);
    read("coyoteTime", c->coyoteTimeSec, kMaxSeconds);
    read("jumpBuffer", c->jumpBufferSec, kMaxSeconds);
    read("wallSlideMaxSpeed", c->wallSlideMaxSpeed, kMaxExtent);
}

// --- ShmupController2D ---
json writeShmupController2D(const ShmupController2DComponent& c)
{
    return {
        {"moveSpeed", c.moveSpeed},
        {"areaMin", vecJson(c.areaMin)},
        {"areaMax", vecJson(c.areaMax)},
        {"useViewWidth", c.useViewWidth},
        {"viewSideMargin", c.viewSideMargin}
    };
}

void readShmupController2D(const json& j, Entity& e)
{
    auto* c = e.addComponent<ShmupController2DComponent>();
    c->moveSpeed = JsonField::readInRange(j, "moveSpeed", c->moveSpeed, 0.0f, kMaxExtent);
    c->useViewWidth = JsonField::readOr(j, "useViewWidth", c->useViewWidth);
    c->viewSideMargin = JsonField::readInRange(j, "viewSideMargin", c->viewSideMargin,
                                               0.0f, kMaxExtent);
    c->areaMin = readVec(j, "areaMin", c->areaMin);
    const glm::vec2 areaMax = readVec(j, "areaMax", c->areaMax);
    c->areaMax = glm::max(areaMax, c->areaMin);
    if (c->areaMax != areaMax)
    {
        JsonField::warn("\"areaMax\" is below \"areaMin\", which is used in its place");
    }
}

template <typename T>
void addWithResources(ComponentSerializerRegistry& registry, const char* name,
                      json (*write)(const T&), ComponentSerializerRegistry::DeserializeFn read)
{
    registry.registerEntry({
        name,
        [write](const Entity& e, const ResourceManager&) -> json
        {
            const T* c = e.getComponent<T>();
            return c ? write(*c) : json();
        },
        std::move(read),
        {},
        ComponentTypeId::get<T>()
    });
}

/// @brief As above, for a component that loads no asset.
template <typename T>
void add(ComponentSerializerRegistry& registry, const char* name,
         json (*write)(const T&), void (*read)(const json&, Entity&))
{
    addWithResources<T>(registry, name, write,
                        [read](const json& j, Entity& e, ResourceManager&) { read(j, e); });
}

} // namespace

void registerSceneComponentSerializers(ComponentSerializerRegistry& registry)
{
    add<CameraComponent>(registry, "Camera", writeCamera, readCamera);
    add<PressurePlateComponent>(registry, "PressurePlate", writePressurePlate, readPressurePlate);
    addWithResources<SpriteComponent>(registry, "Sprite", writeSprite, readSprite);
    addWithResources<TilemapComponent>(registry, "Tilemap", writeTilemap, readTilemap);
    add<RigidBody2DComponent>(registry, "RigidBody2D", writeRigidBody2D, readRigidBody2D);
    add<Collider2DComponent>(registry, "Collider2D", writeCollider2D, readCollider2D);
    add<Camera2DComponent>(registry, "Camera2D", writeCamera2D, readCamera2D);
    add<CharacterController2DComponent>(registry, "CharacterController2D",
                                        writeCharacterController2D, readCharacterController2D);
    add<ShmupController2DComponent>(registry, "ShmupController2D",
                                    writeShmupController2D, readShmupController2D);
}

} // namespace Vestige
