// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_serializers.cpp
/// @brief JSON read/write for the FacialAnimation and LipSync components.
#include "utils/facial_animation_serializers.h"

#include "animation/facial_animation_component.h"
#include "animation/lip_sync_component.h"
#include "core/logger.h"
#include "scene/entity.h"
#include "utils/component_serializer_registry.h"
#include "utils/json_number.h"
#include "utils/json_string.h"
#include "utils/path_sandbox.h"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace Vestige
{

namespace
{

using json = nlohmann::json;

/// @brief An enum stored as its number; @a fallback when it names no value.
template <typename E>
E readEnum(const json& j, const char* key, E fallback, int count)
{
    const int value = JsonNumber::valueOr(j, key, static_cast<int>(fallback));
    return (value >= 0 && value < count) ? static_cast<E>(value) : fallback;
}

/// @brief A finite number in [low, high]; a missing one keeps @a fallback.
float readClamped(const json& j, const char* key, float fallback, float low, float high)
{
    return std::clamp(JsonNumber::valueOr(j, key, fallback), low, high);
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
    constexpr float kMaxDistance = 10000.0f;

    auto* c = e.addComponent<FacialAnimationComponent>();
    c->expression = readEnum(j, "expression", c->expression, static_cast<int>(Emotion::COUNT));
    c->intensity = readClamped(j, "intensity", c->intensity, 0.0f, 1.0f);
    c->transitionSeconds = readClamped(j, "transitionSeconds", c->transitionSeconds, 0.0f, kMaxSeconds);
    c->blink = j.value("blink", c->blink);
    c->blinkMinSeconds = readClamped(j, "blinkMinSeconds", c->blinkMinSeconds,
                                     FacialAnimationComponent::MIN_BLINK_WAIT, kMaxSeconds);
    c->blinkMaxSeconds = readClamped(j, "blinkMaxSeconds", c->blinkMaxSeconds,
                                     c->blinkMinSeconds, kMaxSeconds);
    c->eyeJitter = j.value("eyeJitter", c->eyeJitter);
    c->gaze = readEnum(j, "gaze", c->gaze,
                       static_cast<int>(FacialAnimationComponent::GazeMode::ENTITY) + 1);
    c->gazeTarget = JsonString::valueOr(j, "gazeTarget", c->gazeTarget);
    c->headJoint = JsonString::valueOr(j, "headJoint", c->headJoint);
    const auto eyes = j.find("eyePosition");
    if (eyes != j.end() && eyes->is_array() && eyes->size() == 3)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            float value = 0.0f;
            if (JsonNumber::toFloat((*eyes)[static_cast<size_t>(axis)], value))
            {
                c->eyePosition[axis] = std::clamp(value, -kMaxDistance, kMaxDistance);
            }
        }
    }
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
    c->trackPath = JsonString::valueOr(j, "trackPath", c->trackPath);
    if (!PathSandbox::isSafeRelativeAsset(c->trackPath))
    {
        Logger::warning("scene: unsafe path rejected for trackPath: " + c->trackPath);
        c->trackPath.clear();
    }
    c->loop = j.value("loop", c->loop);
    c->strength = readClamped(j, "strength", c->strength, 0.0f, 1.0f);
    c->smoothing = readClamped(j, "smoothing", c->smoothing,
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
        std::move(read)
    });
}

} // namespace

void registerFacialAnimationSerializers(ComponentSerializerRegistry& registry)
{
    add<FacialAnimationComponent>(registry, "FacialAnimation", writeFace, readFace);
    add<LipSyncComponent>(registry, "LipSync", writeLips, readLips);
}

} // namespace Vestige
