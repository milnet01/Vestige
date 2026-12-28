// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_script_graph.cpp
/// @brief Unit tests for ScriptGraph, serialization, loading, and ScriptInstance.
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "scripting/node_type_registry.h"
#include "scripting/core_nodes.h"
#include "scripting/script_value.h"
#include "scripting/blackboard.h"

#include <gtest/gtest.h>

#include "core/logger.h"
#include "test_helpers.h"
#include "utils/atomic_write.h"

#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

TEST(ScriptGraph, AddAndFindNode)
{
    ScriptGraph graph;
    uint32_t id = graph.addNode("Branch", 100.0f, 200.0f);
    EXPECT_NE(id, 0u);

    auto* node = graph.findNode(id);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(node->typeName, "Branch");
    EXPECT_FLOAT_EQ(node->posX, 100.0f);
    EXPECT_FLOAT_EQ(node->posY, 200.0f);
}

TEST(ScriptGraph, RemoveNode)
{
    ScriptGraph graph;
    uint32_t id1 = graph.addNode("A");
    uint32_t id2 = graph.addNode("B");
    graph.addConnection(id1, "Out", id2, "In");

    EXPECT_TRUE(graph.removeNode(id1));
    EXPECT_EQ(graph.findNode(id1), nullptr);
    EXPECT_EQ(graph.connections.size(), 0u); // Connection cleaned up
}

TEST(ScriptGraph, AddConnection)
{
    ScriptGraph graph;
    uint32_t id1 = graph.addNode("A");
    uint32_t id2 = graph.addNode("B");

    uint32_t connId = graph.addConnection(id1, "Out", id2, "In");
    EXPECT_NE(connId, 0u);
    EXPECT_EQ(graph.connections.size(), 1u);
}

TEST(ScriptGraph, RejectSelfConnection)
{
    ScriptGraph graph;
    uint32_t id1 = graph.addNode("A");
    EXPECT_EQ(graph.addConnection(id1, "Out", id1, "In"), 0u);
}

TEST(ScriptGraph, RejectDuplicateConnection)
{
    ScriptGraph graph;
    uint32_t id1 = graph.addNode("A");
    uint32_t id2 = graph.addNode("B");

    EXPECT_NE(graph.addConnection(id1, "Out", id2, "In"), 0u);
    EXPECT_EQ(graph.addConnection(id1, "Out", id2, "In"), 0u); // Duplicate
}

TEST(ScriptGraph, RejectSecondInputConnection)
{
    ScriptGraph graph;
    uint32_t id1 = graph.addNode("A");
    uint32_t id2 = graph.addNode("B");
    uint32_t id3 = graph.addNode("C");

    EXPECT_NE(graph.addConnection(id1, "Out", id3, "In"), 0u);
    EXPECT_EQ(graph.addConnection(id2, "Out", id3, "In"), 0u); // Already has input
}

TEST(ScriptGraph, Validate)
{
    ScriptGraph graph;
    uint32_t id1 = graph.addNode("A");
    uint32_t id2 = graph.addNode("B");
    graph.addConnection(id1, "Out", id2, "In");

    std::string error;
    EXPECT_TRUE(graph.validate(error));
    EXPECT_TRUE(error.empty());
}

TEST(ScriptGraph, ValidateDetectsDuplicateNodeId)
{
    ScriptGraph graph;
    graph.nodes.push_back({1, "A", 0.0f, 0.0f, {}});
    graph.nodes.push_back({1, "B", 0.0f, 0.0f, {}}); // Duplicate ID

    std::string error;
    EXPECT_FALSE(graph.validate(error));
    EXPECT_NE(error.find("Duplicate"), std::string::npos);
}

TEST(ScriptGraph, JsonRoundTrip)
{
    ScriptGraph original;
    original.name = "TestGraph";
    uint32_t id1 = original.addNode("OnStart", -12.5f, 30.25f);
    uint32_t id2 = original.addNode("PrintToScreen", 200.0f, -7.0f);
    original.findNode(id2)->properties = {
        {"message", ScriptValue("Hello")}, {"duration", ScriptValue(2.5f)},
        {"repeat", ScriptValue(3)}, {"shadow", ScriptValue(true)},
        {"colour", ScriptValue(glm::vec3(0.25f, 0.5f, 0.75f))}};
    uint32_t link1 = original.addConnection(id1, "Started", id2, "Exec");
    uint32_t link2 = original.addConnection(id2, "Text", id1, "Name");
    ASSERT_NE(link1, 0u);
    ASSERT_NE(link2, 0u);

    original.variables.push_back({"health", ScriptDataType::FLOAT,
                                  ScriptValue(87.5f), VariableScope::SAVED});

    // Through text, as a file holds it.
    auto restored = ScriptGraph::fromJson(nlohmann::json::parse(original.toJson().dump()));

    EXPECT_EQ(restored.name, "TestGraph");
    ASSERT_EQ(restored.nodes.size(), original.nodes.size());
    for (size_t i = 0; i < original.nodes.size(); ++i)
    {
        SCOPED_TRACE(original.nodes[i].typeName);
        EXPECT_EQ(restored.nodes[i].id, original.nodes[i].id);
        EXPECT_EQ(restored.nodes[i].typeName, original.nodes[i].typeName);
        EXPECT_EQ(restored.nodes[i].posX, original.nodes[i].posX);
        EXPECT_EQ(restored.nodes[i].posY, original.nodes[i].posY);
        EXPECT_EQ(restored.nodes[i].properties.size(), original.nodes[i].properties.size());
        for (const auto& [name, value] : original.nodes[i].properties)
        {
            const auto it = restored.nodes[i].properties.find(name);
            ASSERT_NE(it, restored.nodes[i].properties.end()) << name;
            EXPECT_EQ(it->second.getType(), value.getType()) << name;
            EXPECT_TRUE(it->second == value) << name;
        }
    }
    ASSERT_EQ(restored.connections.size(), original.connections.size());
    for (size_t i = 0; i < original.connections.size(); ++i)
    {
        SCOPED_TRACE(original.connections[i].sourcePin);
        EXPECT_EQ(restored.connections[i].id, original.connections[i].id);
        EXPECT_EQ(restored.connections[i].sourceNode, original.connections[i].sourceNode);
        EXPECT_EQ(restored.connections[i].sourcePin, original.connections[i].sourcePin);
        EXPECT_EQ(restored.connections[i].targetNode, original.connections[i].targetNode);
        EXPECT_EQ(restored.connections[i].targetPin, original.connections[i].targetPin);
    }
    ASSERT_EQ(restored.variables.size(), 1u);
    EXPECT_EQ(restored.variables[0].name, "health");
    EXPECT_EQ(restored.variables[0].dataType, ScriptDataType::FLOAT);
    EXPECT_TRUE(restored.variables[0].defaultValue == original.variables[0].defaultValue);
    EXPECT_EQ(restored.variables[0].scope, VariableScope::SAVED);

    // A node or link added after loading must not take an id already in use.
    EXPECT_EQ(restored.nextNodeId, original.nextNodeId);
    EXPECT_EQ(restored.nextConnectionId, original.nextConnectionId);
}

TEST(ScriptInstance, InitializeFromGraph)
{
    ScriptGraph graph;
    graph.name = "Test";
    graph.addNode("OnStart");
    graph.addNode("Branch");

    graph.variables.push_back({"score", ScriptDataType::INT,
                               ScriptValue(0), VariableScope::GRAPH});

    ScriptInstance instance;
    instance.initialize(graph, 42);

    EXPECT_EQ(instance.entityId(), 42u);
    EXPECT_FALSE(instance.isActive());
    EXPECT_EQ(instance.nodeInstances().size(), 2u);
    EXPECT_EQ(instance.graphBlackboard().get("score").asInt(), 0);
}

TEST(ScriptInstance, FindNodesByType)
{
    ScriptGraph graph;
    graph.addNode("OnStart");
    graph.addNode("Branch");
    graph.addNode("OnStart"); // Second OnStart

    ScriptInstance instance;
    instance.initialize(graph, 1);

    auto starts = instance.findNodesByType("OnStart");
    EXPECT_EQ(starts.size(), 2u);

    auto branches = instance.findNodesByType("Branch");
    EXPECT_EQ(branches.size(), 1u);
}

TEST(ScriptGraphSerialization, EmptyGraphRoundTrips)
{
    ScriptGraph g;
    g.name = "empty";
    auto j = g.toJson();
    auto r = ScriptGraph::fromJson(j);
    EXPECT_EQ(r.name, "empty");
    EXPECT_EQ(r.nodes.size(), 0u);
    EXPECT_EQ(r.connections.size(), 0u);
    EXPECT_EQ(r.variables.size(), 0u);
}

TEST(ScriptGraphSerialization, SingleNodeRoundTrips)
{
    ScriptGraph g;
    g.addNode("PrintToScreen");
    auto r = ScriptGraph::fromJson(g.toJson());
    ASSERT_EQ(r.nodes.size(), 1u);
    EXPECT_EQ(r.nodes[0].typeName, "PrintToScreen");
}

TEST(ScriptGraphSerialization, MalformedJsonFieldsAreIgnored)
{
    // Nodes array with wrong type — should be ignored, not crash.
    nlohmann::json j;
    j["version"] = 1;
    j["nodes"] = "not-an-array";
    j["connections"] = 42;
    j["variables"] = nullptr;
    auto r = ScriptGraph::fromJson(j);
    EXPECT_EQ(r.nodes.size(), 0u);
    EXPECT_EQ(r.connections.size(), 0u);
    EXPECT_EQ(r.variables.size(), 0u);
}

TEST(ScriptGraphSerialization, NodeCapEnforced)
{
    nlohmann::json j;
    j["nodes"] = nlohmann::json::array();
    for (size_t i = 0; i < ScriptGraph::MAX_NODES + 5; ++i)
    {
        nlohmann::json n;
        n["id"] = static_cast<uint32_t>(i + 1);
        n["type"] = "PrintToScreen";
        j["nodes"].push_back(n);
    }
    auto r = ScriptGraph::fromJson(j);
    EXPECT_LE(r.nodes.size(), ScriptGraph::MAX_NODES);
}

// 3D_E-1294: a missing or stale counter gave a new node an id already in use,
// and the saved file then failed to load.
TEST(ScriptGraphSerialization, NewIdsStartAboveTheHighestLoadedId)
{
    ScriptGraph original;
    const uint32_t a = original.addNode("PrintToScreen");
    const uint32_t b = original.addNode("PrintToScreen");
    ASSERT_NE(original.addConnection(a, "Then", b, "Exec"), 0u);

    nlohmann::json missing = original.toJson();
    missing.erase("nextNodeId");
    missing.erase("nextConnectionId");
    nlohmann::json stale = original.toJson();
    stale["nextNodeId"] = 2;
    stale["nextConnectionId"] = 1;

    for (const nlohmann::json& j : {missing, stale})
    {
        ScriptGraph graph = ScriptGraph::fromJson(j);
        const uint32_t c = graph.addNode("PrintToScreen");
        EXPECT_GT(c, b);
        EXPECT_GT(graph.addConnection(b, "Then", c, "Exec"), original.connections[0].id);
        std::string error;
        EXPECT_TRUE(graph.validate(error)) << error;
    }
}

TEST(ScriptGraphSerialization, StringBytesCapTruncatesLongNames)
{
    nlohmann::json j;
    std::string huge(ScriptGraph::MAX_STRING_BYTES + 100, 'x');
    j["name"] = huge;
    auto r = ScriptGraph::fromJson(j);
    EXPECT_LE(r.name.size(), ScriptGraph::MAX_STRING_BYTES);
}

// A graph path read from data names a .vscript file inside the asset root,
// judged on the real path after links are followed (C-346).
class ScriptGraphLoadSandbox : public ::testing::Test
{
protected:
    std::filesystem::path m_root;
    std::filesystem::path m_previousCwd;

    void SetUp() override
    {
        namespace fs = std::filesystem;
        m_root = fs::temp_directory_path()
               / ("vestige_script_graph_load_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root / "assets");
        fs::create_directories(m_root / "outside");

        ScriptGraph graph;
        graph.addNode("PrintToScreen", 0.0f, 0.0f);
        const std::string text = graph.toJson().dump();
        std::ofstream{m_root / "assets" / "good.vscript"} << text;
        std::ofstream{m_root / "assets" / "graph.txt"} << text;
        std::ofstream{m_root / "outside" / "evil.vscript"} << text;
        fs::create_directories(m_root / "assets" / "~");
        std::ofstream{m_root / "assets" / "~" / "tilde.vscript"} << text;
        fs::create_directory_symlink(m_root / "outside", m_root / "assets" / "linked", ec);
        m_linked = !ec;

        m_previousCwd = fs::current_path();
        fs::current_path(m_root);  // the asset root, not the cwd, anchors the path
    }

    void TearDown() override
    {
        std::error_code ec;
        std::filesystem::current_path(m_previousCwd, ec);
        std::filesystem::remove_all(m_root, ec);
    }

    bool m_linked = false;
};

TEST_F(ScriptGraphLoadSandbox, LoadsVscriptInsideRoot)
{
    EXPECT_EQ(ScriptGraph::loadFromFile("good.vscript", m_root / "assets").nodes.size(), 1u);
}

TEST_F(ScriptGraphLoadSandbox, RefusesOtherExtensions)
{
    EXPECT_EQ(ScriptGraph::loadFromFile("graph.txt", m_root / "assets").nodes.size(), 0u);
}

// Every file named below exists and is a valid graph, so only the path check
// can refuse it.
TEST_F(ScriptGraphLoadSandbox, RefusesPathsLeavingTheRoot)
{
    for (const char* path : {"../outside/evil.vscript", "~/../../outside/evil.vscript"})
    {
        ASSERT_TRUE(std::filesystem::exists(m_root / "assets" / path)) << path;
        EXPECT_EQ(ScriptGraph::loadFromFile(path, m_root / "assets").nodes.size(), 0u) << path;
    }
}

TEST_F(ScriptGraphLoadSandbox, RefusesAbsolutePathEvenInsideTheRoot)
{
    const std::string path = (m_root / "assets" / "good.vscript").string();
    ASSERT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(ScriptGraph::loadFromFile(path, m_root / "assets").nodes.size(), 0u);
}

TEST_F(ScriptGraphLoadSandbox, ReadsTildeAsAFolderNameNotAsHome)
{
    EXPECT_EQ(ScriptGraph::loadFromFile("~/tilde.vscript", m_root / "assets").nodes.size(), 1u);
}

TEST_F(ScriptGraphLoadSandbox, RefusesEmptyPath)
{
    EXPECT_EQ(ScriptGraph::loadFromFile("", m_root / "assets").nodes.size(), 0u);
}

TEST_F(ScriptGraphLoadSandbox, RefusesPathThroughLinkLeavingRoot)
{
    if (!m_linked)
        GTEST_SKIP() << "cannot create a symlink here";
    EXPECT_EQ(ScriptGraph::loadFromFile("linked/evil.vscript", m_root / "assets").nodes.size(), 0u);
}

TEST(ScriptGraph, AddConnectionClampsPinNames)
{
    // AUDIT.md §M5 / FIXPLAN: editor path also clamps pin-name strings
    // so unbounded names from programmatic calls cannot bypass the load-
    // path clampString guards.
    ScriptGraph g;
    uint32_t a = g.addNode("PrintToScreen");
    uint32_t b = g.addNode("PrintToScreen");
    const std::string huge(10 * 1024, 'x');
    uint32_t connId = g.addConnection(a, huge, b, huge);
    ASSERT_NE(connId, 0u);

    // Find the connection and verify pin names are clamped.
    bool found = false;
    for (const auto& c : g.connections)
    {
        if (c.id == connId)
        {
            EXPECT_LE(c.sourcePin.size(), ScriptGraph::MAX_STRING_BYTES);
            EXPECT_LE(c.targetPin.size(), ScriptGraph::MAX_STRING_BYTES);
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(ScriptInstanceTypeCache, NodesByTypeReturnsCachedVector)
{
    ScriptGraph g;
    g.addNode("OnStart");
    g.addNode("Branch");
    g.addNode("OnStart");

    ScriptInstance inst;
    inst.initialize(g, 1);

    const auto& starts1 = inst.nodesByType("OnStart");
    const auto& starts2 = inst.nodesByType("OnStart");
    EXPECT_EQ(starts1.size(), 2u);
    // Repeated calls return the same cached storage — no per-call allocation.
    EXPECT_EQ(&starts1, &starts2);
}

TEST(ScriptInstanceTypeCache, NodesByTypeUnknownReturnsStableEmpty)
{
    ScriptGraph g;
    ScriptInstance inst;
    inst.initialize(g, 1);

    const auto& a = inst.nodesByType("DoesNotExist");
    const auto& b = inst.nodesByType("AlsoMissing");
    EXPECT_TRUE(a.empty());
    EXPECT_TRUE(b.empty());
    EXPECT_EQ(&a, &b); // both share the static-empty fallback
}

TEST(ScriptInstanceTypeCache, UpdateNodesEqualsNodesByTypeOnUpdate)
{
    ScriptGraph g;
    g.addNode("OnStart");
    g.addNode("OnUpdate");
    g.addNode("OnUpdate");

    ScriptInstance inst;
    inst.initialize(g, 1);

    EXPECT_EQ(inst.updateNodes().size(), 2u);
    // updateNodes() is now a thin wrapper over nodesByType("OnUpdate").
    EXPECT_EQ(&inst.updateNodes(), &inst.nodesByType("OnUpdate"));
}

// 3D_E-1036: the whole file was parsed before any cap ran, so the node and
// connection caps did not bound memory. A file past the byte cap is refused
// unread; the same graph without the padding loads.
TEST(ScriptGraphLoad, RefusesAFileOverTheByteCap)
{
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path()
        / ("vestige_graph_cap_" + Testing::vestigeTestStamp() + ".vscript");
    const std::string graph = ScriptGraph{}.toJson().dump();

    {
        std::ofstream out(path);
        out << graph;
    }
    EXPECT_TRUE(ScriptGraph::loadFromChosenFile(path.string()).has_value());

    {
        std::ofstream out(path);
        out << graph << std::string(16u * 1024u * 1024u + 1u, ' ');
    }
    EXPECT_FALSE(ScriptGraph::loadFromChosenFile(path.string()).has_value());

    std::error_code ec;
    fs::remove(path, ec);
}

// 3D_E-1294: a file from a newer engine, or one over a cap, opened with parts
// missing, and the next save lost them.
TEST(ScriptGraphLoad, RefusesAFileItCannotLoadWhole)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_graph_whole_" + Testing::vestigeTestStamp() + ".vscript");
    const Testing::ScopedTempFiles cleanup{{path.string()}};
    const auto loads = [&path](const nlohmann::json& j)
    {
        std::ofstream(path) << j.dump();
        return ScriptGraph::loadFromChosenFile(path.string()).has_value();
    };
    const auto withVariables = [](size_t count)
    {
        ScriptGraph graph;
        graph.variables.resize(count);
        return graph.toJson();
    };

    nlohmann::json newer = ScriptGraph{}.toJson();
    EXPECT_TRUE(loads(newer));
    newer["version"] = ScriptGraph::CURRENT_VERSION + 1;
    EXPECT_FALSE(loads(newer));

    EXPECT_TRUE(loads(withVariables(ScriptGraph::MAX_VARIABLES)));
    EXPECT_FALSE(loads(withVariables(ScriptGraph::MAX_VARIABLES + 1)));

    // The count is checked before the entries are read, so plain numbers do:
    // parsing this many objects takes seconds.
    const std::pair<const char*, size_t> caps[] = {
        {"nodes", ScriptGraph::MAX_NODES}, {"connections", ScriptGraph::MAX_CONNECTIONS}};
    for (const auto& [key, cap] : caps)
    {
        nlohmann::json tooMany = ScriptGraph{}.toJson();
        tooMany[key] = std::vector<int>(cap + 1, 0);
        Logger::clearEntries();
        EXPECT_FALSE(loads(tooMany)) << key;
        const auto entries = Logger::getEntries();
        ASSERT_FALSE(entries.empty()) << key;
        EXPECT_NE(entries.back().message.find("more than the"), std::string::npos)
            << entries.back().message;
    }

    for (const char* key : {"nodes", "connections", "variables"})
    {
        nlohmann::json notAList = ScriptGraph{}.toJson();
        notAList[key] = {{"1", "PrintToScreen"}};
        EXPECT_FALSE(loads(notAList)) << key;
    }
}

// 3D_E-1543: numbers were converted without a check. A position too large was
// saved as null, and the file then failed to open.
TEST(ScriptGraphLoad, APositionOutOfRangeBecomesZeroAndSavesAgain)
{
    ScriptGraph graph;
    graph.addNode("PrintToScreen", 3.0f, 4.0f);
    nlohmann::json j = graph.toJson();
    j["nodes"][0]["posX"] = 1e39;

    const ScriptGraph loaded = ScriptGraph::fromJson(j);
    EXPECT_EQ(loaded.nodes[0].posX, 0.0f);
    EXPECT_EQ(loaded.nodes[0].posY, 4.0f);
    const std::string saved = loaded.toJson().dump();
    EXPECT_NO_THROW(ScriptGraph::fromJson(nlohmann::json::parse(saved)));
}

TEST(ScriptGraphLoad, RefusesAnIdOutOfRange)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_graph_ids_" + Testing::vestigeTestStamp() + ".vscript");
    const Testing::ScopedTempFiles cleanup{{path.string()}};
    const auto loads = [&path](const nlohmann::json& j)
    {
        std::ofstream(path) << j.dump();
        return ScriptGraph::loadFromChosenFile(path.string()).has_value();
    };
    ScriptGraph graph;
    const uint32_t first = graph.addNode("OnKeyPressed");
    graph.addConnection(first, "Pressed", graph.addNode("PrintToScreen"), "Exec");
    const nlohmann::json good = graph.toJson();
    ASSERT_TRUE(loads(good));

    // Each wraps round to an id in use, so the file loaded as another graph.
    nlohmann::json bad = good;
    bad["nodes"][0]["id"] = 4294967296ull + first;
    EXPECT_FALSE(loads(bad));
    for (const char* key : {"id", "srcNode", "tgtNode"})
    {
        bad = good;
        bad["connections"][0][key] = 4294967296ull + bad["connections"][0][key].get<uint32_t>();
        EXPECT_FALSE(loads(bad)) << key;
    }
    bad = good;
    bad["version"] = 4294967296ull + 1u;
    EXPECT_FALSE(loads(bad)) << "version";
}

// The last number has no next one: a file with it loaded, handed it out, and
// was refused after the next save.
TEST(ScriptGraphLoad, AFileWithNoRoomForNewIdsStaysOpenable)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_graph_room_" + Testing::vestigeTestStamp() + ".vscript");
    const Testing::ScopedTempFiles cleanup{{path.string()}};
    const auto load = [&path](const nlohmann::json& j)
    {
        std::ofstream(path) << j.dump();
        return ScriptGraph::loadFromChosenFile(path.string());
    };
    ScriptGraph original;
    const uint32_t key = original.addNode("OnKeyPressed");
    original.addConnection(key, "Pressed", original.addNode("PrintToScreen"), "Exec");
    const nlohmann::json good = original.toJson();

    constexpr uint32_t last = std::numeric_limits<uint32_t>::max();
    std::vector<std::pair<std::string, nlohmann::json>> files;
    for (const uint32_t high : {last, last - 1, last - 2})
    {
        const std::string number = std::to_string(high);
        files.emplace_back("nextNodeId " + number, good);
        files.back().second["nextNodeId"] = high;
        files.emplace_back("nextConnectionId " + number, good);
        files.back().second["nextConnectionId"] = high;
        files.emplace_back("node " + number, good);
        files.back().second["nodes"][0]["id"] = high;
        files.back().second["connections"][0]["srcNode"] = high;
        files.emplace_back("connection " + number, good);
        files.back().second["connections"][0]["id"] = high;
    }
    for (const auto& [name, json] : files)
    {
        SCOPED_TRACE(name);
        Logger::clearEntries();
        std::optional<ScriptGraph> graph = load(json);
        ASSERT_TRUE(graph.has_value());
        EXPECT_GE(Testing::countWarningsContaining("[ScriptGraph]"), 1u);
        for (int i = 0; i < 4; ++i)
        {
            const uint32_t added = graph->addNode("PrintToScreen");
            EXPECT_NE(graph->addConnection(graph->nodes[0].id, "Pressed", added, "Exec"), 0u);
        }

        const std::optional<ScriptGraph> again = load(graph->toJson());
        ASSERT_TRUE(again.has_value()) << "the saved file no longer opens";
        ASSERT_EQ(again->nodes.size(), 6u);
        ASSERT_EQ(again->connections.size(), 5u);
        for (size_t i = 0; i < again->connections.size(); ++i)
        {
            EXPECT_EQ(again->connections[i].sourceNode, again->nodes[0].id);
            EXPECT_EQ(again->connections[i].targetNode, again->nodes[i + 1].id);
            for (size_t k = 0; k < i; ++k)
            {
                EXPECT_NE(again->connections[i].id, again->connections[k].id);
            }
        }
    }

    Logger::clearEntries();
    ASSERT_TRUE(load(good).has_value());
    EXPECT_EQ(Testing::countWarningsContaining("[ScriptGraph]"), 0u);
}

// The script editor remembers where a node was dragged to under the node's id.
TEST(ScriptGraphLoad, OnlyIdsWithNoRoomAboveThemAreMoved)
{
    constexpr uint32_t last = std::numeric_limits<uint32_t>::max();
    const auto node = [](uint32_t id, const char* type)
    { return nlohmann::json{{"id", id}, {"type", type}}; };
    const auto link = [](uint32_t id, uint32_t from, uint32_t to)
    {
        return nlohmann::json{{"id", id}, {"srcNode", from}, {"srcPin", "Pressed"},
                              {"tgtNode", to}, {"tgtPin", "Exec"}};
    };
    nlohmann::json j;
    j["nodes"] = {node(last, "OnKeyPressed"), node(2, "PrintToScreen"), node(1, "Delay")};
    j["connections"] = {link(last, last, 2), link(1, last, 1)};
    j["nextNodeId"] = 9;

    const ScriptGraph graph = ScriptGraph::fromJson(j);
    ASSERT_EQ(graph.nodes.size(), 3u);
    EXPECT_EQ(graph.nodes[1].id, 2u);
    EXPECT_EQ(graph.nodes[2].id, 1u);
    const uint32_t moved = graph.nodes[0].id;
    EXPECT_GE(moved, 9u) << "a lower one may have been a deleted node's";
    EXPECT_LT(moved, last / 2);
    EXPECT_GT(graph.nextNodeId, moved);
    ASSERT_EQ(graph.connections.size(), 2u);
    EXPECT_EQ(graph.connections[0].sourceNode, moved);
    EXPECT_EQ(graph.connections[0].targetNode, 2u);
    EXPECT_EQ(graph.connections[1].targetNode, 1u);
    EXPECT_EQ(graph.connections[1].id, 1u);
    EXPECT_EQ(graph.connections[0].id, 2u);

    // A link to no node must not end up on the moved one.
    j.erase("nextNodeId");
    j["connections"] = nlohmann::json::array({link(1, 2, 3)});
    std::string error;
    EXPECT_FALSE(ScriptGraph::fromJson(j).validate(error));
}

TEST(ScriptGraphLoad, AnEntityIdOutOfRangeIsNotTheOwner)
{
    const nlohmann::json tooLarge = {{"type", "entity"}, {"value", 4294967296ull}};
    EXPECT_EQ(ScriptValue::fromJson(tooLarge).asEntityId(), NO_ENTITY_ID);
    EXPECT_EQ(ScriptValue::fromJson({{"type", "entity"}, {"value", 7}}).asEntityId(), 7u);
}

// 3D_E-1294: a text over the limit was cut without saying where, or not at all.
TEST(ScriptGraphLoad, WarnsWhichTextIsCut)
{
    const std::string tooLong(ScriptGraph::MAX_STRING_BYTES + 1, 'x');
    ScriptGraph graph;
    graph.addNode("PrintToScreen");
    const uint32_t id = graph.addNode("PrintToScreen");
    graph.findNode(id)->properties["Message"] = ScriptValue(tooLong);
    graph.variables.push_back({"greeting", ScriptDataType::STRING, ScriptValue(tooLong),
                               VariableScope::GRAPH});

    Logger::clearEntries();
    ScriptGraph::fromJson(graph.toJson());
    EXPECT_EQ(Testing::countWarningsContaining(
                  "Property 'Message' of node 2 is longer than 256 bytes"), 1u);
    EXPECT_EQ(Testing::countWarningsContaining(
                  "Default of variable 'greeting' is longer than 256 bytes"), 1u);

    graph = {};
    graph.nodes.push_back({5, tooLong, 0.0f, 0.0f, {}});
    ScriptGraph::fromJson(graph.toJson());
    EXPECT_EQ(Testing::countWarningsContaining(
                  "Type name of node 5 is longer than 256 bytes"), 1u);
}

namespace
{

std::string readAll(const std::filesystem::path& path)
{
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// 255 bytes, then the two-byte letter alef: the 256-byte cap falls inside it.
std::string textCutInsideALetter()
{
    return std::string(ScriptGraph::MAX_STRING_BYTES - 1, 'a') + "\xD7\x90" + "more";
}

} // namespace

// 3D_E-1539: the cap cut the letter in half, and the next save threw.
TEST(ScriptGraphSave, TextOverTheCapIsCutBetweenLettersAndSavesAgain)
{
    ScriptGraph graph;
    graph.name = textCutInsideALetter();
    const ScriptGraph loaded = ScriptGraph::fromJson(graph.toJson());
    EXPECT_EQ(loaded.name, std::string(ScriptGraph::MAX_STRING_BYTES - 1, 'a'));
    EXPECT_NO_THROW(loaded.toJson().dump());

    const ScriptValue value =
        ScriptValue::fromJson(ScriptValue(textCutInsideALetter()).toJson());
    EXPECT_NO_THROW(value.toJson().dump());

    nlohmann::json variables;
    variables[textCutInsideALetter()] = ScriptValue(1.0f).toJson();
    EXPECT_NO_THROW(Blackboard::fromJson(variables).toJson().dump());
}

// 3D_E-1539: the file was emptied before the graph was turned into text.
TEST(ScriptGraphSave, AFailedSaveKeepsTheOldFileAndIsReported)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_graph_save_" + Testing::vestigeTestStamp() + ".vscript");
    const Testing::ScopedTempFiles cleanup{{path.string()}};
    ScriptGraph graph;
    graph.name = "First";
    ASSERT_TRUE(graph.saveToFile(path.string()));
    const std::string before = readAll(path);
    ASSERT_NE(before.find("First"), std::string::npos);

    ScriptGraph broken;
    broken.name = "\xD7";  // half a letter: JSON refuses it
    EXPECT_FALSE(broken.saveToFile(path.string()));
    EXPECT_EQ(readAll(path), before);

    graph.name = "Second";
    AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::TempWriteFailed);
    EXPECT_FALSE(graph.saveToFile(path.string())) << "a full disk was reported as saved";
    EXPECT_EQ(readAll(path), before);

    EXPECT_TRUE(graph.saveToFile(path.string()));
    EXPECT_NE(readAll(path).find("Second"), std::string::npos);
}
