// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_animation_serializers.cpp
/// @brief JSON read/write for RigidBody, Joint, Breakable, Ragdoll, Dismemberable,
///        IK, SkeletonAnimator, AnimationStateMachine, MotionMatching, NavAgent, Mind,
///        Tween, Interactable and Freezable components.
#include "utils/physics_animation_serializers.h"

#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "animation/tween.h"
#include "core/logger.h"
#include "mind/mind_component.h"
#include "navigation/nav_agent_component.h"
#include "physics/breakable_component.h"
#include "physics/dismemberable_component.h"
#include "physics/joint_component.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/component_limits.h"
#include "scene/entity.h"
#include "scene/freezable_component.h"
#include "scene/interactable_component.h"
#include "utils/component_serializer_registry.h"
#include "utils/json_field.h"
#include "utils/json_number.h"
#include "utils/material_json.h"
#include "utils/path_sandbox.h"
#include "renderer/material.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace Vestige
{

namespace
{

using json = nlohmann::json;

json vec3Json(const glm::vec3& v)
{
    return json::array({v.x, v.y, v.z});
}

// A scene file can hold any number; keep each read to what the physics and
// animation code can use (Jolt asserts on zero-size shapes and zero axes).
constexpr size_t kMaxAnimTransitions = 1024;

/// An enum saved as its number; one past either end becomes the nearest.
template <typename E>
E readEnum(const json& j, const char* key, E fallback, int maxValue)
{
    return static_cast<E>(
        JsonField::readInRange(j, key, static_cast<int>(fallback), 0, maxValue));
}

glm::vec3 unitOr(const glm::vec3& v, const glm::vec3& fallback)
{
    const float len = glm::length(v);
    return (std::isfinite(len) && len > 1e-6f) ? v / len : fallback;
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
    rb->shapeSize = JsonField::readVecInRange(j, "shapeSize", rb->shapeSize,
                                              ComponentLimits::MIN_SHAPE_SIZE,
                                              ComponentLimits::MAX_SHAPE_SIZE);
    rb->mass = JsonField::readInRange(j, "mass", 1.0f,
                                      ComponentLimits::MIN_MASS, ComponentLimits::MAX_MASS);
    rb->friction = JsonField::readInRange(j, "friction", 0.5f,
                                          0.0f, ComponentLimits::MAX_FRICTION);
    // Null is a bounce left unset. A file without the key keeps the one it always had.
    constexpr float RESTITUTION_OF_OLD_FILES = 0.3f;
    if (const auto it = j.find("restitution"); it == j.end() || !it->is_null())
    {
        rb->restitution = JsonField::readInRange(j, "restitution", RESTITUTION_OF_OLD_FILES,
                                                 0.0f, 1.0f);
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
    c->connectedEntityId = JsonField::readOr(j, "connectedEntityId", 0u);
    c->pivotOffset = JsonField::readVecOr(j, "pivotOffset", glm::vec3(0.0f));
    // A zero axis is read as the up axis, which create() takes for one as well.
    c->axis = unitOr(JsonField::readVecOr(j, "axis", glm::vec3(0.0f, 1.0f, 0.0f)),
                     glm::vec3(0.0f, 1.0f, 0.0f));
    // Kept as saved: usableLimits() holds a hinge to 180 degrees each way, and a
    // slider's are distances.
    c->limitMin = JsonField::readOr(j, "limitMin", c->limitMin);
    c->limitMax = JsonField::readOr(j, "limitMax", c->limitMax);
    if (c->limitMin > c->limitMax)
    {
        JsonField::warn("\"limitMin\" is above \"limitMax\"; the two are swapped");
        std::swap(c->limitMin, c->limitMax);
    }
    c->breakForce = JsonField::readInRange(j, "breakForce", 0.0f, 0.0f,
                                           std::numeric_limits<float>::max());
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
    if (it == j.end())
    {
        return nullptr;
    }
    if (!it->is_object())
    {
        JsonField::warnUnusable("insideMaterial");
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
    c->breakImpulse = JsonField::readInRange(j, "breakImpulse", c->breakImpulse,
                                             0.0f, BreakableComponent::MAX_BREAK_IMPULSE);
    c->fragmentCount = JsonField::readInRange(j, "fragmentCount", c->fragmentCount,
                                              BreakableComponent::MIN_PIECES,
                                               BreakableComponent::MAX_PIECES);
    c->fragmentLifetime = JsonField::readInRange(j, "fragmentLifetime", c->fragmentLifetime,
                                                 BreakableComponent::MIN_LIFETIME,
                                                  BreakableComponent::MAX_LIFETIME);
    c->fragmentMassDensity = JsonField::readInRange(j, "fragmentMassDensity", c->fragmentMassDensity,
                                                    BreakableComponent::MIN_DENSITY,
                                                     BreakableComponent::MAX_DENSITY);
    c->insideMaterial = readInsideMaterial(j, resources);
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
        JsonField::readInRange(j, "knockdownImpulse", c->knockdownImpulse,
                               0.0f, C::MAX_KNOCKDOWN_IMPULSE);
    c->bodyMass = JsonField::readInRange(j, "bodyMass", c->bodyMass, C::MIN_MASS, C::MAX_MASS);
    c->stiffness = JsonField::readInRange(j, "stiffness", c->stiffness, 0.0f, 1.0f);
    c->getUpDelay = JsonField::readInRange(j, "getUpDelay", c->getUpDelay, 0.0f, C::MAX_SECONDS);
    c->getUpTime = JsonField::readInRange(j, "getUpTime", c->getUpTime, 0.0f, C::MAX_SECONDS);
    c->getsUp = JsonField::readOr(j, "getsUp", c->getsUp);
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
    for (const json& saved : JsonField::arrayAt(j, "route"))
    {
        if (c->route.size() == C::MAX_ROUTE_POINTS)
        {
            JsonField::warn("\"route\" is cut short: too many points");
            break;
        }
        MotionRoutePoint point;
        const auto offset = saved.is_object() ? saved.find("offset") : saved.end();
        // A point without a place would send the character somewhere else.
        if (offset == saved.end() || !offset->is_array() || offset->size() != 2
            || !JsonNumber::toFloat((*offset)[0], point.offset.x)
            || !JsonNumber::toFloat((*offset)[1], point.offset.y))
        {
            JsonField::warn("a \"route\" point has no usable \"offset\"; it is left out");
            continue;
        }
        if (glm::clamp(point.offset, -C::MAX_OFFSET, C::MAX_OFFSET) != point.offset)
        {
            JsonField::warnLimited("offset");
            point.offset = glm::clamp(point.offset, -C::MAX_OFFSET, C::MAX_OFFSET);
        }
        point.speed = JsonField::readInRange(saved, "speed", point.speed, 0.0f, C::MAX_SPEED);
        c->route.push_back(point);
    }
    c->loopRoute = JsonField::readOr(j, "loopRoute", c->loopRoute);
    for (const json& name : JsonField::arrayAt(j, "excludedClips"))
    {
        if (c->excludedClips.size() == C::MAX_EXCLUDED_CLIPS)
        {
            JsonField::warn("\"excludedClips\" is cut short: too many names");
            break;
        }
        if (!name.is_string())
        {
            JsonField::warnUnusable("excludedClips");
            continue;
        }
        c->excludedClips.push_back(name.get<std::string>());
    }
}

// --- NavAgent ---
json writeNavAgent(const NavAgentComponent& c)
{
    json rounds = json::array();
    for (const glm::vec3& place : c.rounds)
    {
        rounds.push_back(vec3Json(place));
    }
    return {{"radius", c.radius},
            {"height", c.height},
            {"maxSpeed", c.maxSpeed},
            {"maxAcceleration", c.maxAcceleration},
            {"rounds", rounds},
            {"restSeconds", c.restSeconds}};
}

void readNavAgent(const json& j, Entity& e, ResourceManager&)
{
    using C = NavAgentComponent;
    using Body = NavWalkerBody;
    auto* c = e.addComponent<C>();
    c->radius = JsonField::readInRange(j, "radius", c->radius, Body::MIN_RADIUS, Body::MAX_RADIUS);
    c->height = JsonField::readInRange(j, "height", c->height, Body::MIN_HEIGHT, Body::MAX_HEIGHT);
    c->maxSpeed = JsonField::readInRange(j, "maxSpeed", c->maxSpeed, 0.0f, Body::MAX_SPEED);
    c->maxAcceleration = JsonField::readInRange(j, "maxAcceleration", c->maxAcceleration, 0.0f,
                                                Body::MAX_ACCELERATION);
    c->restSeconds = JsonField::readInRange(j, "restSeconds", c->restSeconds, 0.0f, C::MAX_REST);
    for (const json& saved : JsonField::arrayAt(j, "rounds"))
    {
        if (c->rounds.size() == C::MAX_ROUNDS)
        {
            JsonField::warn("\"rounds\" is cut short: too many places");
            break;
        }
        glm::vec3 place(0.0f);
        // Half a place would send the character somewhere else.
        if (!saved.is_array() || saved.size() != 3 || !JsonNumber::toFloat(saved[0], place.x)
            || !JsonNumber::toFloat(saved[1], place.y) || !JsonNumber::toFloat(saved[2], place.z))
        {
            JsonField::warn("a place in \"rounds\" is not three numbers; it is left out");
            continue;
        }
        if (glm::clamp(place, -C::MAX_COORDINATE, C::MAX_COORDINATE) != place)
        {
            JsonField::warnLimited("rounds");
            place = glm::clamp(place, -C::MAX_COORDINATE, C::MAX_COORDINATE);
        }
        c->rounds.push_back(place);
    }
}

// --- Mind ---
json writeMind(const MindComponent& c)
{
    return json::object({{"personality", c.personality}});
}

void readMind(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<MindComponent>();
    c->personality = JsonField::readOr(j, "personality", c->personality);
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
    c->toughness = JsonField::readInRange(j, "toughness", c->toughness,
                                          C::MIN_TOUGHNESS, C::MAX_TOUGHNESS);
    c->minimumImpulse =
        JsonField::readInRange(j, "minimumImpulse", c->minimumImpulse, 0.0f, C::MAX_IMPULSE);
    c->limbLifetime =
        JsonField::readInRange(j, "limbLifetime", c->limbLifetime,
                               C::MIN_LIFETIME, C::MAX_LIFETIME);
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
    c->startJoint = JsonField::readOr(j, "startJoint", std::string());
    c->midJoint = JsonField::readOr(j, "midJoint", std::string());
    c->endJoint = JsonField::readOr(j, "endJoint", std::string());
    c->targetEntityId = JsonField::readOr(j, "targetEntityId", 0u);
    c->targetPosition = JsonField::readVecOr(j, "targetPosition", glm::vec3(0.0f));
    c->poleVector = JsonField::readVecOr(j, "poleVector", glm::vec3(0.0f, 0.0f, 1.0f));
    c->maxAngleDeg = JsonField::readInRange(j, "maxAngleDeg", 90.0f,
                                            0.0f, ComponentLimits::MAX_IK_ANGLE);
    c->weight = JsonField::readInRange(j, "weight", 1.0f, 0.0f, 1.0f);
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
    constexpr float kMaxSpeed = 100.0f;
    constexpr float kMaxSeconds = 86400.0f;
    constexpr int kMaxClipIndex = 65535;

    auto* c = e.addComponent<SkeletonAnimator>();
    std::string path = JsonField::readOr(j, "model", std::string());
    if (!PathSandbox::isSafeRelativeAsset(path))
    {
        JsonField::warn("unsafe path rejected for model: " + path);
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
    p.clip = JsonField::readOr(j, "clip", p.clip);
    p.clipIndex = JsonField::readInRange(j, "clipIndex", p.clipIndex, -1, kMaxClipIndex);
    p.time = JsonField::readInRange(j, "time", p.time, 0.0f, kMaxSeconds);
    p.speed = JsonField::readInRange(j, "speed", p.speed, -kMaxSpeed, kMaxSpeed);
    p.looping = JsonField::readOr(j, "looping", p.looping);
    p.playing = JsonField::readOr(j, "playing", p.playing);
    p.paused = JsonField::readOr(j, "paused", p.paused);
    p.rootMotionMode = readEnum(j, "rootMotion", p.rootMotionMode,
                                static_cast<int>(RootMotionMode::APPLY_TO_TRANSFORM));
    p.rootMotionBone = JsonField::readInRange(j, "rootMotionBone", p.rootMotionBone, 0,
                                              Skeleton::MAX_JOINTS - 1);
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
    for (const json& s : JsonField::arrayAt(j, "states"))
    {
        if (c->states.size() >= ComponentLimits::MAX_ANIM_STATES || !s.is_object())
        {
            JsonField::warn("\"states\" is cut short: too many entries, or one that is no object");
            break;
        }
        AnimState st;
        st.name = JsonField::readOr(s, "name", std::string());
        st.clipIndex = JsonField::readOr(s, "clipIndex", -1);
        st.playbackSpeed = JsonField::readInRange(s, "playbackSpeed", 1.0f,
                                                  0.0f, ComponentLimits::MAX_STATE_SPEED);
        st.loop = JsonField::readOr(s, "loop", true);
        c->states.push_back(st);
    }
    const int count = static_cast<int>(c->states.size());
    for (const json& t : JsonField::arrayAt(j, "transitions"))
    {
        if (c->transitions.size() >= kMaxAnimTransitions || !t.is_object())
        {
            JsonField::warn("\"transitions\" is cut short: too many entries, or one that is no object");
            break;
        }
        AnimTransition tr;
        tr.fromState = JsonField::readOr(t, "from", -1);
        tr.toState = JsonField::readOr(t, "to", -1);
        tr.crossfadeDuration = JsonField::readInRange(t, "crossfade", 0.2f, 0.0f, 60.0f);
        tr.exitTime = JsonField::readInRange(t, "exitTime", 0.0f, 0.0f, 1.0f);
        if (tr.fromState < -1 || tr.fromState >= count || tr.toState < 0 || tr.toState >= count)
        {
            JsonField::warn("a \"transitions\" entry names no state there is; it is left out");
            continue;
        }
        c->transitions.push_back(tr);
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
    c->maxGrabMass = JsonField::readInRange(j, "maxGrabMass", c->maxGrabMass, 0.0f, 1.0e6f);
    c->throwForce = JsonField::readInRange(j, "throwForce", c->throwForce, 0.0f, 1.0e6f);
    c->grabDistance = JsonField::readInRange(j, "grabDistance", c->grabDistance,
                                             0.0f, InteractableComponent::MAX_REACH);
    c->holdDistance = JsonField::readInRange(j, "holdDistance", c->holdDistance,
                                             0.1f, InteractableComponent::MAX_HOLD_DISTANCE);
    c->holdSpringFrequency = JsonField::readInRange(j, "holdSpringFrequency", c->holdSpringFrequency,
                                                    0.1f, 30.0f);
    c->holdSpringDamping = JsonField::readInRange(j, "holdSpringDamping", c->holdSpringDamping,
                                                  0.0f, 10.0f);
    c->promptText = JsonField::readOr(j, "promptText", c->promptText);
}

json writeFreezable(const FreezableComponent& c)
{
    return {{"duration", c.duration}, {"timeScale", c.timeScale}};
}

void readFreezable(const json& j, Entity& e, ResourceManager&)
{
    auto* c = e.addComponent<FreezableComponent>();
    c->duration = JsonField::readInRange(j, "duration", c->duration, 0.0f, 86400.0f);
    c->timeScale = JsonField::readInRange(j, "timeScale", c->timeScale, 0.0f, 1.0f);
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
    s.property = readEnum(j, "property", s.property,
                          static_cast<int>(TransformProperty::SCALE));
    s.change = JsonField::readVecInRange(j, "change", s.change, -1.0e6f, 1.0e6f);
    s.duration = JsonField::readInRange(j, "duration", s.duration, 0.0f, 86400.0f);
    const std::string ease = JsonField::readOr(j, "ease", std::string(easeTypeName(s.ease)));
    s.ease = easeTypeFromName(ease).value_or(s.ease);
    JsonField::checkName("ease", ease, easeTypeName(s.ease));
    s.playback = readEnum(j, "playback", s.playback,
                          static_cast<int>(TweenPlayback::PING_PONG));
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
        std::move(addBlank),
        ComponentTypeId::get<T>()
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
        readBreakable,
        {},
        ComponentTypeId::get<BreakableComponent>()
    });
    add<RagdollComponent>(registry, "Ragdoll", writeRagdoll, readRagdoll);
    registry.registerEntry({
        "Dismemberable",
        [](const Entity& e, const ResourceManager& resources) -> json
        {
            const auto* c = e.getComponent<DismemberableComponent>();
            return c ? writeDismemberable(*c, resources) : json();
        },
        readDismemberable,
        {},
        ComponentTypeId::get<DismemberableComponent>()
    });
    add<IKComponent>(registry, "IK", writeIK, readIK);
    add<SkeletonAnimator>(registry, "SkeletonAnimator", writeAnimator, readAnimator);
    add<AnimationStateMachineComponent>(registry, "AnimationStateMachine",
                                        writeStateMachine, readStateMachine);
    add<MotionMatchingComponent>(registry, "MotionMatching", writeMotionMatching,
                                 readMotionMatching);
    add<NavAgentComponent>(registry, "NavAgent", writeNavAgent, readNavAgent);
    add<MindComponent>(registry, "Mind", writeMind, readMind);
    add<InteractableComponent>(registry, "Interactable", writeInteractable, readInteractable);
    add<FreezableComponent>(registry, "Freezable", writeFreezable, readFreezable);
    add<TweenManager>(registry, "Tween", writeTween, readTween);
}

} // namespace Vestige
