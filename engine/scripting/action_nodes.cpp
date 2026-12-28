// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file action_nodes.cpp
/// @brief Side-effectful action nodes — modify entities, physics, audio, etc.
///
/// Action nodes have an "Exec" input and a "Then" output. Their execute
/// function applies the side effect and then triggers "Then" for chaining.
///
/// Entity inputs use the convention: entity ID of 0 means "owner entity"
/// (the entity the ScriptComponent is attached to). Non-zero IDs are looked
/// up in the active scene — if not found, the action is a warning + skip,
/// but execution still continues to the "Then" pin to avoid breaking chains.
#include "scripting/action_nodes.h"
#include "scripting/node_type_registry.h"
#include "scripting/script_context.h"
#include "scripting/script_events.h"
#include "animation/tween.h"
#include "core/logger.h"
#include "core/engine.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "systems/audio_system.h"
#include "systems/destruction_system.h"
#include "systems/dismemberment_system.h"
#include "systems/music_system.h"
#include "systems/ragdoll_system.h"
#include "audio/audio_music.h"
#include "physics/rigid_body.h"

namespace Vestige
{

namespace
{

/// @brief Shared helper: read input pin as entity ID, resolve through context.
Entity* readEntityInput(ScriptContext& ctx, const ScriptNodeInstance& node,
                        const std::string& pinName)
{
    uint32_t id = ctx.readInputAs<uint32_t>(node, pinName);
    return ctx.resolveEntity(id);
}

/// @brief Register a vec3-valued transform setter node. Covers the
/// SetPosition/SetRotation/SetScale pattern where the only thing that
/// varies is the display name, data-pin name, default value, and which
/// Transform member the vec3 is assigned to (audit L3).
void registerTransformVec3Setter(
    NodeTypeRegistry& registry,
    const char* typeName,
    const char* displayName,
    const char* tooltip,
    const char* pinName,
    glm::vec3 defaultValue,
    glm::vec3 Transform::*member)
{
    registry.registerNode({
        typeName, displayName, "Transform", tooltip,
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, pinName, ScriptDataType::VEC3, ScriptValue(defaultValue)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "", false, false,
        [pinName, member](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto value = ctx.readInputAs<glm::vec3>(node, pinName);
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                e->transform.*member = value;
            }
            ctx.triggerOutput(node, "Then");
        }
    });
}

/// @brief Reads how a tween node's tween moves on after its first pass.
TweenPlayback readTweenLoop(const std::string& name)
{
    if (name == "Loop")
    {
        return TweenPlayback::LOOP;
    }
    if (name == "PingPong")
    {
        return TweenPlayback::PING_PONG;
    }
    if (name != "Once")
    {
        Logger::warning("[Script] Tween: unknown loop '" + name + "', plays once");
    }
    return TweenPlayback::ONCE;
}

/// @brief Register a node that moves one part of an entity's transform to a
/// target over time.
void registerTransformTween(NodeTypeRegistry& registry, const char* typeName,
                            const char* displayName, const char* tooltip,
                            glm::vec3 defaultTarget, TransformProperty property)
{
    registry.registerNode({
        typeName, displayName, "Transform", tooltip,
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "target", ScriptDataType::VEC3, ScriptValue(defaultTarget)},
            {PinKind::DATA, "duration", ScriptDataType::FLOAT, ScriptValue(1.0f)},
            {PinKind::DATA, "ease", ScriptDataType::STRING, ScriptValue(std::string("Linear"))},
            {PinKind::DATA, "loop", ScriptDataType::STRING, ScriptValue(std::string("Once"))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "", false, false,
        [property](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                const auto easeName = ctx.readInputAs<std::string>(node, "ease");
                const auto ease = easeTypeFromName(easeName);
                if (!ease)
                {
                    Logger::warning("[Script] Tween: unknown ease '" + easeName
                                    + "', uses Linear");
                }
                auto* tweens = e->getComponent<TweenManager>();
                if (!tweens)
                {
                    tweens = e->addComponent<TweenManager>();
                }
                tweens->tweenTransform(property, ctx.readInputAs<glm::vec3>(node, "target"),
                                       ctx.readInputAs<float>(node, "duration"),
                                       ease.value_or(EaseType::LINEAR),
                                       readTweenLoop(ctx.readInputAs<std::string>(node, "loop")));
            }
            ctx.triggerOutput(node, "Then");
        }
    });
}

/// @brief A diffuse colour shorter than this is dark: it has no direction.
constexpr float MIN_LIGHT_LENGTH = 1e-6f;

/// @brief Lets @a change edit the colour and brightness of the entity's point,
///        spot or directional light (the first it has), then writes them to the
///        light. What a lit light shows now counts; a dark one shows neither,
///        so for that the component's memory does.
template <typename Change>
void changeLightColor(Entity& entity, const Change& change)
{
    const auto apply = [&change](auto& component)
    {
        LightColorMemory& memory = component.colorMemory;
        const float length = glm::length(component.light.diffuse);
        if (length > MIN_LIGHT_LENGTH)
        {
            memory.direction = component.light.diffuse / length;
            memory.brightness = length;
        }
        change(memory);
        component.light.diffuse = memory.direction * memory.brightness.value_or(0.0f);
        component.light.specular = component.light.diffuse;
    };
    if (auto* point = entity.getComponent<PointLightComponent>())
    {
        apply(*point);
    }
    else if (auto* spot = entity.getComponent<SpotLightComponent>())
    {
        apply(*spot);
    }
    else if (auto* directional = entity.getComponent<DirectionalLightComponent>())
    {
        apply(*directional);
    }
}

} // namespace

void registerActionNodeTypes(NodeTypeRegistry& registry)
{
    // -----------------------------------------------------------------------
    // PlaySound — fire-and-forget sound at a world position.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "PlaySound",
        "Play Sound",
        "Audio",
        "Plays a sound at a world position (fire-and-forget)",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "clipPath", ScriptDataType::STRING, ScriptValue(std::string(""))},
            {PinKind::DATA, "position", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
            {PinKind::DATA, "volume", ScriptDataType::FLOAT, ScriptValue(1.0f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto clip = ctx.readInputAs<std::string>(node, "clipPath");
            auto pos = ctx.readInputAs<glm::vec3>(node, "position");
            auto vol = ctx.readInputAs<float>(node, "volume");

            if (!clip.empty() && ctx.engine() != nullptr)
            {
                auto* audioSys = ctx.engine()->getSystemRegistry()
                                    .getSystem<AudioSystem>();
                if (audioSys)  // with no device the caption still shows
                {
                    audioSys->getAudioEngine().playSound(clip, pos, vol);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // PlayDialogue — a spoken line (3D_E-S0021): non-positional, on the
    // Voice bus at Critical priority, so that no other sound takes its
    // place in a full pool: none ranks higher, and among equals only
    // synthesised strikes give way. Its caption comes from the caption map like any played clip, and the
    // Voice bus ducks the music while it plays.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "PlayDialogue",
        "Play Dialogue",
        "Audio",
        "Plays a spoken line on the Voice bus, with its caption",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "clipPath", ScriptDataType::STRING, ScriptValue(std::string(""))},
            {PinKind::DATA, "volume", ScriptDataType::FLOAT, ScriptValue(1.0f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            const auto clip = ctx.readInputAs<std::string>(node, "clipPath");
            const auto vol  = ctx.readInputAs<float>(node, "volume");
            if (!clip.empty() && ctx.engine() != nullptr)
            {
                if (auto* audioSys = ctx.engine()->getSystemRegistry().getSystem<AudioSystem>())
                {
                    audioSys->getAudioEngine().playSound2D(
                        clip, vol, AudioBus::Voice, SoundPriority::Critical);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SetMusicIntensity / PlayMusicStinger — drive the adaptive music
    // (3D_E-S0018). Intensity 0..1 picks the layer mix; silence 0..1 fades
    // it all down. Both are clamped by intensityToLayerWeights.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "SetMusicIntensity",
        "Set Music Intensity",
        "Audio",
        "Sets the adaptive music's intensity (0 calm .. 1 combat) and silence (0..1)",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "intensity", ScriptDataType::FLOAT, ScriptValue(0.5f)},
            {PinKind::DATA, "silence", ScriptDataType::FLOAT, ScriptValue(0.0f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            const auto intensity = ctx.readInputAs<float>(node, "intensity");
            const auto silence   = ctx.readInputAs<float>(node, "silence");
            if (ctx.engine() != nullptr)
            {
                if (auto* music = ctx.engine()->getSystemRegistry().getSystem<MusicSystem>())
                {
                    music->setIntensity(intensity);
                    music->setSilence(silence);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "PlayMusicStinger",
        "Play Music Stinger",
        "Audio",
        "Plays a one-off musical accent over the music after a delay",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "clipPath", ScriptDataType::STRING, ScriptValue(std::string(""))},
            {PinKind::DATA, "delay", ScriptDataType::FLOAT, ScriptValue(0.0f)},
            {PinKind::DATA, "volume", ScriptDataType::FLOAT, ScriptValue(1.0f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            MusicStinger stinger;
            stinger.clipPath     = ctx.readInputAs<std::string>(node, "clipPath");
            stinger.delaySeconds = ctx.readInputAs<float>(node, "delay");
            stinger.volume       = ctx.readInputAs<float>(node, "volume");
            if (!stinger.clipPath.empty() && ctx.engine() != nullptr)
            {
                if (auto* music = ctx.engine()->getSystemRegistry().getSystem<MusicSystem>())
                {
                    music->playStinger(stinger);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SpawnEntity — creates a new empty entity at a world position.
    // A fuller version (loading from a prefab asset) is reserved for the
    // prefab-integration phase.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "SpawnEntity",
        "Spawn Entity",
        "Scene",
        "Creates a new empty entity in the scene at a world position",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "name", ScriptDataType::STRING, ScriptValue(std::string("Spawned"))},
            {PinKind::DATA, "position", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {
            {PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
        },
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto name = ctx.readInputAs<std::string>(node, "name");
            auto pos = ctx.readInputAs<glm::vec3>(node, "position");

            ScriptValue spawnedId = ScriptValue::entityId(0);
            if (auto* scene = ctx.activeScene())
            {
                Entity* e = scene->createEntity(name);
                if (e)
                {
                    e->transform.position = pos;
                    spawnedId = ScriptValue::entityId(e->getId());
                }
            }
            ctx.setOutput(node, "entity", spawnedId);
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // DestroyEntity — removes an entity (and its descendants) from the scene.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "DestroyEntity",
        "Destroy Entity",
        "Scene",
        "Removes an entity (and all descendants) from the scene",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            uint32_t id = ctx.readInputAs<uint32_t>(node, "entity");
            if (id == 0)
            {
                id = ctx.instance().entityId();
            }
            if (auto* scene = ctx.activeScene())
            {
                scene->removeEntity(id);
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SetPosition / SetRotation / SetScale — entity transform edits.
    // All three follow an identical pattern; deduplicated through
    // registerTransformVec3Setter (audit L3).
    // -----------------------------------------------------------------------
    registerTransformVec3Setter(registry, "SetPosition", "Set Position",
        "Sets an entity's local position",
        "position", glm::vec3(0.0f), &Transform::position);
    registerTransformVec3Setter(registry, "SetRotation", "Set Rotation",
        "Sets an entity's local rotation (Euler degrees)",
        "rotation", glm::vec3(0.0f), &Transform::rotation);
    registerTransformVec3Setter(registry, "SetScale", "Set Scale",
        "Sets an entity's local scale",
        "scale", glm::vec3(1.0f), &Transform::scale);

    // -----------------------------------------------------------------------
    // TweenPosition / TweenRotation / TweenScale / StopTweens — the same
    // edits over time, run by the entity's TweenManager.
    // -----------------------------------------------------------------------
    registerTransformTween(registry, "TweenPosition", "Tween Position",
        "Moves an entity to a local position over time. "
        "Ease: Linear, EaseInOutQuad, ...; loop: Once, Loop or PingPong",
        glm::vec3(0.0f), TransformProperty::POSITION);
    registerTransformTween(registry, "TweenRotation", "Tween Rotation",
        "Turns an entity to a local rotation (Euler degrees) over time. "
        "Ease: Linear, EaseInOutQuad, ...; loop: Once, Loop or PingPong",
        glm::vec3(0.0f), TransformProperty::ROTATION);
    registerTransformTween(registry, "TweenScale", "Tween Scale",
        "Resizes an entity to a local scale over time. "
        "Ease: Linear, EaseInOutQuad, ...; loop: Once, Loop or PingPong",
        glm::vec3(1.0f), TransformProperty::SCALE);
    registry.registerNode({
        "StopTweens",
        "Stop Tweens",
        "Transform",
        "Stops an entity's position, rotation and scale tweens where they are",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                if (auto* tweens = e->getComponent<TweenManager>())
                {
                    tweens->cancelTransformTweens();
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // ApplyForce / ApplyImpulse — physics body actions.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "ApplyForce",
        "Apply Force",
        "Physics",
        "Applies a continuous force (Newtons) to an entity's rigid body",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "force", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto force = ctx.readInputAs<glm::vec3>(node, "force");
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                if (auto* rb = e->getComponent<RigidBody>())
                {
                    rb->addForce(force);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "ApplyImpulse",
        "Apply Impulse",
        "Physics",
        "Applies an instant impulse (velocity change) to an entity's rigid body",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "impulse", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto impulse = ctx.readInputAs<glm::vec3>(node, "impulse");
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                if (auto* rb = e->getComponent<RigidBody>())
                {
                    rb->addImpulse(impulse);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "BreakObject",
        "Break Object",
        "Physics",
        "Shatters an entity that has a Breakable component, however strong it is",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "impulse", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            const auto impulse = ctx.readInputAs<glm::vec3>(node, "impulse");
            const Entity* e = readEntityInput(ctx, node, "entity");
            if (e && ctx.engine() != nullptr)
            {
                if (auto* destruction =
                        ctx.engine()->getSystemRegistry().getSystem<DestructionSystem>())
                {
                    destruction->breakEntity(e->getId(), e->getWorldPosition(), impulse);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "GoLimp",
        "Go Limp",
        "Physics",
        "Makes a character that has a Ragdoll component fall, or pushes it when it has",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "impulse", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            const auto impulse = ctx.readInputAs<glm::vec3>(node, "impulse");
            const Entity* e = readEntityInput(ctx, node, "entity");
            if (e && ctx.engine() != nullptr)
            {
                if (auto* ragdolls =
                        ctx.engine()->getSystemRegistry().getSystem<RagdollSystem>())
                {
                    ragdolls->goLimp(e->getId(), e->getWorldPosition(), impulse);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "GetUp",
        "Get Up",
        "Physics",
        "Makes a fallen character that has a Ragdoll component get up",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            const Entity* e = readEntityInput(ctx, node, "entity");
            if (e && ctx.engine() != nullptr)
            {
                if (auto* ragdolls =
                        ctx.engine()->getSystemRegistry().getSystem<RagdollSystem>())
                {
                    ragdolls->getUp(e->getId());
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "SeverLimb",
        "Sever Limb",
        "Physics",
        "Cuts a limb off a character that has a Dismemberable component: a joint name, or LeftUpperArm, Head and so on",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "limb", ScriptDataType::STRING, ScriptValue(std::string("LeftLowerArm"))},
            {PinKind::DATA, "impulse", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            const auto limb = ctx.readInputAs<std::string>(node, "limb");
            const auto impulse = ctx.readInputAs<glm::vec3>(node, "impulse");
            const Entity* e = readEntityInput(ctx, node, "entity");
            if (e && ctx.engine() != nullptr)
            {
                if (auto* dismemberment =
                        ctx.engine()->getSystemRegistry().getSystem<DismembermentSystem>())
                {
                    dismemberment->severLimb(e->getId(), limb, impulse);
                }
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // PlayAnimation — (stub) triggers a named animation clip on an entity.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "PlayAnimation",
        "Play Animation",
        "Animation",
        "(Stub) Plays a named animation clip — animator hookup pending",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "clipName", ScriptDataType::STRING, ScriptValue(std::string(""))},
            {PinKind::DATA, "blendTime", ScriptDataType::FLOAT, ScriptValue(0.2f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            // Not yet wired to the animator: a pass-through that preserves
            // the execution chain.
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SpawnParticles — (stub) emits a preset of particles at a position.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "SpawnParticles",
        "Spawn Particles",
        "VFX",
        "(Stub) Spawns a particle burst at a position — preset hookup pending",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "preset", ScriptDataType::STRING, ScriptValue(std::string("spark"))},
            {PinKind::DATA, "position", ScriptDataType::VEC3, ScriptValue(glm::vec3(0.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            // Not yet wired to the particle presets.
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SetMaterial — (stub) swaps a MeshRenderer's material by path.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "SetMaterial",
        "Set Material",
        "Rendering",
        "(Stub) Replaces an entity's material — material library hookup pending",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "materialPath", ScriptDataType::STRING, ScriptValue(std::string(""))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            // Not yet wired to the MaterialLibrary.
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SetVisibility — show/hide an entity.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "SetVisibility",
        "Set Visibility",
        "Rendering",
        "Shows or hides an entity (entity still updates, just not rendered)",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "visible", ScriptDataType::BOOL, ScriptValue(true)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            bool visible = ctx.readInputAs<bool>(node, "visible");
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                e->setVisible(visible);
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // SetLightColor / SetLightIntensity — edit attached light components.
    // Checks point, spot, and directional light components in that order.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "SetLightColor",
        "Set Light Color",
        "Lighting",
        "Sets the color of an entity's point/spot/directional light and keeps its brightness, "
        "which Set Light Intensity changes. Black turns the light off until another color is set",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "color", ScriptDataType::COLOR, ScriptValue(glm::vec4(1.0f))},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto col4 = ctx.readInputAs<glm::vec4>(node, "color");
            glm::vec3 col(col4.r, col4.g, col4.b);

            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                // The new colour keeps the light's brightness, whatever its own
                // length. A light that never had one takes the colour whole.
                changeLightColor(*e, [&col](LightColorMemory& memory)
                {
                    const float length = glm::length(col);
                    if (length > MIN_LIGHT_LENGTH)
                    {
                        memory.direction = col / length;
                        memory.brightness = memory.brightness.value_or(length);
                    }
                    else
                    {
                        memory.direction = glm::vec3(0.0f);
                    }
                });
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    registry.registerNode({
        "SetLightIntensity",
        "Set Light Intensity",
        "Lighting",
        "Sets the brightness of an entity's point/spot/directional light and keeps its color, "
        "which Set Light Color changes. A light set to black stays off",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "entity", ScriptDataType::ENTITY, ScriptValue::entityId(0)},
            {PinKind::DATA, "intensity", ScriptDataType::FLOAT, ScriptValue(1.0f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            float intensity = ctx.readInputAs<float>(node, "intensity");
            if (Entity* e = readEntityInput(ctx, node, "entity"))
            {
                changeLightColor(*e, [intensity](LightColorMemory& memory)
                {
                    memory.brightness = intensity;
                });
            }
            ctx.triggerOutput(node, "Then");
        }
    });

    // -----------------------------------------------------------------------
    // PublishEvent — fire a ScriptCustomEvent via the engine EventBus so
    // OnCustomEvent nodes in the same or other scripts receive it.
    // -----------------------------------------------------------------------
    registry.registerNode({
        "PublishEvent",
        "Publish Event",
        "Events",
        "Publishes a named custom event with an optional payload value",
        {
            {PinKind::EXECUTION, "Exec", ScriptDataType::BOOL, {}},
            {PinKind::DATA, "name", ScriptDataType::STRING, ScriptValue(std::string("CustomEvent"))},
            {PinKind::DATA, "payload", ScriptDataType::ANY, ScriptValue(0.0f)},
        },
        {{PinKind::EXECUTION, "Then", ScriptDataType::BOOL, {}}},
        "",
        false, false,
        [](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            auto name = ctx.readInputAs<std::string>(node, "name");
            auto payload = ctx.readInput(node, "payload");

            if (ctx.engine() != nullptr)
            {
                ScriptCustomEvent event(name, payload);
                ctx.engine()->getEventBus().publish(event);
            }
            ctx.triggerOutput(node, "Then");
        }
    });
}

} // namespace Vestige
