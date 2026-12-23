// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file interaction_system.cpp
/// @brief InteractionSystem implementation.
#include "systems/interaction_system.h"

#include "core/engine.h"
#include "core/system_registry.h"
#include "physics/physics_character_controller.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "renderer/camera.h"
#include "scene/entity.h"
#include "scene/freezable_component.h"
#include "scene/interactable_component.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/character_system.h"
#include "systems/ui_system.h"
#include "ui/ui_interaction_prompt.h"
#include "utils/aabb.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Vestige
{

namespace
{

/// String-table keys for what the prompts offer.
const std::string kVerbDrop     = "ui.prompt.verb.drop";
const std::string kVerbThrow    = "ui.prompt.verb.throw";
const std::string kVerbFreeze   = "ui.prompt.verb.freeze";
const std::string kVerbUnfreeze = "ui.prompt.verb.unfreeze";

/// Pixels the lower prompt sits below the upper one.
constexpr float kPromptLineHeight = 28.0f;

/// The binding a prompt names: the first slot the player has filled.
const InputBinding& shownBinding(const InputAction& action)
{
    if (action.primary.isBound())
    {
        return action.primary;
    }
    return action.secondary.isBound() ? action.secondary : action.gamepad;
}

} // namespace

void addInteractionActions(InputActionMap& map)
{
    const auto add = [&map](const char* id, const char* label, int key, int gamepadButton)
    {
        InputAction action;
        action.id = id;
        action.label = label;
        action.category = "Interaction";
        action.primary = InputBinding::scancode(glfwGetKeyScancode(key));
        action.gamepad = InputBinding::gamepad(gamepadButton);
        map.addAction(action);
    };
    add(InteractionActions::GRAB,   "Grab / drop object",        GLFW_KEY_R, GLFW_GAMEPAD_BUTTON_X);
    add(InteractionActions::THROW,  "Throw held object",         GLFW_KEY_T, GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
    add(InteractionActions::FREEZE, "Freeze / unfreeze object",  GLFW_KEY_X, GLFW_GAMEPAD_BUTTON_Y);
}

bool InteractionSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    SystemRegistry& registry = engine.getSystemRegistry();
    if (auto* characterSystem = registry.getSystem<CharacterSystem>())
    {
        m_character = &characterSystem->getPhysicsCharController();
    }
    if (auto* ui = registry.getSystem<UISystem>())
    {
        const auto addPrompt = [ui](float yOffset)
        {
            auto prompt = std::make_unique<UIInteractionPrompt>();
            UIInteractionPrompt* raw = prompt.get();
            raw->visible = false;
            raw->screenOffset.y += yOffset;
            raw->textRenderer = ui->getTextRenderer();
            ui->getWorldCanvas().addElement(std::move(prompt));
            return raw;
        };
        m_upperPrompt = addPrompt(0.0f);
        m_lowerPrompt = addPrompt(kPromptLineHeight);
    }
    m_stasis.setPhysicsWorld(&engine.getPhysicsWorld());
    m_playbackGate.attach(engine.getEventBus(), [this](bool) { letGoOfEverything(); });
    return true;
}

void InteractionSystem::shutdown()
{
    m_playbackGate.detach();
    // The UI system may be gone already, and the prompts with it.
    m_upperPrompt = nullptr;
    m_lowerPrompt = nullptr;
    letGoOfEverything();
    m_stasis.setPhysicsWorld(nullptr);
    m_player = {};
    m_character = nullptr;
    m_engine = nullptr;
}

void InteractionSystem::onSceneUnload(Scene& /*scene*/)
{
    letGoOfEverything();
}

void InteractionSystem::letGoOfEverything()
{
    m_grab.reset();
    m_stasis.releaseAll();
    updatePassThrough();
    hidePrompts();
}

void InteractionSystem::update(float deltaTime)
{
    if (!m_playbackGate.playing() || m_engine == nullptr || m_player.camera == nullptr)
    {
        return;
    }
    PhysicsWorld& world = m_engine->getPhysicsWorld();
    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (scene == nullptr || !world.isInitialized())
    {
        return;
    }

    m_stasis.update(deltaTime);
    m_grab.update(world, *m_player.camera, *scene, deltaTime);
    const bool hasControl = m_player.hasControl();
    handleActions(world, *scene, hasControl);
    updatePassThrough();
    updatePrompts(world, hasControl);
}

bool InteractionSystem::wasPressed(const char* actionId, bool& wasDown) const
{
    const bool isDown = isActionDown(*m_player.bindings, actionId, m_player.isBindingDown);
    const bool pressed = isDown && !wasDown;
    wasDown = isDown;
    return pressed;
}

void InteractionSystem::handleActions(PhysicsWorld& world, Scene& scene, bool hasControl)
{
    // Read every key each frame, so one held down in a menu does not fire
    // when the menu closes.
    const bool grabPressed = wasPressed(InteractionActions::GRAB, m_wasGrabDown);
    const bool throwPressed = wasPressed(InteractionActions::THROW, m_wasThrowDown);
    const bool freezePressed = wasPressed(InteractionActions::FREEZE, m_wasFreezeDown);
    if (!hasControl)
    {
        return;
    }

    if (grabPressed)
    {
        if (m_grab.isHolding())
        {
            m_grab.release(world);
        }
        else if (m_grab.tryGrab(world, *m_player.camera, scene))
        {
            // Back to normal time: a frozen object cannot be carried, and a
            // slowed one would shoot off when its time ran out.
            m_stasis.releaseStasis(m_grab.getHeldBodyId().GetIndexAndSequenceNumber());
        }
    }
    else if (throwPressed)
    {
        m_grab.throwObject(world, m_player.camera->getFront());
    }
    else if (freezePressed)
    {
        toggleFreeze();
    }
}

const FreezableComponent* InteractionSystem::findFreezeTarget(uint32_t& outBodyId) const
{
    if (m_grab.isHolding())
    {
        return nullptr;
    }
    const Entity* entity = m_grab.getRayHitEntity();
    const auto* freezable = entity ? entity->getComponent<FreezableComponent>() : nullptr;
    const auto* body = entity ? entity->getComponent<RigidBody>() : nullptr;
    if (!freezable || !freezable->isEnabled() || !body
        || body->motionType != BodyMotionType::DYNAMIC)
    {
        return nullptr;
    }
    outBodyId = body->getBodyId().GetIndexAndSequenceNumber();
    return freezable;
}

void InteractionSystem::toggleFreeze()
{
    uint32_t bodyId = 0;
    const FreezableComponent* freezable = findFreezeTarget(bodyId);
    if (freezable == nullptr)
    {
        return;
    }
    if (m_stasis.isInStasis(bodyId))
    {
        m_stasis.releaseStasis(bodyId);
    }
    else
    {
        m_stasis.applyStasis(bodyId, freezable->duration, freezable->timeScale);
    }
}

void InteractionSystem::updatePassThrough()
{
    if (const Entity* held = m_grab.getHeldEntity())
    {
        m_passThroughEntityId = held->getId();
    }
    if (m_character == nullptr)
    {
        return;
    }
    if (m_grab.isHolding())
    {
        m_passThroughBody = m_grab.getHeldBodyId();
    }
    else if (!m_passThroughBody.IsInvalid() && !m_character->isTouchingBounds(m_passThroughBody))
    {
        m_passThroughBody = JPH::BodyID();
    }
    m_character->setIgnoredBody(m_passThroughBody);
}

void InteractionSystem::collectPlayerColliders(Scene& scene, const AABB& playerBounds,
                                               std::vector<AABB>& colliders)
{
    if (m_passThroughEntityId != 0 && !m_grab.isHolding())
    {
        // Let go of. The test is against the very boxes the controller would
        // collide with: they can be larger than the physics body.
        const Entity* dropped = scene.findEntityById(m_passThroughEntityId);
        colliders.clear();
        if (dropped != nullptr)
        {
            scene.collectEntityColliders(*dropped, colliders);
        }
        const bool isTouching = std::any_of(colliders.begin(), colliders.end(),
            [&playerBounds](const AABB& box) { return playerBounds.intersects(box); });
        if (!isTouching)
        {
            m_passThroughEntityId = 0;
        }
    }
    scene.collectColliders(colliders, m_passThroughEntityId);
}

void InteractionSystem::updatePrompts(const PhysicsWorld& world, bool hasControl)
{
    hidePrompts();
    if (m_upperPrompt == nullptr || !hasControl)
    {
        return;
    }

    if (m_grab.isHolding())
    {
        const glm::vec3 position = world.getBodyPosition(m_grab.getHeldBodyId());
        showPrompt(*m_upperPrompt, position, InteractionActions::GRAB, kVerbDrop);
        showPrompt(*m_lowerPrompt, position, InteractionActions::THROW, kVerbThrow);
        return;
    }

    if (const Entity* grabbable = m_grab.getLookedAtEntity())
    {
        const auto* body = grabbable->getComponent<RigidBody>();
        const auto* interactable = grabbable->getComponent<InteractableComponent>();
        showPrompt(*m_upperPrompt, world.getBodyPosition(body->getBodyId()),
                   InteractionActions::GRAB, interactable->promptText);
    }
    uint32_t bodyId = 0;
    if (findFreezeTarget(bodyId))
    {
        showPrompt(*m_lowerPrompt, world.getBodyPosition(JPH::BodyID(bodyId)),
                   InteractionActions::FREEZE,
                   m_stasis.isInStasis(bodyId) ? kVerbUnfreeze : kVerbFreeze);
    }
}

void InteractionSystem::showPrompt(UIInteractionPrompt& prompt, const glm::vec3& position,
                                   const char* actionId, const std::string& verb) const
{
    const InputAction* action = m_player.bindings->findAction(actionId);
    if (verb.empty() || action == nullptr)
    {
        return;
    }
    prompt.camera = m_player.camera;
    prompt.worldPosition = position;
    prompt.actionVerb = verb;
    prompt.keyLabel = bindingDisplayLabel(shownBinding(*action));
    // Shown only for what is within reach, so never faded by distance.
    prompt.fadeNear = m_grab.maxLookDistance * 2.0f;
    prompt.fadeFar = prompt.fadeNear + 1.0f;
    prompt.visible = true;
}

void InteractionSystem::hidePrompts()
{
    if (m_upperPrompt != nullptr)
    {
        m_upperPrompt->visible = false;
        m_lowerPrompt->visible = false;
    }
}

} // namespace Vestige
