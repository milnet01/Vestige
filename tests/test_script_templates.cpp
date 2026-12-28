// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_script_templates.cpp
/// @brief Tests for the pre-built gameplay script templates (Phase 9E-4).
#include "scripting/script_templates.h"
#include "scripting/node_type_registry.h"
#include "scripting/core_nodes.h"
#include "scripting/event_nodes.h"
#include "scripting/action_nodes.h"
#include "scripting/flow_nodes.h"
#include "scripting/pure_nodes.h"
#include "scripting/script_context.h"
#include "scripting/scripting_system.h"
#include "core/engine.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

using namespace Vestige;

// Each test gets its own registry, populated in SetUp() from the core/event/
// action/flow registration helpers, so we can confirm every template
// references only node types that were actually registered. Lives at
// namespace-scope (not an anonymous namespace) so the extern-C-linkage
// registration helpers declared in the headers resolve correctly.
struct TemplateRegistry : ::testing::Test
{
    void SetUp() override
    {
        registerCoreNodeTypes(m_registry);
        registerEventNodeTypes(m_registry);
        registerActionNodeTypes(m_registry);
        registerFlowNodeTypes(m_registry);
        registerPureNodeTypes(m_registry);
    }

    NodeTypeRegistry m_registry;
};

namespace
{

std::vector<GameplayTemplate> allTemplates()
{
    std::vector<GameplayTemplate> templates;
    for (int i = 0; i < static_cast<int>(GameplayTemplate::COUNT); ++i)
    {
        templates.push_back(static_cast<GameplayTemplate>(i));
    }
    return templates;
}

// Every node typeName in the graph must resolve in the registry, and every
// connection must name a pin that the referenced node type actually owns.
// Both are important — a typo in a template pin name silently fails at
// runtime (the connection just never fires), so catching it in a test is
// the cheapest place to fix it.
void expectGraphIsExecutable(const ScriptGraph& graph,
                             const NodeTypeRegistry& registry)
{
    std::string err;
    ASSERT_TRUE(graph.validate(err)) << err;
    EXPECT_FALSE(graph.nodes.empty());
    EXPECT_FALSE(graph.connections.empty());

    std::set<uint32_t> nodeIds;
    for (const auto& node : graph.nodes)
    {
        const NodeTypeDescriptor* desc = registry.findNode(node.typeName);
        ASSERT_NE(desc, nullptr) << "unknown node type: " << node.typeName;
        EXPECT_TRUE(nodeIds.insert(node.id).second)
            << "duplicate node id in template: " << node.id;
    }

    auto hasPin = [&](const NodeTypeDescriptor& d,
                      const std::string& pinName,
                      bool isOutput)
    {
        const auto& defs = isOutput ? d.outputDefs : d.inputDefs;
        for (const auto& p : defs)
        {
            if (p.name == pinName) return true;
        }
        return false;
    };

    for (const auto& c : graph.connections)
    {
        const ScriptNodeDef* src = graph.findNode(c.sourceNode);
        const ScriptNodeDef* tgt = graph.findNode(c.targetNode);
        ASSERT_NE(src, nullptr);
        ASSERT_NE(tgt, nullptr);

        const NodeTypeDescriptor* srcDesc = registry.findNode(src->typeName);
        const NodeTypeDescriptor* tgtDesc = registry.findNode(tgt->typeName);
        ASSERT_NE(srcDesc, nullptr);
        ASSERT_NE(tgtDesc, nullptr);

        EXPECT_TRUE(hasPin(*srcDesc, c.sourcePin, /*isOutput=*/true))
            << src->typeName << " has no output pin named '" << c.sourcePin << "'";
        EXPECT_TRUE(hasPin(*tgtDesc, c.targetPin, /*isOutput=*/false))
            << tgt->typeName << " has no input pin named '" << c.targetPin << "'";
    }
}

} // namespace

TEST_F(TemplateRegistry, DoorTemplateValidates)
{
    ScriptGraph g = buildGameplayTemplate(GameplayTemplate::DOOR_OPENS);
    EXPECT_EQ(g.name, "DoorOpens");
    expectGraphIsExecutable(g, m_registry);
}

TEST_F(TemplateRegistry, CollectibleTemplateValidates)
{
    ScriptGraph g = buildGameplayTemplate(GameplayTemplate::COLLECTIBLE_ITEM);
    EXPECT_EQ(g.name, "CollectibleItem");
    expectGraphIsExecutable(g, m_registry);
}

TEST_F(TemplateRegistry, DamageZoneTemplateValidates)
{
    ScriptGraph g = buildGameplayTemplate(GameplayTemplate::DAMAGE_ZONE);
    EXPECT_EQ(g.name, "DamageZone");
    expectGraphIsExecutable(g, m_registry);
}

TEST_F(TemplateRegistry, CheckpointTemplateValidates)
{
    ScriptGraph g = buildGameplayTemplate(GameplayTemplate::CHECKPOINT);
    EXPECT_EQ(g.name, "Checkpoint");
    expectGraphIsExecutable(g, m_registry);
}

TEST_F(TemplateRegistry, DialogueTemplateValidates)
{
    ScriptGraph g = buildGameplayTemplate(GameplayTemplate::DIALOGUE_TRIGGER);
    EXPECT_EQ(g.name, "DialogueTrigger");
    expectGraphIsExecutable(g, m_registry);
}

TEST(GameplayTemplateMetadata, DisplayNamesAndDescriptions)
{
    // Every enumerated template should expose a non-empty display name and
    // description. Keeps the enum-to-metadata mapping honest if a new
    // template is added.
    for (const GameplayTemplate t : allTemplates())
    {
        EXPECT_STRNE(gameplayTemplateDisplayName(t), "");
        EXPECT_STRNE(gameplayTemplateDescription(t), "");
    }
}

TEST_F(TemplateRegistry, JsonRoundTripPreservesGraphShape)
{
    ScriptGraph original = buildGameplayTemplate(GameplayTemplate::COLLECTIBLE_ITEM);
    nlohmann::json j = original.toJson();
    ScriptGraph restored = ScriptGraph::fromJson(j);

    EXPECT_EQ(restored.name, original.name);
    EXPECT_EQ(restored.nodes.size(), original.nodes.size());
    EXPECT_EQ(restored.connections.size(), original.connections.size());
    expectGraphIsExecutable(restored, m_registry);
}

TEST_F(TemplateRegistry, AllTemplatesUseTriggerEntryPoint)
{
    // Every gameplay template currently starts from a trigger overlap so
    // designers attach the template to a volume entity. If a future
    // template drops this convention the test should be updated
    // intentionally rather than silently regress.
    for (const GameplayTemplate t : allTemplates())
    {
        ScriptGraph g = buildGameplayTemplate(t);
        bool hasTriggerEnter = false;
        for (const auto& n : g.nodes)
        {
            if (n.typeName == "OnTriggerEnter") { hasTriggerEnter = true; break; }
        }
        EXPECT_TRUE(hasTriggerEnter) << gameplayTemplateDisplayName(t);
    }
}

// --- What the templates do when they run (3D_E-1548, 3D_E-1788) -------------

namespace
{

/// Runs a template on the entity "Prop", which stands at (10, 2, -3) as a child
/// of another entity. `soundPlaces` holds where its sounds played.
struct RunningTemplate
{
    Engine engine;
    Scene* scene = nullptr;
    ScriptingSystem sys;
    std::vector<glm::vec3> soundPlaces;
    uint32_t propId = 0;

    RunningTemplate()
    {
        engine.getSceneManager().attachEventBus(engine.getEventBus());
        engine.getSceneManager().createScene("s");
        engine.getSceneManager().setActiveScene("s");
        scene = engine.getSceneManager().getActiveScene();
        EXPECT_TRUE(sys.initialize(engine));

        NodeTypeDescriptor playSound = *sys.nodeRegistry().findNode("PlaySound");
        playSound.execute = [this](ScriptContext& ctx, const ScriptNodeInstance& node)
        {
            soundPlaces.push_back(ctx.readInputAs<glm::vec3>(node, "position"));
            ctx.triggerOutput(node, "Then");
        };
        sys.nodeRegistry().registerNode(playSound);
    }

    ~RunningTemplate() { sys.shutdown(); }

    /// @a visitor walks into the template's trigger zone.
    void enter(GameplayTemplate which, uint32_t visitor)
    {
        Entity* parent = scene->createEntity("Building");
        parent->transform.position = glm::vec3(10.0f, 0.0f, 0.0f);
        Entity* prop = parent->addChild(std::make_unique<Entity>("Prop"));
        prop->transform.position = glm::vec3(0.0f, 2.0f, -3.0f);
        scene->registerEntityRecursive(prop);
        parent->update(0.0f);
        propId = prop->getId();

        const ScriptGraph graph = buildGameplayTemplate(which);
        ScriptInstance instance;
        instance.initialize(graph, propId);
        Blackboard entityStore;
        sys.registerInstance(instance, &entityStore);
        ASSERT_TRUE(sys.isInstanceActive(&instance)) << graph.name << " does not compile";
        ScriptNodeInstance* zone =
            instance.getNodeInstance(instance.nodesByType("OnTriggerEnter").at(0));
        zone->outputValues[internPin("otherEntity")] = ScriptValue::entityId(visitor);
        sys.triggerOutput(instance, *zone, "Entered");
        sys.unregisterInstance(instance);
    }
};

}  // namespace

TEST(RunningGameplayTemplates, EachPickupAddsToTheScenesScore_1548)
{
    RunningTemplate rig;
    rig.enter(GameplayTemplate::COLLECTIBLE_ITEM, 7);
    EXPECT_FLOAT_EQ(rig.sys.sceneBlackboard().get("score").asFloat(), 1.0f);
    EXPECT_EQ(rig.scene->findEntityById(rig.propId), nullptr);
    rig.enter(GameplayTemplate::COLLECTIBLE_ITEM, 7);
    EXPECT_FLOAT_EQ(rig.sys.sceneBlackboard().get("score").asFloat(), 2.0f);
}

TEST(RunningGameplayTemplates, TheCheckpointIsReadableElsewhere_1548)
{
    RunningTemplate rig;
    rig.enter(GameplayTemplate::CHECKPOINT, 7);
    EXPECT_EQ(rig.sys.sceneBlackboard().get("lastCheckpoint").asEntityId(), 7u);
}

TEST(RunningGameplayTemplates, SoundsPlayWhereTheirEntityIs_1548)
{
    for (const GameplayTemplate which :
         {GameplayTemplate::DOOR_OPENS, GameplayTemplate::COLLECTIBLE_ITEM})
    {
        RunningTemplate rig;
        rig.enter(which, 7);
        EXPECT_EQ(rig.soundPlaces, std::vector<glm::vec3>{glm::vec3(10.0f, 2.0f, -3.0f)})
            << gameplayTemplateDisplayName(which);
    }
}
