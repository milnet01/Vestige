// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_node_library.cpp
/// @brief Unit tests for the scripting node library (core/event/action/pure/flow/latent).
#include "scripting/node_type_registry.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "scripting/script_context.h"
#include "scripting/script_value.h"
#include "scripting/core_nodes.h"
#include "scripting/event_nodes.h"
#include "scripting/action_nodes.h"
#include "scripting/pure_nodes.h"
#include "scripting/flow_nodes.h"
#include "scripting/latent_nodes.h"
#include "core/engine.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "core/logger.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

/// @brief Fixture that registers every node category for Phase 9E-2 tests.
/// Most tests use a fake "dummy engine" pointer — node implementations guard
/// access to engine/scene where relevant.
class NodeLibraryTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        registerCoreNodeTypes(m_registry);
        registerEventNodeTypes(m_registry);
        registerActionNodeTypes(m_registry);
        registerPureNodeTypes(m_registry);
        registerFlowNodeTypes(m_registry);
        registerLatentNodeTypes(m_registry);
    }

    NodeTypeRegistry m_registry;
};

namespace
{

/// @brief Convenience helper for building a single-node test graph.
struct PureNodeFixture
{
    ScriptGraph graph;
    ScriptInstance instance;
    uint32_t addNode(const std::string& typeName)
    {
        return graph.addNode(typeName);
    }

    void setProp(uint32_t nodeId, const std::string& pin, const ScriptValue& v)
    {
        graph.findNode(nodeId)->properties[pin] = v;
    }

    void initialize()
    {
        instance.initialize(graph, 1);
    }

    /// @brief Read a float output pin of an executed node, collapsing the
    /// getNodeInstance/outputValues/internPin/asFloat chain the math tests
    /// would otherwise repeat verbatim.
    float getOutputFloat(uint32_t nodeId, const char* pin = "Result")
    {
        return instance.getNodeInstance(nodeId)
                   ->outputValues[internPin(pin)].asFloat();
    }
};

} // namespace

TEST_F(NodeLibraryTest, RegistersExpectedEventNodes)
{
    const char* expected[] = {
        "OnKeyPressed", "OnKeyReleased", "OnMouseButton",
        "OnSceneLoaded", "OnWeatherChanged", "OnCustomEvent",
        "OnTriggerEnter", "OnTriggerExit",
        "OnCollisionEnter", "OnCollisionExit",
        "OnAudioFinished", "OnVariableChanged"
    };
    for (const char* name : expected)
    {
        EXPECT_TRUE(m_registry.hasNode(name)) << "Missing: " << name;
    }
}

TEST_F(NodeLibraryTest, RegistersExpectedActionNodes)
{
    const char* expected[] = {
        "PlaySound", "SpawnEntity", "DestroyEntity",
        "SetPosition", "SetRotation", "SetScale",
        "TweenPosition", "TweenRotation", "TweenScale", "StopTweens",
        "ApplyForce", "ApplyImpulse", "BreakObject", "GoLimp", "GetUp", "SeverLimb",
        "PlayAnimation", "SpawnParticles",
        "SetMaterial", "SetVisibility",
        "SetLightColor", "SetLightIntensity",
        "PublishEvent", "SetMusicIntensity", "PlayMusicStinger", "PlayDialogue"
    };
    for (const char* name : expected)
    {
        EXPECT_TRUE(m_registry.hasNode(name)) << "Missing: " << name;
    }
}

TEST_F(NodeLibraryTest, RegistersExpectedPureNodes)
{
    const char* expected[] = {
        "GetPosition", "GetWorldPosition", "GetRotation", "FindEntityByName",
        "MathAdd", "MathSub", "MathMul", "MathDiv",
        "MathClamp", "MathLerp",
        "GetDistance", "VectorNormalize", "DotProduct", "CrossProduct",
        "BoolAnd", "BoolOr", "BoolNot",
        "CompareEqual", "CompareLess", "CompareGreater",
        "ToString", "HasVariable", "Raycast"
    };
    for (const char* name : expected)
    {
        EXPECT_TRUE(m_registry.hasNode(name)) << "Missing: " << name;
    }
}

TEST_F(NodeLibraryTest, RegistersExpectedFlowNodes)
{
    const char* expected[] = {
        "SwitchInt", "SwitchString", "ForLoop", "WhileLoop",
        "Gate", "DoOnce", "FlipFlop"
    };
    for (const char* name : expected)
    {
        EXPECT_TRUE(m_registry.hasNode(name)) << "Missing: " << name;
    }
}

TEST_F(NodeLibraryTest, RegistersExpectedLatentNodes)
{
    const char* expected[] = {
        "WaitForEvent", "WaitForCondition", "Timeline", "MoveTo"
    };
    for (const char* name : expected)
    {
        const NodeTypeDescriptor* desc = m_registry.findNode(name);
        ASSERT_NE(desc, nullptr) << "Missing: " << name;
        EXPECT_TRUE(desc->isLatent) << name << " should be marked latent";
    }
}

TEST_F(NodeLibraryTest, EventNodesHaveCorrectEventTypeNames)
{
    struct Expect { const char* node; const char* eventType; };
    Expect cases[] = {
        {"OnKeyPressed", "KeyPressedEvent"},
        {"OnKeyReleased", "KeyReleasedEvent"},
        {"OnMouseButton", "MouseButtonPressedEvent"},
        {"OnSceneLoaded", "SceneLoadedEvent"},
        {"OnWeatherChanged", "WeatherChangedEvent"},
        {"OnCustomEvent", "ScriptCustomEvent"},
    };
    for (const auto& c : cases)
    {
        const NodeTypeDescriptor* desc = m_registry.findNode(c.node);
        ASSERT_NE(desc, nullptr) << c.node;
        EXPECT_EQ(desc->eventTypeName, c.eventType) << c.node;
    }
}

TEST_F(NodeLibraryTest, PureNodesAreMarkedPure)
{
    const char* expected[] = {
        "MathAdd", "MathClamp", "BoolAnd", "CompareEqual",
        "DotProduct", "GetDistance", "ToString", "GetPosition",
        "VectorNormalize", "HasVariable"
    };
    for (const char* name : expected)
    {
        const NodeTypeDescriptor* desc = m_registry.findNode(name);
        ASSERT_NE(desc, nullptr) << name;
        EXPECT_TRUE(desc->isPure) << name << " should be pure";
    }
}

TEST_F(NodeLibraryTest, MathAddComputesSum)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathAdd");
    f.setProp(id, "A", ScriptValue(2.0f));
    f.setProp(id, "B", ScriptValue(3.5f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);

    auto* inst = f.instance.getNodeInstance(id);
    ASSERT_NE(inst, nullptr);
    EXPECT_FLOAT_EQ(inst->outputValues[internPin("Result")].asFloat(), 5.5f);
}

TEST_F(NodeLibraryTest, MathSubComputesDifference)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathSub");
    f.setProp(id, "A", ScriptValue(10.0f));
    f.setProp(id, "B", ScriptValue(4.0f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 6.0f);
}

TEST_F(NodeLibraryTest, MathDivGuardsAgainstZero)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathDiv");
    f.setProp(id, "A", ScriptValue(10.0f));
    f.setProp(id, "B", ScriptValue(0.0f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 0.0f);
}

TEST_F(NodeLibraryTest, MathDivExactZeroPolicyMatchesSafeDiv_Sc5)
{
    // Phase 10.9 Slice 14 Sc5 — divisors below 1e-9 but not exactly zero
    // used to be classified as div-by-zero by MathDiv (returning 0)
    // while ExpressionEvaluator + codegen_cpp + codegen_glsl all
    // computed `a / b`. The policy is now exact-zero only across the
    // four sites, so a tiny finite divisor goes through the real
    // division path.
    PureNodeFixture f;
    uint32_t id = f.addNode("MathDiv");
    f.setProp(id, "A", ScriptValue(1.0f));
    // 1e-12 is well below the old 1e-9 cliff but is a perfectly valid
    // finite divisor — the result is 1e12, which is finite.
    f.setProp(id, "B", ScriptValue(1e-12f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry, nullptr);
    ctx.executeNode(id);

    const float r = f.getOutputFloat(id);
    EXPECT_GT(r, 1e11f) << "tiny finite divisor must take the real "
                           "division path, not the zero short-circuit";
}

TEST_F(NodeLibraryTest, MathDivProjectsInfiniteResultsToZero_Sc5)
{
    // The non-finite isfinite() guard added alongside the exact-zero
    // policy is the belt-and-braces. If `a / b` were ever to overflow
    // to inf (denormalised inputs in principle), Sc5 contracts that
    // the result is projected to 0 in keeping with SafeMath's
    // "degenerate math goes to 0" convention.
    PureNodeFixture f;
    uint32_t id = f.addNode("MathDiv");
    f.setProp(id, "A", ScriptValue(std::numeric_limits<float>::max()));
    f.setProp(id, "B", ScriptValue(std::numeric_limits<float>::min()));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry, nullptr);
    ctx.executeNode(id);

    const float r = f.getOutputFloat(id);
    EXPECT_FLOAT_EQ(r, 0.0f);
}

TEST_F(NodeLibraryTest, MathClampClampsToRange)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathClamp");
    f.setProp(id, "Value", ScriptValue(15.0f));
    f.setProp(id, "Min", ScriptValue(0.0f));
    f.setProp(id, "Max", ScriptValue(10.0f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 10.0f);
}

TEST_F(NodeLibraryTest, MathLerpInterpolates)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathLerp");
    f.setProp(id, "A", ScriptValue(0.0f));
    f.setProp(id, "B", ScriptValue(100.0f));
    f.setProp(id, "Alpha", ScriptValue(0.25f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 25.0f);
}

TEST_F(NodeLibraryTest, GetDistanceComputesEuclidean)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("GetDistance");
    f.setProp(id, "A", ScriptValue(glm::vec3(0.0f, 0.0f, 0.0f)));
    f.setProp(id, "B", ScriptValue(glm::vec3(3.0f, 4.0f, 0.0f)));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id, "Distance"), 5.0f);
}

TEST_F(NodeLibraryTest, VectorNormalizeProducesUnit)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("VectorNormalize");
    f.setProp(id, "V", ScriptValue(glm::vec3(3.0f, 0.0f, 4.0f)));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    auto v = f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asVec3();
    EXPECT_NEAR(glm::length(v), 1.0f, 1e-5f);
}

TEST_F(NodeLibraryTest, BoolAndOrNotTruthTable)
{
    // AND
    {
        PureNodeFixture f;
        uint32_t id = f.addNode("BoolAnd");
        f.setProp(id, "A", ScriptValue(true));
        f.setProp(id, "B", ScriptValue(false));
        f.initialize();
        ScriptContext ctx(f.instance, m_registry,
                          nullptr);
        ctx.executeNode(id);
        EXPECT_FALSE(f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asBool());
    }
    // OR
    {
        PureNodeFixture f;
        uint32_t id = f.addNode("BoolOr");
        f.setProp(id, "A", ScriptValue(true));
        f.setProp(id, "B", ScriptValue(false));
        f.initialize();
        ScriptContext ctx(f.instance, m_registry,
                          nullptr);
        ctx.executeNode(id);
        EXPECT_TRUE(f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asBool());
    }
    // NOT
    {
        PureNodeFixture f;
        uint32_t id = f.addNode("BoolNot");
        f.setProp(id, "A", ScriptValue(true));
        f.initialize();
        ScriptContext ctx(f.instance, m_registry,
                          nullptr);
        ctx.executeNode(id);
        EXPECT_FALSE(f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asBool());
    }
}

TEST_F(NodeLibraryTest, CompareLessGreaterEqual)
{
    // A=5, B=10 — Less is true, Greater is false, Equal is false
    PureNodeFixture lf;
    uint32_t lid = lf.addNode("CompareLess");
    lf.setProp(lid, "A", ScriptValue(5.0f));
    lf.setProp(lid, "B", ScriptValue(10.0f));
    lf.initialize();
    ScriptContext lctx(lf.instance, m_registry,
                       nullptr);
    lctx.executeNode(lid);
    EXPECT_TRUE(lf.instance.getNodeInstance(lid)->outputValues[internPin("Result")].asBool());

    PureNodeFixture gf;
    uint32_t gid = gf.addNode("CompareGreater");
    gf.setProp(gid, "A", ScriptValue(5.0f));
    gf.setProp(gid, "B", ScriptValue(10.0f));
    gf.initialize();
    ScriptContext gctx(gf.instance, m_registry,
                       nullptr);
    gctx.executeNode(gid);
    EXPECT_FALSE(gf.instance.getNodeInstance(gid)->outputValues[internPin("Result")].asBool());

    PureNodeFixture ef;
    uint32_t eid = ef.addNode("CompareEqual");
    ef.setProp(eid, "A", ScriptValue(5.0f));
    ef.setProp(eid, "B", ScriptValue(5.0f));
    ef.initialize();
    ScriptContext ectx(ef.instance, m_registry,
                       nullptr);
    ectx.executeNode(eid);
    EXPECT_TRUE(ef.instance.getNodeInstance(eid)->outputValues[internPin("Result")].asBool());
}

TEST_F(NodeLibraryTest, ToStringConvertsNumericValue)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("ToString");
    f.setProp(id, "Value", ScriptValue(42));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_EQ(f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asString(), "42");
}

TEST_F(NodeLibraryTest, SwitchIntRoutesByCase)
{
    const std::vector<std::pair<int, std::string>> cases = {
        {0, "Case 0"}, {1, "Case 1"}, {2, "Case 2"}, {3, "Case 3"}, {4, "Default"}};
    for (const auto& [value, expectedPin] : cases)
    {
        SCOPED_TRACE(value);
        ScriptGraph graph;
        const uint32_t switchId = graph.addNode("SwitchInt");
        graph.findNode(switchId)->properties["Value"] = ScriptValue(value);
        for (const auto& [unused, pin] : cases)
        {
            const uint32_t sink = graph.addNode("SetVariable");
            graph.findNode(sink)->properties["Name"] = ScriptValue("path");
            graph.findNode(sink)->properties["Value"] = ScriptValue(pin);
            ASSERT_NE(graph.addConnection(switchId, pin, sink, "Exec"), 0u);
        }

        ScriptInstance instance;
        instance.initialize(graph, 1);
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(switchId);

        EXPECT_EQ(instance.graphBlackboard().get("path").asString(), expectedPin);
        EXPECT_EQ(ctx.nodesExecuted(), 2);
    }
}

TEST_F(NodeLibraryTest, SwitchIntRoutesToDefault)
{
    ScriptGraph graph;
    uint32_t switchId = graph.addNode("SwitchInt");
    uint32_t def = graph.addNode("PrintToScreen");
    graph.findNode(switchId)->properties["Value"] = ScriptValue(99);
    graph.addConnection(switchId, "Default", def, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(switchId);

    EXPECT_EQ(ctx.nodesExecuted(), 2);
}

// 3D_E-0861: a WhileLoop whose Condition comes through a memoizable pure
// node (CompareLess) must see the Body's changes on every iteration, and
// so must a pure node (MathAdd) the Body reads.
TEST_F(NodeLibraryTest, WhileLoopReevaluatesPureCondition)
{
    ScriptGraph graph;
    graph.variables.push_back({"i", ScriptDataType::INT,
                               ScriptValue(0), VariableScope::GRAPH});

    uint32_t loop = graph.addNode("WhileLoop");
    uint32_t readForCompare = graph.addNode("GetVariable");
    uint32_t less = graph.addNode("CompareLess");
    uint32_t readForAdd = graph.addNode("GetVariable");
    uint32_t add = graph.addNode("MathAdd");
    uint32_t write = graph.addNode("SetVariable");

    graph.findNode(readForCompare)->properties["Name"] = ScriptValue(std::string("i"));
    graph.findNode(readForAdd)->properties["Name"] = ScriptValue(std::string("i"));
    graph.findNode(less)->properties["B"] = ScriptValue(3.0f);
    graph.findNode(add)->properties["B"] = ScriptValue(1.0f);
    graph.findNode(write)->properties["Name"] = ScriptValue(std::string("i"));

    graph.addConnection(readForCompare, "Value", less, "A");
    graph.addConnection(less, "Result", loop, "Condition");
    graph.addConnection(readForAdd, "Value", add, "A");
    graph.addConnection(add, "Result", write, "Value");
    graph.addConnection(loop, "Body", write, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(loop);

    EXPECT_FLOAT_EQ(instance.graphBlackboard().get("i").asFloat(), 3.0f);
    auto* inst = instance.getNodeInstance(loop);
    ASSERT_NE(inst, nullptr);
    EXPECT_FALSE(inst->outputValues[internPin("Clamped")].asBool());
}

// 3D_E-0862: a loop well inside its own iteration cap must finish and
// run Completed. 2000 iterations here execute about 10000 nodes (the
// Body's SetVariable plus the pure nodes it and the Condition read).
TEST_F(NodeLibraryTest, LongWhileLoopFinishesAndRunsCompleted)
{
    ScriptGraph graph;
    graph.variables.push_back({"i", ScriptDataType::INT,
                               ScriptValue(0), VariableScope::GRAPH});
    graph.variables.push_back({"done", ScriptDataType::INT,
                               ScriptValue(0), VariableScope::GRAPH});

    uint32_t loop = graph.addNode("WhileLoop");
    uint32_t readForCompare = graph.addNode("GetVariable");
    uint32_t less = graph.addNode("CompareLess");
    uint32_t readForAdd = graph.addNode("GetVariable");
    uint32_t add = graph.addNode("MathAdd");
    uint32_t write = graph.addNode("SetVariable");
    uint32_t markDone = graph.addNode("SetVariable");

    graph.findNode(readForCompare)->properties["Name"] = ScriptValue(std::string("i"));
    graph.findNode(readForAdd)->properties["Name"] = ScriptValue(std::string("i"));
    graph.findNode(less)->properties["B"] = ScriptValue(2000.0f);
    graph.findNode(add)->properties["B"] = ScriptValue(1.0f);
    graph.findNode(write)->properties["Name"] = ScriptValue(std::string("i"));
    graph.findNode(markDone)->properties["Name"] = ScriptValue(std::string("done"));
    graph.findNode(markDone)->properties["Value"] = ScriptValue(1);

    graph.addConnection(readForCompare, "Value", less, "A");
    graph.addConnection(less, "Result", loop, "Condition");
    graph.addConnection(readForAdd, "Value", add, "A");
    graph.addConnection(add, "Result", write, "Value");
    graph.addConnection(loop, "Body", write, "Exec");
    graph.addConnection(loop, "Completed", markDone, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(loop);

    EXPECT_FLOAT_EQ(instance.graphBlackboard().get("i").asFloat(), 2000.0f);
    EXPECT_EQ(instance.graphBlackboard().get("done").asInt(), 1);
}

TEST_F(NodeLibraryTest, ForLoopIteratesExpectedTimes)
{
    ScriptGraph graph;
    uint32_t forId = graph.addNode("ForLoop");
    uint32_t body = graph.addNode("PrintToScreen");
    uint32_t completed = graph.addNode("PrintToScreen");

    graph.findNode(forId)->properties["First"] = ScriptValue(1);
    graph.findNode(forId)->properties["Last"] = ScriptValue(4);
    graph.addConnection(forId, "Body", body, "Exec");
    graph.addConnection(forId, "Completed", completed, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(forId);

    // ForLoop + 4 Body prints + 1 Completed print = 6
    EXPECT_EQ(ctx.nodesExecuted(), 6);
}

// Phase 10.9 Sc1: a single execution-output pin must fan out to every
// connected target, not just the first match. The shipped templates rely
// on `DoOnce.Then → {PlayAnim, PlaySound}` firing both branches.
TEST_F(NodeLibraryTest, ExecOutputFansOutToAllTargets_Sc1)
{
    ScriptGraph graph;
    const uint32_t doOnceId = graph.addNode("DoOnce");
    const uint32_t printA = graph.addNode("PrintToScreen");
    const uint32_t printB = graph.addNode("PrintToScreen");
    graph.findNode(printA)->properties["Message"] = ScriptValue(std::string("A"));
    graph.findNode(printB)->properties["Message"] = ScriptValue(std::string("B"));
    // One source pin, two distinct targets — must execute both.
    graph.addConnection(doOnceId, "Then", printA, "Exec");
    graph.addConnection(doOnceId, "Then", printB, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(doOnceId);
    // Pre-Sc1: 2 (DoOnce + first Print). Post-Sc1: 3 (DoOnce + both Prints).
    EXPECT_EQ(ctx.nodesExecuted(), 3)
        << "exec fan-out must fire every connected target";
}

TEST_F(NodeLibraryTest, ExecOutputPreservesEntryPinPerCallee_Sc1)
{
    // Each callee in a fan-out must observe its own entry pin. Two gates are
    // entered through different pins, so each ends in the state its pin asks
    // for and not the state it started in.
    ScriptGraph graph;
    const uint32_t doOnce = graph.addNode("DoOnce");
    const uint32_t opened = graph.addNode("Gate");
    const uint32_t closed = graph.addNode("Gate");
    graph.findNode(opened)->properties["StartClosed"] = ScriptValue(true);
    graph.findNode(closed)->properties["StartClosed"] = ScriptValue(false);
    graph.addConnection(doOnce, "Then", opened, "Open");
    graph.addConnection(doOnce, "Then", closed, "Close");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(doOnce);

    const PinId open = internPin("_open");
    EXPECT_TRUE(instance.getNodeInstance(opened)->runtimeState[open].asBool());
    EXPECT_FALSE(instance.getNodeInstance(closed)->runtimeState[open].asBool());
    EXPECT_EQ(ctx.entryPin(), INVALID_PIN_ID) << "the caller's entry pin was not restored";
}

TEST_F(NodeLibraryTest, DoOnceFiresOnlyOnce)
{
    ScriptGraph graph;
    uint32_t doOnceId = graph.addNode("DoOnce");
    uint32_t print = graph.addNode("PrintToScreen");
    graph.addConnection(doOnceId, "Then", print, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    // First execution fires
    {
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(doOnceId);
        EXPECT_EQ(ctx.nodesExecuted(), 2); // DoOnce + Print
    }
    // Second execution should be blocked
    {
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(doOnceId);
        EXPECT_EQ(ctx.nodesExecuted(), 1); // Only DoOnce
    }
}

TEST_F(NodeLibraryTest, FlipFlopAlternatesAB)
{
    ScriptGraph graph;
    uint32_t ffId = graph.addNode("FlipFlop");
    uint32_t aPrint = graph.addNode("PrintToScreen");
    uint32_t bPrint = graph.addNode("PrintToScreen");
    graph.findNode(aPrint)->properties["Message"] = ScriptValue(std::string("A"));
    graph.findNode(bPrint)->properties["Message"] = ScriptValue(std::string("B"));
    graph.addConnection(ffId, "A", aPrint, "Exec");
    graph.addConnection(ffId, "B", bPrint, "Exec");

    ScriptInstance instance;
    instance.initialize(graph, 1);
    // 1st: A fires (IsA=true initially)
    {
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(ffId);
    }
    auto* ffInst = instance.getNodeInstance(ffId);
    ASSERT_NE(ffInst, nullptr);
    EXPECT_TRUE(ffInst->outputValues[internPin("IsA")].asBool());

    // 2nd: B fires
    {
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(ffId);
    }
    EXPECT_FALSE(ffInst->outputValues[internPin("IsA")].asBool());

    // 3rd: A again
    {
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(ffId);
    }
    EXPECT_TRUE(ffInst->outputValues[internPin("IsA")].asBool());
}

// 3D_E-1294: the state changed only after the branch had run, so a chain that
// came back took the same branch until it hit the call-depth limit.
TEST_F(NodeLibraryTest, FlipFlopTakesTheOtherBranchWhenItsOwnChainReturns)
{
    ScriptGraph graph;
    const uint32_t flipFlop = graph.addNode("FlipFlop");
    const uint32_t loopBack = graph.addNode("PrintToScreen");
    const uint32_t end = graph.addNode("PrintToScreen");
    ASSERT_NE(graph.addConnection(flipFlop, "A", loopBack, "Exec"), 0u);
    ASSERT_NE(graph.addConnection(loopBack, "Then", flipFlop, "Exec"), 0u);
    ASSERT_NE(graph.addConnection(flipFlop, "B", end, "Exec"), 0u);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(flipFlop);

    // FlipFlop (A), loopBack, FlipFlop (B), end.
    EXPECT_EQ(ctx.nodesExecuted(), 4);
}

// 3D_E-1294: a limit skipped one node only, so the loop around it went on and
// logged the same error at every iteration.
TEST_F(NodeLibraryTest, HittingALimitStopsTheLoopAndLogsOnce)
{
    for (const char* loopType : {"ForLoop", "WhileLoop"})
    {
        SCOPED_TRACE(loopType);
        ScriptGraph graph;
        const uint32_t loop = graph.addNode(loopType);
        const uint32_t ping = graph.addNode("PrintToScreen");
        const uint32_t pong = graph.addNode("PrintToScreen");
        const uint32_t done = graph.addNode("SetVariable");
        graph.findNode(loop)->properties["Condition"] = ScriptValue(true);
        graph.findNode(done)->properties["Name"] = ScriptValue("done");
        graph.findNode(done)->properties["Value"] = ScriptValue(1);
        // Body enters a cycle that never ends. Added directly, as
        // addConnection allows one connection per input.
        graph.connections.push_back({1, loop, "Body", ping, "Exec"});
        graph.connections.push_back({2, ping, "Then", pong, "Exec"});
        graph.connections.push_back({3, pong, "Then", ping, "Exec"});
        graph.connections.push_back({4, loop, "Completed", done, "Exec"});

        ScriptInstance instance;
        instance.initialize(graph, 1);
        ScriptContext ctx(instance, m_registry, nullptr);
        Logger::clearEntries();
        ctx.executeNode(loop);

        EXPECT_TRUE(ctx.isAborted());
        EXPECT_EQ(ctx.nodesExecuted(), ScriptContext::MAX_CALL_DEPTH);
        EXPECT_FALSE(instance.graphBlackboard().has("done"));
        // The loop itself stopped at once, and not at its iteration cap.
        auto& outputs = instance.getNodeInstance(loop)->outputValues;
        EXPECT_FALSE(outputs[internPin("Clamped")].asBool());
        EXPECT_EQ(outputs[internPin("Index")].asInt(), 0);
        EXPECT_EQ(Testing::countWarningsContaining("iteration cap"), 0u);
        int errors = 0;
        for (const auto& entry : Logger::getEntries())
        {
            errors += entry.level == LogLevel::Error ? 1 : 0;
        }
        EXPECT_EQ(errors, 1);
    }
}

// 3D_E-1294: node ids repeat between graphs, so one script's warning silenced
// the same-numbered node of every other script.
TEST_F(NodeLibraryTest, EachScriptWarnsOnceAboutDivisionByZero)
{
    Logger::clearEntries();
    for (const uint32_t entity : {7u, 8u})
    {
        PureNodeFixture f;
        f.graph.name = "Shared";
        const uint32_t id = f.addNode("MathDiv");
        f.setProp(id, "B", ScriptValue(0.0f));
        f.instance.initialize(f.graph, entity);
        for (int i = 0; i < 3; ++i)
        {
            ScriptContext ctx(f.instance, m_registry, nullptr);
            ctx.executeNode(id);
        }
        EXPECT_EQ(Testing::countWarningsContaining(
                      "of graph 'Shared' on entity " + std::to_string(entity)), 1u);
    }
}

namespace
{

/// Adds MathAdd nodes that each add 1 to the one before: the nth gives n.
std::vector<uint32_t> addCountingChain(ScriptGraph& graph, int length)
{
    std::vector<uint32_t> ids;
    for (int i = 0; i < length; ++i)
    {
        ids.push_back(graph.addNode("MathAdd"));
        graph.findNode(ids.back())->properties["B"] = ScriptValue(1.0f);
        if (i > 0)
        {
            graph.addConnection(ids[ids.size() - 2], "Result", ids.back(), "A");
        }
    }
    return ids;
}

} // namespace

// 3D_E-1294: after one input hit the depth limit, the node's later inputs read
// 0, so SetVariable wrote to the default scope.
TEST_F(NodeLibraryTest, AnInputPastTheDepthLimitLeavesTheOtherInputsRight)
{
    ScriptGraph graph;
    graph.variables.push_back({"where", ScriptDataType::STRING, ScriptValue("flow"),
                               VariableScope::GRAPH});
    const std::vector<uint32_t> chain = addCountingChain(graph, 300);
    const uint32_t scope = graph.addNode("GetVariable");
    const uint32_t write = graph.addNode("SetVariable");
    const uint32_t next = graph.addNode("PrintToScreen");
    graph.findNode(scope)->properties["Name"] = ScriptValue("where");
    graph.findNode(write)->properties["Name"] = ScriptValue("out");
    ASSERT_NE(graph.addConnection(chain.back(), "Result", write, "Value"), 0u);
    ASSERT_NE(graph.addConnection(scope, "Value", write, "Scope"), 0u);
    ASSERT_NE(graph.addConnection(write, "Then", next, "Exec"), 0u);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(write);

    EXPECT_TRUE(ctx.hasVariable("out", VariableScope::FLOW));
    EXPECT_FALSE(ctx.hasVariable("out", VariableScope::GRAPH));
    EXPECT_TRUE(ctx.isAborted());
    // SetVariable, the pure nodes below it down to the limit, and GetVariable:
    // the node after SetVariable did not run.
    EXPECT_EQ(ctx.nodesExecuted(), ScriptContext::MAX_CALL_DEPTH + 1);
}

// 3D_E-1294: a value computed on top of a refused node must not be kept for a
// reader that is near enough to get the right one.
TEST_F(NodeLibraryTest, AValuePastTheDepthLimitIsNotRemembered)
{
    ScriptGraph graph;
    const std::vector<uint32_t> chain = addCountingChain(graph, 300);
    const uint32_t reader = graph.addNode("MathAdd");
    ASSERT_NE(graph.addConnection(chain.back(), "Result", reader, "A"), 0u);
    ASSERT_NE(graph.addConnection(chain[99], "Result", reader, "B"), 0u);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    const ScriptNodeInstance* node = instance.getNodeInstance(reader);
    ctx.readInput(*node, internPin("A"));
    ASSERT_TRUE(ctx.isAborted());
    EXPECT_FLOAT_EQ(ctx.readInput(*node, internPin("B")).asFloat(), 100.0f);
}

TEST_F(NodeLibraryTest, TimelineSchedulesLatentWithTickCallback)
{
    ScriptGraph graph;
    uint32_t tlId = graph.addNode("Timeline");
    graph.findNode(tlId)->properties["Duration"] = ScriptValue(2.0f);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(tlId);

    ASSERT_EQ(instance.pendingActions().size(), 1u);
    EXPECT_EQ(instance.pendingActions()[0].outputPin, "Finished");
    EXPECT_FLOAT_EQ(instance.pendingActions()[0].totalDuration, 2.0f);
    EXPECT_TRUE(static_cast<bool>(instance.pendingActions()[0].onTick));
}

TEST_F(NodeLibraryTest, TimelineZeroDurationFinishesImmediately)
{
    ScriptGraph graph;
    uint32_t tlId = graph.addNode("Timeline");
    graph.findNode(tlId)->properties["Duration"] = ScriptValue(0.0f);

    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(tlId);

    // No latent action should be scheduled
    EXPECT_EQ(instance.pendingActions().size(), 0u);
    auto* inst = instance.getNodeInstance(tlId);
    ASSERT_NE(inst, nullptr);
    EXPECT_FLOAT_EQ(inst->outputValues[internPin("Alpha")].asFloat(), 1.0f);
}

// A NaN or infinite Duration can never count down to zero. It is treated like
// a zero Duration (finish at once), as scheduleDelay treats bad seconds.
TEST_F(NodeLibraryTest, TimelineNonFiniteDurationFinishesImmediately)
{
    for (float bad : {std::numeric_limits<float>::quiet_NaN(),
                      std::numeric_limits<float>::infinity()})
    {
        ScriptGraph graph;
        uint32_t tlId = graph.addNode("Timeline");
        graph.findNode(tlId)->properties["Duration"] = ScriptValue(bad);

        ScriptInstance instance;
        instance.initialize(graph, 1);
        ScriptContext ctx(instance, m_registry, nullptr);
        ctx.executeNode(tlId);

        EXPECT_EQ(instance.pendingActions().size(), 0u) << "Duration " << bad;
        auto* inst = instance.getNodeInstance(tlId);
        ASSERT_NE(inst, nullptr);
        EXPECT_FLOAT_EQ(inst->outputValues[internPin("Alpha")].asFloat(), 1.0f);
    }
}

TEST_F(NodeLibraryTest, WaitForConditionSchedulesConditionBasedLatent)
{
    ScriptGraph graph;
    uint32_t wId = graph.addNode("WaitForCondition");
    graph.findNode(wId)->properties["VarName"] = ScriptValue(std::string("flag"));

    ScriptInstance instance;
    instance.initialize(graph, 1);
    instance.graphBlackboard().set("flag", ScriptValue(false));
    ScriptContext ctx(instance, m_registry, nullptr);
    ctx.executeNode(wId);

    ASSERT_EQ(instance.pendingActions().size(), 1u);
    EXPECT_TRUE(static_cast<bool>(instance.pendingActions()[0].condition));
    // Condition should return false initially
    EXPECT_FALSE(instance.pendingActions()[0].condition());

    // Flip the flag — condition now returns true
    instance.graphBlackboard().set("flag", ScriptValue(true));
    EXPECT_TRUE(instance.pendingActions()[0].condition());
}

// 3D_E-1135: a wait started every frame added one waiting action a frame for ever.
TEST_F(NodeLibraryTest, AWaitThatNeverEndsStopsAddingToTheQueue_1135)
{
    PureNodeFixture f;
    const uint32_t wait = f.addNode("WaitForCondition");
    f.setProp(wait, "VarName", ScriptValue(std::string("never")));
    const uint32_t delay = f.addNode("Delay");
    f.initialize();
    const auto run = [&](uint32_t node, int times)
    {
        for (int i = 0; i < times; ++i)
        {
            ScriptContext ctx(f.instance, m_registry, nullptr);
            ctx.executeNode(node);
        }
    };

    run(wait, 2000);
    const size_t waiting = f.instance.pendingActions().size();
    EXPECT_GT(waiting, 0u);
    run(wait, 2000);
    EXPECT_EQ(f.instance.pendingActions().size(), waiting);

    run(delay, 1);
    EXPECT_EQ(f.instance.pendingActions().size(), waiting + 1)
        << "the stuck wait stopped the script's other timers";
}

TEST_F(NodeLibraryTest, ManyWaitingNodesShareOneLimit_1135)
{
    PureNodeFixture f;
    std::vector<uint32_t> waits;
    for (int i = 0; i < 8; ++i)
    {
        waits.push_back(f.addNode("WaitForCondition"));
    }
    f.initialize();
    const auto runAll = [&]
    {
        for (const uint32_t node : waits)
        {
            for (int i = 0; i < 1000; ++i)
            {
                ScriptContext ctx(f.instance, m_registry, nullptr);
                ctx.executeNode(node);
            }
        }
    };

    runAll();
    const size_t waiting = f.instance.pendingActions().size();
    EXPECT_LT(waiting, 8000u);
    runAll();
    EXPECT_EQ(f.instance.pendingActions().size(), waiting);
}

// Counting 1e30 down by a frame leaves 1e30, so the action never ended.
TEST_F(NodeLibraryTest, HugeDurationsAreCutToAnHour_1135)
{
    Engine engine;
    engine.getSceneManager().createScene("s");
    engine.getSceneManager().setActiveScene("s");
    const uint32_t owner =
        engine.getSceneManager().getActiveScene()->createEntity("Owner")->getId();

    for (const char* type : {"Timeline", "MoveTo"})
    {
        SCOPED_TRACE(type);
        ScriptGraph graph;
        const uint32_t id = graph.addNode(type);
        graph.findNode(id)->properties["Duration"] = ScriptValue(1e30f);
        ScriptInstance instance;
        instance.initialize(graph, owner);
        ScriptContext ctx(instance, m_registry, &engine);
        ctx.executeNode(id);

        ASSERT_EQ(instance.pendingActions().size(), 1u);
        EXPECT_FLOAT_EQ(instance.pendingActions()[0].remainingTime, 3600.0f);
        EXPECT_FLOAT_EQ(instance.pendingActions()[0].totalDuration, 3600.0f);
    }
}

TEST_F(NodeLibraryTest, ForLoopClampsIterationCountAndReports)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("ForLoop");
    f.setProp(id, "First", ScriptValue(0));
    f.setProp(id, "Last", ScriptValue(999999)); // above MAX_FOR_ITERATIONS
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);

    auto* inst = f.instance.getNodeInstance(id);
    ASSERT_NE(inst, nullptr);
    EXPECT_TRUE(inst->outputValues[internPin("Clamped")].asBool());
}

TEST_F(NodeLibraryTest, ForLoopBoundaryInt32InputsDoNotOverflow)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("ForLoop");
    // first=INT32_MIN, last=INT32_MAX: naive (last - first + 1) overflows int32.
    // With int64 arithmetic, this clamps to MAX_FOR_ITERATIONS without UB.
    f.setProp(id, "First", ScriptValue(std::numeric_limits<int32_t>::min()));
    f.setProp(id, "Last", ScriptValue(std::numeric_limits<int32_t>::max()));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    auto* inst = f.instance.getNodeInstance(id);
    EXPECT_TRUE(inst->outputValues[internPin("Clamped")].asBool());
}

TEST_F(NodeLibraryTest, ForLoopLastBeforeFirstFiresCompletedOnly)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("ForLoop");
    f.setProp(id, "First", ScriptValue(10));
    f.setProp(id, "Last", ScriptValue(5));
    for (const char* pin : {"Body", "Completed"})
    {
        const uint32_t sink = f.addNode("SetVariable");
        f.setProp(sink, "Name", ScriptValue(pin));
        f.setProp(sink, "Value", ScriptValue(true));
        f.graph.addConnection(id, pin, sink, "Exec");
    }
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FALSE(f.instance.getNodeInstance(id)->outputValues[internPin("Clamped")].asBool());
    EXPECT_FALSE(f.instance.graphBlackboard().has("Body"));
    EXPECT_TRUE(f.instance.graphBlackboard().has("Completed"));
    EXPECT_EQ(ctx.nodesExecuted(), 2);
}

TEST_F(NodeLibraryTest, MathAddSanitizesNaNInput)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathAdd");
    f.setProp(id, "A", ScriptValue(std::numeric_limits<float>::quiet_NaN()));
    f.setProp(id, "B", ScriptValue(5.0f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    // NaN input sanitized to 0, so result is 0+5 = 5.
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 5.0f);
}

TEST_F(NodeLibraryTest, MathMulSanitizesInfInput)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathMul");
    f.setProp(id, "A", ScriptValue(std::numeric_limits<float>::infinity()));
    f.setProp(id, "B", ScriptValue(2.0f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 0.0f);
}

TEST_F(NodeLibraryTest, VectorNormalizeSanitizesNaNInput)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("VectorNormalize");
    glm::vec3 bad{std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f};
    f.setProp(id, "V", ScriptValue(bad));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    // NaN → 0 vector → zero-length → returns (0,0,0) without crashing.
    glm::vec3 out = f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asVec3();
    EXPECT_EQ(out, glm::vec3(0.0f));
}

TEST_F(NodeLibraryTest, MathMulComputesProduct)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("MathMul");
    f.setProp(id, "A", ScriptValue(6.0f));
    f.setProp(id, "B", ScriptValue(7.0f));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 42.0f);
}

TEST_F(NodeLibraryTest, DotProductComputesDot)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("DotProduct");
    f.setProp(id, "A", ScriptValue(glm::vec3(1.0f, 2.0f, 3.0f)));
    f.setProp(id, "B", ScriptValue(glm::vec3(4.0f, 5.0f, 6.0f)));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    // 1*4 + 2*5 + 3*6 = 32
    EXPECT_FLOAT_EQ(f.getOutputFloat(id), 32.0f);
}

TEST_F(NodeLibraryTest, CrossProductComputesCross)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("CrossProduct");
    f.setProp(id, "A", ScriptValue(glm::vec3(1.0f, 0.0f, 0.0f)));
    f.setProp(id, "B", ScriptValue(glm::vec3(0.0f, 1.0f, 0.0f)));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    glm::vec3 out = f.instance.getNodeInstance(id)->outputValues[internPin("Result")].asVec3();
    EXPECT_EQ(out, glm::vec3(0.0f, 0.0f, 1.0f));
}

TEST_F(NodeLibraryTest, HasVariableReturnsTrueWhenSet)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("HasVariable");
    f.setProp(id, "Name", ScriptValue(std::string("hp")));
    f.initialize();
    f.instance.graphBlackboard().set("hp", ScriptValue(100.0f));

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_TRUE(f.instance.getNodeInstance(id)->outputValues[internPin("Exists")].asBool());
}

TEST_F(NodeLibraryTest, HasVariableReturnsFalseWhenMissing)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("HasVariable");
    f.setProp(id, "Name", ScriptValue(std::string("nope")));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    EXPECT_FALSE(f.instance.getNodeInstance(id)->outputValues[internPin("Exists")].asBool());
}

TEST_F(NodeLibraryTest, SwitchStringRoutesByCase)
{
    const std::pair<const char*, const char*> cases[] = {
        {"greet", "Case 1"}, {"unknown", "Default"}};
    for (const auto& [value, expectedPin] : cases)
    {
        SCOPED_TRACE(value);
        PureNodeFixture f;
        const uint32_t id = f.addNode("SwitchString");
        f.setProp(id, "Value", ScriptValue(value));
        f.setProp(id, "Match 0", ScriptValue("leave"));
        f.setProp(id, "Match 1", ScriptValue("greet"));
        for (const char* pin : {"Case 0", "Case 1", "Default"})
        {
            const uint32_t sink = f.addNode("SetVariable");
            f.setProp(sink, "Name", ScriptValue("path"));
            f.setProp(sink, "Value", ScriptValue(pin));
            f.graph.addConnection(id, pin, sink, "Exec");
        }
        f.initialize();

        ScriptContext ctx(f.instance, m_registry, nullptr);
        ctx.executeNode(id);
        EXPECT_EQ(f.instance.graphBlackboard().get("path").asString(), expectedPin);
        EXPECT_EQ(ctx.nodesExecuted(), 2);
    }
}

TEST_F(NodeLibraryTest, GateBlocksWhenClosed)
{
    PureNodeFixture f;
    uint32_t gateId = f.addNode("Gate");
    uint32_t sinkId = f.addNode("PrintToScreen");
    f.graph.addConnection(gateId, "Out", sinkId, "Exec");
    f.setProp(gateId, "StartClosed", ScriptValue(true));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(gateId);
    // When closed, the gate should not forward execution.
    // nodesExecuted counts only this gate node, not the sink.
    EXPECT_EQ(ctx.nodesExecuted(), 1);
}

TEST_F(NodeLibraryTest, WhileLoopTerminatesAtSafetyCap)
{
    PureNodeFixture f;
    uint32_t id = f.addNode("WhileLoop");
    // Always-true condition — safety cap must terminate it.
    f.setProp(id, "Condition", ScriptValue(true));
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(id);
    // The safety cap is the sole reason an always-true WhileLoop
    // terminates. WhileLoop publishes a `Clamped` output that fires
    // true on cap-hit (AUDIT Sc8); pin that here instead of a bare
    // SUCCEED.
    auto* nodeInst = f.instance.getNodeInstance(id);
    ASSERT_NE(nodeInst, nullptr);
    EXPECT_TRUE(nodeInst->outputValues[internPin("Clamped")].asBool())
        << "WhileLoop terminated without firing Clamped — safety cap may "
           "not have engaged";
}

TEST_F(NodeLibraryTest, PureNodeMemoizedAcrossLoopReads)
{
    // Build: MathAdd (source) → second MathAdd's "A" input. Reading the
    // second node's "A" twice within one ScriptContext exercises the
    // pure-node memo cache: first call evaluates MathAdd-source, second
    // returns the cached value even if MathAdd-source's property changes.
    PureNodeFixture f;
    uint32_t srcId  = f.addNode("MathAdd");
    uint32_t sinkId = f.addNode("MathAdd");
    f.setProp(srcId, "A", ScriptValue(2.0f));
    f.setProp(srcId, "B", ScriptValue(3.0f));
    f.graph.addConnection(srcId, "Result", sinkId, "A");
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    const auto* sinkInst = f.instance.getNodeInstance(sinkId);
    ASSERT_NE(sinkInst, nullptr);

    // First read pulls through MathAdd-source: 2 + 3 = 5.
    ScriptValue first = ctx.readInput(*sinkInst, internPin("A"));
    EXPECT_FLOAT_EQ(first.asFloat(), 5.0f);

    // Mutate the source's "A" property. Without memoization this would
    // change the next evaluation. With M11, the same ScriptContext
    // returns the cached value.
    f.instance.getNodeInstance(srcId)->properties["A"] = ScriptValue(99.0f);
    ScriptValue second = ctx.readInput(*sinkInst, internPin("A"));
    EXPECT_FLOAT_EQ(second.asFloat(), 5.0f) << "Pure-node memo should cache";

    // A fresh ScriptContext must NOT see the cached value (cache is per-chain).
    ScriptContext freshCtx(f.instance, m_registry,
                           nullptr);
    ScriptValue fresh = freshCtx.readInput(*sinkInst, internPin("A"));
    EXPECT_FLOAT_EQ(fresh.asFloat(), 102.0f) << "Fresh context starts fresh";
}

TEST_F(NodeLibraryTest, GateOpenInputOpensTheGate)
{
    // Build: a "trigger" node with a Then output → Gate's "Open" input.
    // The Gate starts closed; firing the trigger should open it.
    PureNodeFixture f;
    uint32_t triggerId = f.addNode("PrintToScreen");
    uint32_t gateId    = f.addNode("Gate");
    f.setProp(gateId, "StartClosed", ScriptValue(true));
    f.graph.addConnection(triggerId, "Then", gateId, "Open");
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(triggerId);

    // After the open trigger, executing Enter (via direct call, default
    // entryPin=INVALID) should pass through.
    uint32_t sinkId = f.graph.addNode("PrintToScreen");
    f.graph.addConnection(gateId, "Out", sinkId, "Exec");
    // Re-initialize because we mutated the graph after the first call.
    f.instance.initialize(f.graph, 1);
    ScriptContext ctx2(f.instance, m_registry,
                       nullptr);
    // Open the gate via the dedicated input.
    ctx2.executeNode(triggerId);
    // Now fire Enter directly. Without entry-pin dispatch, this would have
    // been the only way to interact with the gate.
    ctx2.executeNode(gateId);
    // Trigger, Gate (Open), Gate (Enter), sink: a gate still closed runs three.
    EXPECT_EQ(ctx2.nodesExecuted(), 4);
}

TEST_F(NodeLibraryTest, GateCloseInputClosesTheGate)
{
    PureNodeFixture f;
    uint32_t triggerId = f.addNode("PrintToScreen");
    uint32_t gateId    = f.addNode("Gate");
    // Start open, then close via the Close input.
    f.setProp(gateId, "StartClosed", ScriptValue(false));
    f.graph.addConnection(triggerId, "Then", gateId, "Close");
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);
    ctx.executeNode(triggerId);
    // Verify internal state — runtime "_open" flag should now be false.
    auto* gateInst = f.instance.getNodeInstance(gateId);
    ASSERT_NE(gateInst, nullptr);
    auto it = gateInst->runtimeState.find(internPin("_open"));
    ASSERT_NE(it, gateInst->runtimeState.end());
    EXPECT_FALSE(it->second.asBool());
}

TEST_F(NodeLibraryTest, GateToggleInputFlipsTheGate)
{
    PureNodeFixture f;
    uint32_t triggerId = f.addNode("PrintToScreen");
    uint32_t gateId    = f.addNode("Gate");
    f.setProp(gateId, "StartClosed", ScriptValue(true));
    f.graph.addConnection(triggerId, "Then", gateId, "Toggle");
    f.initialize();

    ScriptContext ctx(f.instance, m_registry,
                      nullptr);

    // First toggle: closed → open
    ctx.executeNode(triggerId);
    auto* gateInst = f.instance.getNodeInstance(gateId);
    auto pinOpen = internPin("_open");
    EXPECT_TRUE(gateInst->runtimeState[pinOpen].asBool());

    // Second toggle: open → closed
    ctx.executeNode(triggerId);
    EXPECT_FALSE(gateInst->runtimeState[pinOpen].asBool());
}
