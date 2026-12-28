// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_serializers.cpp
/// @brief JSON read/write for the FacialAnimation and LipSync components.
#include "utils/facial_animation_serializers.h"

#include "animation/facial_animation_component.h"
#include "animation/lip_sync_component.h"
#include "scene/component_limits.h"
#include "scene/entity.h"
#include "utils/component_serializer_registry.h"
#include "utils/json_field.h"
#include "utils/path_sandbox.h"

#include <nlohmann/json.hpp>

namespace Vestige
{

namespace
{

using json = nlohmann::json;

/// @brief An enum stored as its number, one of @a count.
template <typename E>
E readEnum(const json& j, const char* key, E fallback, int count)
{
    return JsonField::readEnumOr(j, key, fallback, count - 1);
}

json writeFace(const FacialAnimationComponent& c)
{
    return {
        {"expression", static_cast<int>(c.expression)},
        {"intensity", c.intensity},
        {"transitionSeconds", c.transitionSeconds},
        {"blink", c.blink},
        {"blinkMinSeconds", c.blinkMinSeconds},
        {"blinkMaxSeconds", c.blinkMaxSeconds},
        {"eyeJitter", c.eyeJitter},
        {"gaze", static_cast<int>(c.gaze)},
        {"gazeTarget", c.gazeTarget},
        {"eyePosition", json::array({c.eyePosition.x, c.eyePosition.y, c.eyePosition.z})},
        {"headJoint", c.headJoint}
    };
}

void readFace(const json& j, Entity& e, ResourceManager&)
{
    constexpr float kMaxSeconds = 3600.0f;

    auto* c = e.addComponent<FacialAnimationComponent>();
    c->expression = readEnum(j, "expression", c->expression, static_cast<int>(Emotion::COUNT));
    c->intensity = JsonField::readInRange(j, "intensity", c->intensity, 0.0f, 1.0f);
    c->transitionSeconds = JsonField::readInRange(j, "transitionSeconds", c->transitionSeconds,
                                                  0.0f, kMaxSeconds);
    c->blink = JsonField::readOr(j, "blink", c->blink);
    c->blinkMinSeconds = JsonField::readInRange(j, "blinkMinSeconds", c->blinkMinSeconds,
                                                FacialAnimationComponent::MIN_BLINK_WAIT,
                                                kMaxSeconds);
    c->blinkMaxSeconds = JsonField::readInRange(j, "blinkMaxSeconds", c->blinkMaxSeconds,
                                                c->blinkMinSeconds, kMaxSeconds);
    c->eyeJitter = JsonField::readOr(j, "eyeJitter", c->eyeJitter);
    c->gaze = readEnum(j, "gaze", c->gaze,
                       static_cast<int>(FacialAnimationComponent::GazeMode::ENTITY) + 1);
    c->gazeTarget = JsonField::readOr(j, "gazeTarget", c->gazeTarget);
    c->headJoint = JsonField::readOr(j, "headJoint", c->headJoint);
    c->eyePosition = JsonField::readVecInRange(j, "eyePosition", c->eyePosition,
                                               -ComponentLimits::MAX_EYE_DISTANCE,
                                               ComponentLimits::MAX_EYE_DISTANCE);
}

json writeLips(const LipSyncComponent& c)
{
    return {
        {"source", static_cast<int>(c.source)},
        {"trackPath", c.trackPath},
        {"loop", c.loop},
        {"strength", c.strength},
        {"smoothing", c.smoothing}
    };
}

void readLips(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<LipSyncComponent>();
    c->source = readEnum(j, "source", c->source,
                         static_cast<int>(LipSyncComponent::Source::LOUDNESS) + 1);
    c->trackPath = JsonField::readOr(j, "trackPath", c->trackPath);
    if (!PathSandbox::isSafeRelativeAsset(c->trackPath))
    {
        JsonField::warn("unsafe path rejected for trackPath: " + c->trackPath);
        c->trackPath.clear();
    }
    c->loop = JsonField::readOr(j, "loop", c->loop);
    c->strength = JsonField::readInRange(j, "strength", c->strength, 0.0f, 1.0f);
    c->smoothing = JsonField::readInRange(j, "smoothing", c->smoothing,
                                          LipSyncComponent::MIN_SMOOTHING, 1.0f);
}

template <typename T, typename W>
void add(ComponentSerializerRegistry& registry, const char* name, W write,
         ComponentSerializerRegistry::DeserializeFn read)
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

} // namespace

void registerFacialAnimationSerializers(ComponentSerializerRegistry& registry)
{
    add<FacialAnimationComponent>(registry, "FacialAnimation", writeFace, readFace);
    add<LipSyncComponent>(registry, "LipSync", writeLips, readLips);
}

} // namespace Vestige
