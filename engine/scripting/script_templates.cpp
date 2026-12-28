// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_templates.cpp
/// @brief Factory implementations for pre-built gameplay script templates.
#include "scripting/script_templates.h"

#include "scripting/script_value.h"

namespace Vestige
{

namespace
{

/// @brief Helper: add a property override on the most recently added node.
///
/// Template graphs configure sensible defaults via per-instance property
/// overrides (e.g. Delay's ``Duration``, SetVariable's ``Name``) so the
/// graph works out of the box without relying on the node type's pin
/// default alone — that default is a sentinel; the template needs a real
/// value that makes the pattern self-explanatory.
void setNodeProperty(ScriptGraph& graph, uint32_t nodeId,
                     const std::string& propertyName, ScriptValue value)
{
    if (ScriptNodeDef* node = graph.findNode(nodeId))
    {
        node->properties[propertyName] = std::move(value);
    }
}

/// @brief Makes a PlaySound node play where the script's own entity is.
void playAtOwner(ScriptGraph& graph, uint32_t playSound, float posX, float posY)
{
    const uint32_t position = graph.addNode("GetWorldPosition", posX, posY);
    graph.addConnection(position, "position", playSound, "position");
}

// ---------------------------------------------------------------------------
// Template: Door Opens
// ---------------------------------------------------------------------------
//
//     OnTriggerEnter ─exec─▶ DoOnce ─exec─▶ PlayAnimation("DoorOpen")
//                                      └──▶ PlaySound("door_open.ogg")
//
// Pattern: a physics trigger volume attached to a door opens the door once
// when the player walks in. DoOnce guards against repeated triggers while
// the player stands inside the volume.
ScriptGraph buildDoorTemplate()
{
    ScriptGraph graph;
    graph.name = "DoorOpens";

    uint32_t onEnter = graph.addNode("OnTriggerEnter", 0.0f, 0.0f);
    uint32_t doOnce  = graph.addNode("DoOnce", 220.0f, 0.0f);
    uint32_t playAnim = graph.addNode("PlayAnimation", 440.0f, -80.0f);
    uint32_t playSound = graph.addNode("PlaySound", 440.0f, 80.0f);

    graph.addConnection(onEnter, "Entered", doOnce, "Exec");
    graph.addConnection(doOnce,  "Then",   playAnim,  "Exec");
    graph.addConnection(doOnce,  "Then",   playSound, "Exec");
    playAtOwner(graph, playSound, 220.0f, 160.0f);

    setNodeProperty(graph, playAnim,  "clipName", ScriptValue(std::string("DoorOpen")));
    setNodeProperty(graph, playAnim,  "blendTime", ScriptValue(0.2f));
    setNodeProperty(graph, playSound, "clipPath", ScriptValue(std::string("sounds/door_open.ogg")));
    setNodeProperty(graph, playSound, "volume",   ScriptValue(0.8f));

    return graph;
}

// ---------------------------------------------------------------------------
// Template: Collectible Item
// ---------------------------------------------------------------------------
//
//     OnTriggerEnter ─▶ PlaySound("pickup.ogg") ─▶ SetVariable(score) ─▶ DestroyEntity(self)
//                                 GetVariable(score) ─▶ MathAdd(+ 1) ─▶ Value
//
// Pattern: an overlap volume on a pickup plays a jingle, adds 1 to the
// scene's "score" variable, then removes the pickup from the scene. The
// score belongs to the scene, so it outlives the pickup and every pickup
// adds to the same one.
ScriptGraph buildCollectibleTemplate()
{
    ScriptGraph graph;
    graph.name = "CollectibleItem";

    uint32_t onEnter = graph.addNode("OnTriggerEnter", 0.0f, 0.0f);
    uint32_t playSound = graph.addNode("PlaySound", 220.0f, 0.0f);
    uint32_t setScore  = graph.addNode("SetVariable", 440.0f, 0.0f);
    uint32_t destroy   = graph.addNode("DestroyEntity", 660.0f, 0.0f);
    uint32_t getScore  = graph.addNode("GetVariable", 0.0f, 160.0f);
    uint32_t addOne    = graph.addNode("MathAdd", 220.0f, 160.0f);

    graph.addConnection(onEnter,   "Entered", playSound, "Exec");
    graph.addConnection(playSound, "Then",    setScore,  "Exec");
    graph.addConnection(setScore,  "Then",    destroy,   "Exec");
    graph.addConnection(getScore,  "Value",   addOne,    "A");
    graph.addConnection(addOne,    "Result",  setScore,  "Value");
    playAtOwner(graph, playSound, 0.0f, 320.0f);

    setNodeProperty(graph, playSound, "clipPath", ScriptValue(std::string("sounds/pickup.ogg")));
    setNodeProperty(graph, playSound, "volume",   ScriptValue(1.0f));
    setNodeProperty(graph, addOne,    "B",        ScriptValue(1.0f));
    for (const uint32_t node : {getScore, setScore})
    {
        setNodeProperty(graph, node, "Name",  ScriptValue(std::string("score")));
        setNodeProperty(graph, node, "Scope", ScriptValue(std::string("scene")));
    }

    return graph;
}

// ---------------------------------------------------------------------------
// Template: Damage Zone
// ---------------------------------------------------------------------------
//
//     OnTriggerEnter ─▶ PublishEvent("damage", amount)
//
// Pattern: a volume that publishes a ``damage`` custom event when an
// entity enters. Gameplay subscribers pick up the event and apply their
// own damage logic (no health system yet, so the template stays at the
// event-publishing boundary).
ScriptGraph buildDamageZoneTemplate()
{
    ScriptGraph graph;
    graph.name = "DamageZone";

    uint32_t onEnter = graph.addNode("OnTriggerEnter", 0.0f, 0.0f);
    uint32_t publish = graph.addNode("PublishEvent", 220.0f, 0.0f);

    graph.addConnection(onEnter, "Entered", publish, "Exec");

    setNodeProperty(graph, publish, "name",    ScriptValue(std::string("damage")));
    setNodeProperty(graph, publish, "payload", ScriptValue(10.0f));

    return graph;
}

// ---------------------------------------------------------------------------
// Template: Checkpoint
// ---------------------------------------------------------------------------
//
//     OnTriggerEnter ─▶ DoOnce ─▶ SetVariable(lastCheckpoint = entity) ─▶ PrintToScreen
//
// Pattern: on first entry, record the ID of the entity that entered in the
// scene's "lastCheckpoint" variable, where other scripts can read it until
// the scene closes.
// PrintToScreen gives the designer visual confirmation while iterating;
// they can delete it once the checkpoint UI exists.
ScriptGraph buildCheckpointTemplate()
{
    ScriptGraph graph;
    graph.name = "Checkpoint";

    uint32_t onEnter = graph.addNode("OnTriggerEnter", 0.0f, 0.0f);
    uint32_t doOnce  = graph.addNode("DoOnce", 220.0f, 0.0f);
    uint32_t setVar  = graph.addNode("SetVariable", 440.0f, 0.0f);
    uint32_t print   = graph.addNode("PrintToScreen", 660.0f, 0.0f);

    graph.addConnection(onEnter, "Entered", doOnce, "Exec");
    graph.addConnection(doOnce,  "Then",    setVar, "Exec");
    graph.addConnection(setVar,  "Then",    print,  "Exec");
    // Pipe the Any-typed otherEntity through the SetVariable data pin.
    graph.addConnection(onEnter, "otherEntity", setVar, "Value");

    setNodeProperty(graph, setVar, "Name",    ScriptValue(std::string("lastCheckpoint")));
    setNodeProperty(graph, setVar, "Scope",   ScriptValue(std::string("scene")));
    setNodeProperty(graph, print,  "Message", ScriptValue(std::string("Checkpoint reached.")));

    return graph;
}

// ---------------------------------------------------------------------------
// Template: Dialogue Trigger
// ---------------------------------------------------------------------------
//
//     OnTriggerEnter ─▶ DoOnce ─▶ PublishEvent("dialogue_started", id) ─▶ PrintToScreen
//
// Pattern: first-entry publishes a ``dialogue_started`` event so the UI
// layer can show the prompt, then PrintToScreen leaves an editor-side
// breadcrumb for iteration.
ScriptGraph buildDialogueTemplate()
{
    ScriptGraph graph;
    graph.name = "DialogueTrigger";

    uint32_t onEnter = graph.addNode("OnTriggerEnter", 0.0f, 0.0f);
    uint32_t doOnce  = graph.addNode("DoOnce", 220.0f, 0.0f);
    uint32_t publish = graph.addNode("PublishEvent", 440.0f, 0.0f);
    uint32_t print   = graph.addNode("PrintToScreen", 660.0f, 0.0f);

    graph.addConnection(onEnter, "Entered", doOnce, "Exec");
    graph.addConnection(doOnce,  "Then",    publish, "Exec");
    graph.addConnection(publish, "Then",    print,  "Exec");

    setNodeProperty(graph, publish, "name",    ScriptValue(std::string("dialogue_started")));
    setNodeProperty(graph, publish, "payload", ScriptValue(std::string("greeting")));
    setNodeProperty(graph, print,   "Message", ScriptValue(std::string("[dialogue] greeting")));

    return graph;
}

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

ScriptGraph buildGameplayTemplate(GameplayTemplate which)
{
    switch (which)
    {
    case GameplayTemplate::DOOR_OPENS:        return buildDoorTemplate();
    case GameplayTemplate::COLLECTIBLE_ITEM:  return buildCollectibleTemplate();
    case GameplayTemplate::DAMAGE_ZONE:       return buildDamageZoneTemplate();
    case GameplayTemplate::CHECKPOINT:        return buildCheckpointTemplate();
    case GameplayTemplate::DIALOGUE_TRIGGER:  return buildDialogueTemplate();
    case GameplayTemplate::COUNT:             break;
    }
    return {};
}

const char* gameplayTemplateDisplayName(GameplayTemplate which)
{
    switch (which)
    {
    case GameplayTemplate::DOOR_OPENS:        return "Door Opens";
    case GameplayTemplate::COLLECTIBLE_ITEM:  return "Collectible Item";
    case GameplayTemplate::DAMAGE_ZONE:       return "Damage Zone";
    case GameplayTemplate::CHECKPOINT:        return "Checkpoint";
    case GameplayTemplate::DIALOGUE_TRIGGER:  return "Dialogue Trigger";
    case GameplayTemplate::COUNT:             break;
    }
    return "";
}

const char* gameplayTemplateDescription(GameplayTemplate which)
{
    switch (which)
    {
    case GameplayTemplate::DOOR_OPENS:
        return "On trigger overlap, plays a door-open animation and sound (once).";
    case GameplayTemplate::COLLECTIBLE_ITEM:
        return "On overlap, plays a pickup sound, adds 1 to the scene's score, then destroys self.";
    case GameplayTemplate::DAMAGE_ZONE:
        return "On overlap, publishes a 'damage' event with a configurable amount.";
    case GameplayTemplate::CHECKPOINT:
        return "On first overlap, records who entered in the scene's lastCheckpoint variable.";
    case GameplayTemplate::DIALOGUE_TRIGGER:
        return "On first overlap, publishes a 'dialogue_started' event with a line ID.";
    case GameplayTemplate::COUNT:
        break;
    }
    return "";
}

} // namespace Vestige
