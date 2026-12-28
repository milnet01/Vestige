// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_script_variable_scopes.cpp
/// @brief 3D_E-1083 — a script variable is shared as widely as its scope says.
///        Every scope but Flow used to live in the one script's own store, and
///        the default of a variable with a wider scope was dropped.

#include "core/engine.h"
#include "scene/scene.h"
#include "scripting/node_type_registry.h"
#include "scripting/pin_id.h"
#include "scripting/script_compiler.h"
#include "scripting/script_component.h"
#include "scripting/script_context.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "scripting/scripting_system.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>

using namespace Vestige;

namespace
{

/// A script that sets "score" when its set node runs and reads it when its
/// get node runs, both in the scope given.
struct ScoreScript
{
    ScriptGraph graph;
    uint32_t setNode = 0;
    uint32_t getNode = 0;
    ScriptInstance instance;

    ScoreScript(const std::string& scope, int value, uint32_t entityId)
    {
        setNode = graph.addNode("SetVariable");
        getNode = graph.addNode("GetVariable");
        for (const uint32_t id : {setNode, getNode})
        {
            graph.findNode(id)->properties["Name"] = ScriptValue(std::string("score"));
            if (!scope.empty())
            {
                graph.findNode(id)->properties["Scope"] = ScriptValue(scope);
            }
        }
        graph.findNode(setNode)->properties["Value"] = ScriptValue(value);
        m_entityId = entityId;
    }

    ~ScoreScript()
    {
        if (m_sys)
        {
            m_sys->unregisterInstance(instance);
        }
    }

    void start(ScriptingSystem& sys, Blackboard* entityBlackboard = nullptr)
    {
        m_sys = &sys;
        instance.initialize(graph, m_entityId);
        sys.registerInstance(instance, entityBlackboard);
    }

    void set(ScriptingSystem& sys) { sys.fireEvent(instance, setNode); }

    int read(ScriptingSystem& sys)
    {
        sys.fireEvent(instance, getNode);
        return instance.getNodeInstance(getNode)->outputValues[internPin("Value")].asInt();
    }

private:
    uint32_t m_entityId = 0;
    ScriptingSystem* m_sys = nullptr;
};

VariableDef declare(const std::string& name, VariableScope scope, ScriptValue value)
{
    VariableDef def;
    def.name = name;
    def.scope = scope;
    def.dataType = ScriptDataType::INT;
    def.defaultValue = std::move(value);
    return def;
}

class ScriptVariableScopes : public ::testing::Test
{
protected:
    void SetUp() override { ASSERT_TRUE(m_sys.initialize(m_engine)); }
    void TearDown() override { m_sys.shutdown(); }

    bool warnsAbout(const ScriptGraph& graph, const std::string& text)
    {
        const auto result = ScriptGraphCompiler::compile(graph, m_sys.nodeRegistry());
        return std::any_of(result.diagnostics.begin(), result.diagnostics.end(),
            [&](const CompileDiagnostic& d)
            {
                return d.severity == CompileSeverity::WARNING
                    && d.message.find(text) != std::string::npos;
            });
    }

    Engine m_engine;
    ScriptingSystem m_sys;
};

} // namespace

TEST_F(ScriptVariableScopes, SceneVariableIsSharedUntilTheSceneGoes_1083)
{
    ScoreScript writer("scene", 5, 1);
    ScoreScript reader("scene", 0, 2);
    writer.start(m_sys);
    reader.start(m_sys);

    writer.set(m_sys);
    EXPECT_EQ(reader.read(m_sys), 5);

    Scene scene;
    m_sys.onSceneUnload(scene);
    reader.start(m_sys);
    EXPECT_EQ(reader.read(m_sys), 0);
}

TEST_F(ScriptVariableScopes, ApplicationVariableOutlivesTheScene_1083)
{
    ScoreScript writer("application", 7, 1);
    writer.start(m_sys);
    writer.set(m_sys);
    Scene scene;
    m_sys.onSceneUnload(scene);

    ScoreScript reader("application", 0, 2);
    reader.start(m_sys);
    EXPECT_EQ(reader.read(m_sys), 7);

    ScoreScript sameNameInTheScene("scene", 0, 2);
    sameNameInTheScene.start(m_sys);
    EXPECT_EQ(sameNameInTheScene.read(m_sys), 0);
}

TEST_F(ScriptVariableScopes, EntityVariableIsSharedByTheScriptsOfOneEntity_1083)
{
    ScriptComponent first;
    ScriptComponent second;
    ScoreScript writer("entity", 3, 1);
    ScoreScript sameEntity("entity", 0, 1);
    ScoreScript otherEntity("entity", 0, 2);
    writer.start(m_sys, &first.entityBlackboard());
    sameEntity.start(m_sys, &first.entityBlackboard());
    otherEntity.start(m_sys, &second.entityBlackboard());

    writer.set(m_sys);
    EXPECT_EQ(sameEntity.read(m_sys), 3);
    EXPECT_EQ(otherEntity.read(m_sys), 0);
}

// Graphs saved before the Scope pin have none, and stay as private as they were.
TEST_F(ScriptVariableScopes, AGraphWithoutAScopeKeepsItsVariablesToItself_1083)
{
    ScoreScript writer("", 5, 1);
    ScoreScript reader("", 0, 2);
    writer.start(m_sys);
    reader.start(m_sys);

    writer.set(m_sys);
    EXPECT_EQ(writer.read(m_sys), 5);
    EXPECT_EQ(reader.read(m_sys), 0);
    EXPECT_FALSE(m_sys.sceneBlackboard().has("score"));
}

TEST_F(ScriptVariableScopes, ALoadedDefaultStartsASharedVariableAndNeverResetsIt_1083)
{
    ScoreScript first("scene", 20, 1);
    first.graph.variables.push_back(declare("score", VariableScope::SCENE, ScriptValue(10)));
    first.graph = ScriptGraph::fromJson(first.graph.toJson());
    ScoreScript second("scene", 0, 2);
    second.graph.variables = first.graph.variables;

    first.start(m_sys);
    EXPECT_EQ(first.read(m_sys), 10);
    first.set(m_sys);
    second.start(m_sys);
    EXPECT_EQ(second.read(m_sys), 20);
}

TEST_F(ScriptVariableScopes, AFlowVariableStartsAtItsDefaultInEveryRun_1083)
{
    ScoreScript script("flow", 9, 1);
    script.graph.variables.push_back(declare("score", VariableScope::FLOW, ScriptValue(4)));
    script.start(m_sys);

    script.set(m_sys);
    EXPECT_EQ(script.read(m_sys), 4);
}

TEST_F(ScriptVariableScopes, HasVariableAndWaitForConditionLookInTheirScope_1083)
{
    ScriptGraph graph;
    const uint32_t has = graph.addNode("HasVariable");
    graph.findNode(has)->properties["Name"] = ScriptValue(std::string("doorOpen"));
    graph.findNode(has)->properties["Scope"] = ScriptValue(std::string("scene"));
    const uint32_t wait = graph.addNode("WaitForCondition");
    graph.findNode(wait)->properties["VarName"] = ScriptValue(std::string("doorOpen"));
    graph.findNode(wait)->properties["Scope"] = ScriptValue(std::string("scene"));
    ScriptInstance instance;
    instance.initialize(graph, 1);
    m_sys.registerInstance(instance);
    const auto exists = [&]
    {
        m_sys.fireEvent(instance, has);
        return instance.getNodeInstance(has)->outputValues[internPin("Exists")].asBool();
    };

    EXPECT_FALSE(exists());
    m_sys.fireEvent(instance, wait);
    m_sys.update(0.016f);
    EXPECT_EQ(instance.pendingActions().size(), 1u);

    m_sys.sceneBlackboard().set("doorOpen", ScriptValue(true));
    EXPECT_TRUE(exists());
    m_sys.update(0.016f);
    EXPECT_TRUE(instance.pendingActions().empty());
    m_sys.unregisterInstance(instance);
}

TEST_F(ScriptVariableScopes, AScopeThatWillNotDoWhatItSaysIsReported_1083)
{
    ScoreScript plain("scene", 0, 1);
    EXPECT_FALSE(warnsAbout(plain.graph, "scope"));

    ScoreScript misspelt("Scene", 0, 1);
    EXPECT_TRUE(warnsAbout(misspelt.graph, "unknown variable scope 'Scene'"));

    ScoreScript saved("saved", 0, 1);
    EXPECT_TRUE(warnsAbout(saved.graph, "not kept"));

    ScriptGraph declared;
    declared.variables.push_back(declare("best", VariableScope::SAVED, ScriptValue(1)));
    EXPECT_TRUE(warnsAbout(declared, "'best'"));
}
