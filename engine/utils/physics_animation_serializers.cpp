// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_animation_serializers.cpp
/// @brief JSON read/write for RigidBody, Joint, Breakable, Ragdoll, Dismemberable,
///        IK, SkeletonAnimator, AnimationStateMachine, MotionMatching, Tween,
///        Interactable and Freezable components.
#include "utils/physics_animation_serializers.h"

#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "animation/tween.h"
#include "core/logger.h"
#include "physics/breakable_component.h"
#include "physics/dismemberable_component.h"
#include "physics/joint_component.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/freezable_component.h"
#include "scene/interactable_component.h"
#include "utils/component_serializer_registry.h"
#include "utils/json_number.h"
#include "utils/json_string.h"
#include "utils/material_json.h"
#include "utils/path_sandbox.h"
#include "renderer/material.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

using json = nlohmann::json;

json vec3Json(const glm::vec3& v)
{
    return json::array({v.x, v.y, v.z});
}

glm::vec3 readVec3(const json& j, const char* key, const glm::vec3& fallback)
{
    auto it = j.find(key);
    if (it == j.end() || !it->is_array() || it->size() != 3)
    {
        return fallback;
    }
    glm::vec3 out;
    for (int i = 0; i < 3; ++i)
    {
        if (!JsonNumber::toFloat((*it)[static_cast<size_t>(i)], out[i]))
        {
            return fallback;
        }
    }
    return out;
}

// A scene file can hold any number; keep each read to what the physics and
// animation code can use (Jolt asserts on zero-size shapes and zero axes).
constexpr float kMinShapeExtent = 0.001f;
constexpr float kMaxShapeExtent = 10000.0f;
constexpr size_t kMaxAnimStates = 256;
constexpr size_t kMaxAnimTransitions = 1024;

glm::vec3 clampShapeSize(const glm::vec3& v)
{
    return glm::clamp(v, glm::vec3(kMinShapeExtent), glm::vec3(kMaxShapeExtent));
}

glm::vec3 unitOr(const glm::vec3& v, const glm::vec3& fallback)
{
    const float len = glm::length(v);
    return (std::isfinite(len) && len > 1e-6f) ? v / len : fallback;
}

template <typename E>
E readEnum(const json& j, const char* key, E fallback, int maxValue)
{
    const int v = JsonNumber::valueOr(j, key, static_cast<int>(fallback));
    return static_cast<E>(std::clamp(v, 0, maxValue));
}

// --- RigidBody ---
json writeRigidBody(const RigidBody& rb)
{
    return {
        {"motionType", static_cast<int>(rb.motionType)},
        {"shapeType", static_cast<int>(rb.shapeType)},
        {"shapeSize", vec3Json(rb.shapeSize)},
        {"mass", rb.mass},
        {"friction", rb.friction},
        {"restitution", rb.restitution ? json(*rb.restitution) : json()},
        {"surfaceMaterial", static_cast<int>(rb.surfaceMaterial)}
    };
}

void readRigidBody(const json& j, Entity& e, ResourceManager&)
{
    auto* rb = e.addComponent<RigidBody>();
    rb->motionType = readEnum(j, "motionType", BodyMotionType::STATIC, 2);
    rb->shapeType = readEnum(j, "shapeType", CollisionShapeType::BOX, 4);
    rb->shapeSize = clampShapeSize(readVec3(j, "shapeSize", rb->shapeSize));
    rb->mass = std::clamp(JsonNumber::valueOr(j, "mass", 1.0f), 0.01f, 1.0e6f);
    rb->friction = std::clamp(JsonNumber::valueOr(j, "friction", 0.5f), 0.0f, 10.0f);
    // Null is a bounce left unset. A file without the key keeps the one it always had.
    constexpr float RESTITUTION_OF_OLD_FILES = 0.3f;
    if (const auto it = j.find("restitution"); it == j.end() || !it->is_null())
    {
        rb->restitution = std::clamp(
            JsonNumber::valueOr(j, "restitution", RESTITUTION_OF_OLD_FILES), 0.0f, 1.0f);
    }
    rb->surfaceMaterial = readEnum(j, "surfaceMaterial", SurfaceMaterial::Default,
                                   kSurfaceMaterialCount - 1);
}

// --- Joint ---
json writeJoint(const JointComponent& c)
{
    return {
        {"type", static_cast<int>(c.type)},
        {"connectedEntityId", c.connectedEntityId},
        {"pivotOffset", vec3Json(c.pivotOffset)},
        {"axis", vec3Json(c.axis)},
        {"limitMin", c.limitMin},
        {"limitMax", c.limitMax},
        {"breakForce", c.breakForce}
    };
}

void readJoint(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<JointComponent>();
    c->type = readEnum(j, "type", ConstraintType::HINGE, 4);
    c->connectedEntityId = JsonNumber::valueOr(j, "connectedEntityId", 0u);
    c->pivotOffset = readVec3(j, "pivotOffset", glm::vec3(0.0f));
    c->axis = unitOr(readVec3(j, "axis", glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(0.0f, 1.0f, 0.0f));
    c->limitMin = std::clamp(JsonNumber::valueOr(j, "limitMin", -180.0f), -180.0f, 180.0f);
    c->limitMax = std::clamp(JsonNumber::valueOr(j, "limitMax", 180.0f), -180.0f, 180.0f);
    if (c->limitMin > c->limitMax)
    {
        std::swap(c->limitMin, c->limitMax);
    }
    c->breakForce = std::max(0.0f, JsonNumber::valueOr(j, "breakForce", 0.0f));
}

// --- Breakable ---
json writeBreakable(const BreakableComponent& c, const ResourceManager& resources)
{
    json j = {
        {"breakImpulse", c.breakImpulse},
        {"fragmentCount", c.fragmentCount},
        {"fragmentLifetime", c.fragmentLifetime},
        {"fragmentMassDensity", c.fragmentMassDensity}
    };
    if (c.insideMaterial)
    {
        j["insideMaterial"] = MaterialJson::toJson(*c.insideMaterial, resources);
    }
    return j;
}

/// The material of cut faces; null when the object's own is used.
std::shared_ptr<Material> readInsideMaterial(const json& j, ResourceManager& resources)
{
    const auto it = j.find("insideMaterial");
    if (it == j.end() || !it->is_object())
    {
        return nullptr;
    }
    auto material = std::make_shared<Material>();
    material->name = "Inside";
    MaterialJson::apply(*it, *material, resources, MaterialJson::TexturePaths::SandboxedRelative);
    return material;
}

void readBreakable(const json& j, Entity& e, ResourceManager& resources)
{
    auto* c = e.addComponent<BreakableComponent>();
    c->breakImpulse = std::clamp(JsonNumber::valueOr(j, "breakImpulse", c->breakImpulse),
                                 0.0f, BreakableComponent::MAX_BREAK_IMPULSE);
    c->fragmentCount = std::clamp(JsonNumber::valueOr(j, "fragmentCount", c->fragmentCount),
                                  BreakableComponent::MIN_PIECES, BreakableComponent::MAX_PIECES);
    c->fragmentLifetime = std::clamp(
        JsonNumber::valueOr(j, "fragmentLifetime", c->fragmentLifetime),
        BreakableComponent::MIN_LIFETIME, BreakableComponent::MAX_LIFETIME);
    c->fragmentMassDensity = std::clamp(
        JsonNumber::valueOr(j, "fragmentMassDensity", c->fragmentMassDensity),
        BreakableComponent::MIN_DENSITY, BreakableComponent::MAX_DENSITY);
    c->insideMaterial = readInsideMaterial(j, resources);
}

/// A number kept within a range. One of the wrong type keeps the fallback,
/// where JsonNumber::valueOr would throw.
float readClamped(const json& j, const char* key, float fallback, float low, float high)
{
    const auto it = j.find(key);
    float value = fallback;
    return it != j.end() && JsonNumber::toFloat(*it, value) ? std::clamp(value, low, high)
                                                            : fallback;
}

// --- Ragdoll ---
json writeRagdoll(const RagdollComponent& c)
{
    return {
        {"knockdownImpulse", c.knockdownImpulse},
        {"bodyMass", c.bodyMass},
        {"stiffness", c.stiffness},
        {"getsUp", c.getsUp},
        {"getUpDelay", c.getUpDelay},
        {"getUpTime", c.getUpTime}
    };
}

void readRagdoll(const json& j, Entity& e, ResourceManager&)
{
    using C = RagdollComponent;
    auto* c = e.addComponent<C>();
    c->knockdownImpulse =
        readClamped(j, "knockdownImpulse", c->knockdownImpulse, 0.0f, C::MAX_KNOCKDOWN_IMPULSE);
    c->bodyMass = readClamped(j, "bodyMass", c->bodyMass, C::MIN_MASS, C::MAX_MASS);
    c->stiffness = readClamped(j, "stiffness", c->stiffness, 0.0f, 1.0f);
    c->getUpDelay = readClamped(j, "getUpDelay", c->getUpDelay, 0.0f, C::MAX_SECONDS);
    c->getUpTime = readClamped(j, "getUpTime", c->getUpTime, 0.0f, C::MAX_SECONDS);
    if (const auto it = j.find("getsUp"); it != j.end() && it->is_boolean())
    {
        c->getsUp = it->get<bool>();
    }
}

// --- MotionMatching ---
json writeMotionMatching(const MotionMatchingComponent& c)
{
    json route = json::array();
    for (const MotionRoutePoint& point : c.route)
    {
        route.push_back({{"offset", {point.offset.x, point.offset.y}}, {"speed", point.speed}});
    }
    return {{"route", route}, {"loopRoute", c.loopRoute}, {"excludedClips", c.excludedClips}};
}

void readMotionMatching(const json& j, Entity& e, ResourceManager&)
{
    using C = MotionMatchingComponent;
    auto* c = e.addComponent<C>();
    if (const auto route = j.find("route"); route != j.end() && route->is_array())
    {
        for (const json& saved : *route)
        {
            if (c->route.size() == C::MAX_ROUTE_POINTS)
            {
                break;
            }
            MotionRoutePoint point;
            const auto offset = saved.is_object() ? saved.find("offset") : saved.end();
            // A point without a place would send the character somewhere else.
            if (offset == saved.end() || !offset->is_array() || offset->size() != 2
                || !JsonNumber::toFloat((*offset)[0], point.offset.x)
                || !JsonNumber::toFloat((*offset)[1], point.offset.y))
            {
                continue;
            }
            point.offset = glm::clamp(point.offset, -C::MAX_OFFSET, C::MAX_OFFSET);
            point.speed = readClamped(saved, "speed", point.speed, 0.0f, C::MAX_SPEED);
            c->route.push_back(point);
        }
    }
    if (const auto loop = j.find("loopRoute"); loop != j.end() && loop->is_boolean())
    {
        c->loopRoute = loop->get<bool>();
    }
    if (const auto names = j.find("excludedClips"); names != j.end() && names->is_array())
    {
        for (const json& name : *names)
        {
            if (name.is_string() && c->excludedClips.size() < C::MAX_EXCLUDED_CLIPS)
            {
                c->excludedClips.push_back(name.get<std::string>());
            }
        }
    }
}

// --- Dismemberable ---
json writeDismemberable(const DismemberableComponent& c, const ResourceManager& resources)
{
    json j = {
        {"toughness", c.toughness},
        {"minimumImpulse", c.minimumImpulse},
        {"limbLifetime", c.limbLifetime}
    };
    if (c.insideMaterial)
    {
        j["insideMaterial"] = MaterialJson::toJson(*c.insideMaterial, resources);
    }
    return j;
}

void readDismemberable(const json& j, Entity& e, ResourceManager& resources)
{
    using C = DismemberableComponent;
    auto* c = e.addComponent<C>();
    c->toughness = readClamped(j, "toughness", c->toughness, C::MIN_TOUGHNESS, C::MAX_TOUGHNESS);
    c->minimumImpulse =
        readClamped(j, "minimumImpulse", c->minimumImpulse, 0.0f, C::MAX_IMPULSE);
    c->limbLifetime =
        readClamped(j, "limbLifetime", c->limbLifetime, C::MIN_LIFETIME, C::MAX_LIFETIME);
    c->insideMaterial = readInsideMaterial(j, resources);
}

// --- IK ---
json writeIK(const IKComponent& c)
{
    return {
        {"mode", static_cast<int>(c.mode)},
        {"startJoint", c.startJoint},
        {"midJoint", c.midJoint},
        {"endJoint", c.endJoint},
        {"targetEntityId", c.targetEntityId},
        {"targetPosition", vec3Json(c.targetPosition)},
        {"poleVector", vec3Json(c.poleVector)},
        {"maxAngleDeg", c.maxAngleDeg},
        {"weight", c.weight}
    };
}

void readIK(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<IKComponent>();
    c->mode = readEnum(j, "mode", IKComponent::Mode::TWO_BONE, 1);
    c->startJoint = j.value("startJoint", std::string());
    c->midJoint = j.value("midJoint", std::string());
    c->endJoint = j.value("endJoint", std::string());
    c->targetEntityId = JsonNumber::valueOr(j, "targetEntityId", 0u);
    c->targetPosition = readVec3(j, "targetPosition", glm::vec3(0.0f));
    c->poleVector = readVec3(j, "poleVector", glm::vec3(0.0f, 0.0f, 1.0f));
    c->maxAngleDeg = std::clamp(JsonNumber::valueOr(j, "maxAngleDeg", 90.0f), 0.0f, 180.0f);
    c->weight = std::clamp(JsonNumber::valueOr(j, "weight", 1.0f), 0.0f, 1.0f);
}

// --- SkeletonAnimator (3D_E-1425): its model by path, its clip by name ---
json writeAnimator(const SkeletonAnimator& c)
{
    if (c.isWeightCarrier())
    {
        return nullptr;  // not saved: the face system adds it again
    }
    const AnimatorPlayback p = c.getPlayback();
    return {
        {"model", c.getModelPath()},
        {"clip", p.clip},
        {"clipIndex", p.clipIndex},
        {"time", p.time},
        {"speed", p.speed},
        {"looping", p.looping},
        {"playing", p.playing},
        {"paused", p.paused},
        {"rootMotion", static_cast<int>(p.rootMotionMode)},
        {"rootMotionBone", p.rootMotionBone}
    };
}

void readAnimator(const json& j, Entity& e, ResourceManager& resources)
{
    // As readClamped() does, a value of the wrong type keeps its default.
    const auto integer = [&j](const char* key, int fallback, int low, int high)
    {
        const auto it = j.find(key);
        int value = fallback;
        return it != j.end() && JsonNumber::toInt(*it, value) ? std::clamp(value, low, high)
                                                              : fallback;
    };
    const auto flag = [&j](const char* key, bool fallback)
    {
        const auto it = j.find(key);
        return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
    };
    constexpr float kMaxSpeed = 100.0f;
    constexpr float kMaxSeconds = 86400.0f;
    constexpr int kMaxClipIndex = 65535;

    auto* c = e.addComponent<SkeletonAnimator>();
    std::string path = JsonString::valueOr(j, "model", "");
    if (!PathSandbox::isSafeRelativeAsset(path))
    {
        Logger::warning("scene: unsafe path rejected for model: " + path);
        path.clear();
    }
    if (const auto model = path.empty() ? nullptr : resources.loadModel(path))
    {
        c->setModel(path, model->m_skeleton, model->m_animationClips);
    }
    else
    {
        c->setModel(path, nullptr, {});
    }

    AnimatorPlayback p;
    p.clip = JsonString::valueOr(j, "clip", p.clip);
    p.clipIndex = integer("clipIndex", p.clipIndex, -1, kMaxClipIndex);
    p.time = readClamped(j, "time", p.time, 0.0f, kMaxSeconds);
    p.speed = readClamped(j, "speed", p.speed, -kMaxSpeed, kMaxSpeed);
    p.looping = flag("looping", p.looping);
    p.playing = flag("playing", p.playing);
    p.paused = flag("paused", p.paused);
    p.rootMotionMode = static_cast<RootMotionMode>(
        integer("rootMotion", static_cast<int>(p.rootMotionMode), 0,
                static_cast<int>(RootMotionMode::APPLY_TO_TRANSFORM)));
    p.rootMotionBone = integer("rootMotionBone", p.rootMotionBone, 0, Skeleton::MAX_JOINTS - 1);
    c->setPlayback(p);
    if (!p.clip.empty() && c->getActiveClipIndex() < 0)
    {
        Logger::warning("scene: entity '" + e.getName() + "': model '" + path
                        + "' has no clip '" + p.clip + "'; nothing plays");
    }
}

// --- Animation state machine (states and transitions without conditions) ---
json writeStateMachine(const AnimationStateMachineComponent& c)
{
    json states = json::array();
    for (const AnimState& s : c.states)
    {
        states.push_back({{"name", s.name}, {"clipIndex", s.clipIndex},
                          {"playbackSpeed", s.playbackSpeed}, {"loop", s.loop}});
    }
    json transitions = json::array();
    for (const AnimTransition& t : c.transitions)
    {
        transitions.push_back({{"from", t.fromState}, {"to", t.toState},
                               {"crossfade", t.crossfadeDuration}, {"exitTime", t.exitTime}});
    }
    return {{"states", states}, {"transitions", transitions}};
}

void readStateMachine(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<AnimationStateMachineComponent>();
    if (j.contains("states") && j["states"].is_array())
    {
        for (const json& s : j["states"])
        {
            if (c->states.size() >= kMaxAnimStates || !s.is_object())
            {
                break;
            }
            AnimState st;
            st.name = s.value("name", std::string());
            st.clipIndex = JsonNumber::valueOr(s, "clipIndex", -1);
            st.playbackSpeed = std::clamp(JsonNumber::valueOr(s, "playbackSpeed", 1.0f), 0.0f, 100.0f);
            st.loop = s.value("loop", true);
            c->states.push_back(st);
        }
    }
    const int count = static_cast<int>(c->states.size());
    if (j.contains("transitions") && j["transitions"].is_array())
    {
        for (const json& t : j["transitions"])
        {
            if (c->transitions.size() >= kMaxAnimTransitions || !t.is_object())
            {
                break;
            }
            AnimTransition tr;
            tr.fromState = JsonNumber::valueOr(t, "from", -1);
            tr.toState = JsonNumber::valueOr(t, "to", -1);
            tr.crossfadeDuration = std::clamp(JsonNumber::valueOr(t, "crossfade", 0.2f), 0.0f, 60.0f);
            tr.exitTime = std::clamp(JsonNumber::valueOr(t, "exitTime", 0.0f), 0.0f, 1.0f);
            if (tr.fromState < -1 || tr.fromState >= count || tr.toState < 0 || tr.toState >= count)
            {
                continue;  // points at a state that does not exist
            }
            c->transitions.push_back(tr);
        }
    }
}

// --- Interactable and Freezable (what the player can grab, throw and freeze) ---
json writeInteractable(const InteractableComponent& c)
{
    return {
        {"type", static_cast<int>(c.type)},
        {"maxGrabMass", c.maxGrabMass},
        {"throwForce", c.throwForce},
        {"grabDistance", c.grabDistance},
        {"holdDistance", c.holdDistance},
        {"holdSpringFrequency", c.holdSpringFrequency},
        {"holdSpringDamping", c.holdSpringDamping},
        {"promptText", c.promptText}
    };
}

void readInteractable(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<InteractableComponent>();
    c->type = readEnum(j, "type", InteractionType::GRAB, 2);
    c->maxGrabMass = std::clamp(JsonNumber::valueOr(j, "maxGrabMass", c->maxGrabMass), 0.0f, 1.0e6f);
    c->throwForce = std::clamp(JsonNumber::valueOr(j, "throwForce", c->throwForce), 0.0f, 1.0e6f);
    c->grabDistance = std::clamp(JsonNumber::valueOr(j, "grabDistance", c->grabDistance), 0.0f,
                                 InteractableComponent::MAX_REACH);
    c->holdDistance = std::clamp(JsonNumber::valueOr(j, "holdDistance", c->holdDistance), 0.1f,
                                 InteractableComponent::MAX_HOLD_DISTANCE);
    c->holdSpringFrequency = std::clamp(
        JsonNumber::valueOr(j, "holdSpringFrequency", c->holdSpringFrequency), 0.1f, 30.0f);
    c->holdSpringDamping = std::clamp(
        JsonNumber::valueOr(j, "holdSpringDamping", c->holdSpringDamping), 0.0f, 10.0f);
    c->promptText = JsonString::valueOr(j, "promptText", c->promptText);
}

json writeFreezable(const FreezableComponent& c)
{
    return {{"duration", c.duration}, {"timeScale", c.timeScale}};
}

void readFreezable(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<FreezableComponent>();
    c->duration = std::clamp(JsonNumber::valueOr(j, "duration", c->duration), 0.0f, 86400.0f);
    c->timeScale = std::clamp(JsonNumber::valueOr(j, "timeScale", c->timeScale), 0.0f, 1.0f);
}

// --- Tween (a move of the entity itself, from when the scene plays) ---
json writeTween(const TweenManager& c)
{
    const TransformTweenSettings& s = c.startTween;
    return {
        {"property", static_cast<int>(s.property)},
        {"change", vec3Json(s.change)},
        {"duration", s.duration},
        {"ease", easeTypeName(s.ease)},
        {"playback", static_cast<int>(s.playback)}
    };
}

void readTween(const json& j, Entity& e, ResourceManager&)
{
    TransformTweenSettings& s = e.addComponent<TweenManager>()->startTween;
    s.property = readEnum(j, "property", s.property, static_cast<int>(TransformProperty::SCALE));
    s.change = glm::clamp(readVec3(j, "change", s.change), glm::vec3(-1.0e6f), glm::vec3(1.0e6f));
    s.duration = std::clamp(JsonNumber::valueOr(j, "duration", s.duration), 0.0f, 86400.0f);
    const auto ease = j.find("ease");
    if (ease != j.end() && ease->is_string())
    {
        s.ease = easeTypeFromName(ease->get<std::string>()).value_or(s.ease);
    }
    s.playback = readEnum(j, "playback", s.playback, static_cast<int>(TweenPlayback::PING_PONG));
}

template <typename T, typename W>
void add(ComponentSerializerRegistry& reg, const char* name, W write,
         ComponentSerializerRegistry::DeserializeFn read,
         ComponentSerializerRegistry::AddBlankFn addBlank = {})
{
    reg.registerEntry({
        name,
        [write](const Entity& e, const ResourceManager&) -> json {
            auto* c = e.getComponent<T>();
            return c ? write(*c) : json();
        },
        std::move(read),
        std::move(addBlank)
    });
}

} // namespace

void registerPhysicsAnimationSerializers(ComponentSerializerRegistry& registry)
{
    add<RigidBody>(registry, "RigidBody", writeRigidBody, readRigidBody,
                   [](Entity& e) { e.addComponent<RigidBody>(); });
    add<JointComponent>(registry, "Joint", writeJoint, readJoint);
    registry.registerEntry({
        "Breakable",
        [](const Entity& e, const ResourceManager& resources) -> json
        {
            const auto* c = e.getComponent<BreakableComponent>();
            return c ? writeBreakable(*c, resources) : json();
        },
        readBreakable
    });
    add<RagdollComponent>(registry, "Ragdoll", writeRagdoll, readRagdoll);
    registry.registerEntry({
        "Dismemberable",
        [](const Entity& e, const ResourceManager& resources) -> json
        {
            const auto* c = e.getComponent<DismemberableComponent>();
            return c ? writeDismemberable(*c, resources) : json();
        },
        readDismemberable
    });
    add<IKComponent>(registry, "IK", writeIK, readIK);
    add<SkeletonAnimator>(registry, "SkeletonAnimator", writeAnimator, readAnimator);
    add<AnimationStateMachineComponent>(registry, "AnimationStateMachine",
                                        writeStateMachine, readStateMachine);
    add<MotionMatchingComponent>(registry, "MotionMatching", writeMotionMatching,
                                 readMotionMatching);
    add<InteractableComponent>(registry, "Interactable", writeInteractable, readInteractable);
    add<FreezableComponent>(registry, "Freezable", writeFreezable, readFreezable);
    add<TweenManager>(registry, "Tween", writeTween, readTween);
}

} // namespace Vestige
