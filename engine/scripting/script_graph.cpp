// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_graph.cpp
/// @brief ScriptGraph implementation — node/connection management and JSON I/O.
#include "scripting/script_graph.h"
#include "core/logger.h"
#include "utils/json_number.h"
#include "utils/json_size_cap.h"
#include "utils/path_sandbox.h"
#include "utils/atomic_write.h"
#include "utils/utf8.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Vestige
{

namespace
{

void warnTextCut(const std::string& what)
{
    Logger::warning("[ScriptGraph] " + what + " is longer than " +
                    std::to_string(ScriptGraph::MAX_STRING_BYTES) +
                    " bytes — the rest is cut");
}

/// @brief Cuts a string to MAX_STRING_BYTES, to prevent memory abuse via
/// crafted .vscript files, with a warning that names @a what and @a id (0 for
/// something that has no id).
std::string clampString(std::string s, const char* what, uint32_t id = 0)
{
    if (s.size() > ScriptGraph::MAX_STRING_BYTES)
    {
        warnTextCut(id == 0 ? what : what + (" " + std::to_string(id)));
    }
    return utf8::truncated(std::move(s), ScriptGraph::MAX_STRING_BYTES);
}

/// @brief Whether ScriptValue::fromJson cuts the text in @a value.
bool holdsTooLongText(const nlohmann::json& value)
{
    const auto it = value.find("value");
    return it != value.end() && it->is_string() &&
           it->get_ref<const std::string&>().size() > ScriptGraph::MAX_STRING_BYTES;
}

/// @brief Whether each entry of the list @a listKey holds usable ids under
/// @a idKeys. A missing id is left to validate().
bool idsAreInRange(const nlohmann::json& graph, const char* listKey,
                   std::initializer_list<const char*> idKeys)
{
    const auto list = graph.find(listKey);
    if (list == graph.end())
    {
        return true;
    }
    for (const auto& entry : *list)
    {
        for (const char* key : idKeys)
        {
            uint32_t id = 0;
            const auto it = entry.find(key);
            if (it != entry.end() && it->is_number() &&
                !JsonNumber::toInt(*it, id))
            {
                return false;
            }
        }
    }
    return true;
}

/// @brief Why a parsed .vscript must not be loaded, or an empty string. Checks
/// the format version, that nodes, connections and variables are lists within
/// their caps, and that ids are in range: loading only some of the entries, or
/// a node under another id, would lose work at the next save. Texts that are
/// too long do not refuse the file; fromJson cuts them with a warning.
std::string refusalReason(const nlohmann::json& j)
{
    // Of the wrong size counts as newer; of the wrong type throws.
    const int64_t version = JsonNumber::valueOr(
        j, "version", j.contains("version") ? std::numeric_limits<int64_t>::max() : int64_t{1});
    if (version > ScriptGraph::CURRENT_VERSION)
    {
        return "format version " + std::to_string(version) +
               " is newer than this engine reads (" +
               std::to_string(ScriptGraph::CURRENT_VERSION) + ")";
    }

    const std::pair<const char*, size_t> caps[] = {
        {"nodes", ScriptGraph::MAX_NODES},
        {"connections", ScriptGraph::MAX_CONNECTIONS},
        {"variables", ScriptGraph::MAX_VARIABLES},
    };
    for (const auto& [key, cap] : caps)
    {
        const auto it = j.find(key);
        if (it == j.end())
        {
            continue;
        }
        if (!it->is_array())
        {
            return std::string("\"") + key + "\" is not a list";
        }
        if (it->size() > cap)
        {
            return std::to_string(it->size()) + " " + key + ", more than the " +
                   std::to_string(cap) + " allowed";
        }
    }
    if (!idsAreInRange(j, "nodes", {"id"}) ||
        !idsAreInRange(j, "connections", {"id", "srcNode", "tgtNode"}))
    {
        return "a node or connection id is out of range";
    }
    return {};
}

/// @brief The highest id a loaded graph keeps. Half of all numbers stay free
/// above it, so ids handed out while editing never run out: past the last one
/// they would start at 0 again, on ids in use.
constexpr uint32_t MAX_KEPT_ID = std::numeric_limits<uint32_t>::max() / 2;

/// @brief Gives each id above MAX_KEPT_ID a free number, always the same one,
/// so what refers to the id still does. Lower ids stay: the script editor
/// remembers under a node's id where it was dragged to.
class HighIdMover
{
public:
    /// @param inUse Every id in the graph, those that links refer to included.
    /// @param nextId The graph's counter. Numbers from there on were never
    ///   given out, so nothing is remembered under them.
    HighIdMover(std::unordered_set<uint32_t> inUse, uint32_t nextId)
        : m_inUse(std::move(inUse))
        , m_next(nextId)
    {
    }

    uint32_t operator()(uint32_t id)
    {
        if (id <= MAX_KEPT_ID)
        {
            return id;
        }
        const auto [entry, isNew] = m_moved.emplace(id, 0);
        if (isNew)
        {
            entry->second = takeFreeNumber();
        }
        return entry->second;
    }

private:
    uint32_t takeFreeNumber()
    {
        // Ends: a graph holds far fewer ids than there are numbers.
        while (m_next == 0 || m_next > MAX_KEPT_ID || m_inUse.count(m_next) > 0)
        {
            m_next = m_next >= MAX_KEPT_ID ? 1 : m_next + 1;
        }
        return m_next++;
    }

    std::unordered_set<uint32_t> m_inUse;
    std::unordered_map<uint32_t, uint32_t> m_moved;
    uint32_t m_next;
};

/// @brief The highest id in a list of nodes or connections, or 0.
template <typename T>
uint32_t highestId(const std::vector<T>& entries)
{
    uint32_t highest = 0;
    for (const T& entry : entries)
    {
        highest = std::max(highest, entry.id);
    }
    return highest;
}

/// @brief The id to hand out next. A missing or stale counter would hand out
/// one already in use; one too high would soon run out of numbers.
uint32_t repairedCounter(uint32_t counter, uint32_t highest, const std::string& what)
{
    if (counter > MAX_KEPT_ID)
    {
        Logger::warning("[ScriptGraph] The next " + what + " id, " + std::to_string(counter) +
                        ", is too high; counting on from the highest id in use");
        counter = 0;
    }
    return std::max(counter, highest + 1);
}

/// @brief Makes sure new nodes and connections get ids that are free and that
/// a saved file may hold.
void makeRoomForNewIds(ScriptGraph& graph)
{
    if (highestId(graph.nodes) > MAX_KEPT_ID)
    {
        Logger::warning("[ScriptGraph] The node ids of '" + graph.name +
                        "' left no room for new ones; the highest were given lower ids");
        std::unordered_set<uint32_t> inUse;
        for (const ScriptNodeDef& node : graph.nodes)
        {
            inUse.insert(node.id);
        }
        for (const ScriptConnection& c : graph.connections)
        {
            inUse.insert({c.sourceNode, c.targetNode});
        }
        HighIdMover moved(std::move(inUse), graph.nextNodeId);
        for (ScriptNodeDef& node : graph.nodes)
        {
            node.id = moved(node.id);
        }
        for (ScriptConnection& c : graph.connections)
        {
            c.sourceNode = moved(c.sourceNode);
            c.targetNode = moved(c.targetNode);
        }
    }
    if (highestId(graph.connections) > MAX_KEPT_ID)
    {
        Logger::warning("[ScriptGraph] The connection ids of '" + graph.name +
                        "' left no room for new ones; the highest were given lower ids");
        std::unordered_set<uint32_t> inUse;
        for (const ScriptConnection& c : graph.connections)
        {
            inUse.insert(c.id);
        }
        HighIdMover moved(std::move(inUse), graph.nextConnectionId);
        for (ScriptConnection& c : graph.connections)
        {
            c.id = moved(c.id);
        }
    }
    graph.nextNodeId = repairedCounter(graph.nextNodeId, highestId(graph.nodes), "node");
    graph.nextConnectionId =
        repairedCounter(graph.nextConnectionId, highestId(graph.connections), "connection");
}

} // namespace

// ---------------------------------------------------------------------------
// Node management
// ---------------------------------------------------------------------------

uint32_t ScriptGraph::addNode(const std::string& typeName, float posX, float posY)
{
    ScriptNodeDef node;
    node.id = nextNodeId++;
    node.typeName = typeName;
    node.posX = posX;
    node.posY = posY;
    nodes.push_back(std::move(node));
    return nodes.back().id;
}

bool ScriptGraph::removeNode(uint32_t nodeId)
{
    auto nodeIt = std::find_if(nodes.begin(), nodes.end(),
        [nodeId](const ScriptNodeDef& n) { return n.id == nodeId; });

    if (nodeIt == nodes.end())
    {
        return false;
    }

    // Remove all connections involving this node
    connections.erase(
        std::remove_if(connections.begin(), connections.end(),
            [nodeId](const ScriptConnection& c)
            {
                return c.sourceNode == nodeId || c.targetNode == nodeId;
            }),
        connections.end());

    nodes.erase(nodeIt);
    return true;
}

ScriptNodeDef* ScriptGraph::findNode(uint32_t nodeId)
{
    for (auto& node : nodes)
    {
        if (node.id == nodeId)
        {
            return &node;
        }
    }
    return nullptr;
}

const ScriptNodeDef* ScriptGraph::findNode(uint32_t nodeId) const
{
    for (const auto& node : nodes)
    {
        if (node.id == nodeId)
        {
            return &node;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Connection management
// ---------------------------------------------------------------------------

uint32_t ScriptGraph::addConnection(uint32_t srcNode, const std::string& srcPin,
                                    uint32_t tgtNode, const std::string& tgtPin)
{
    // Self-connection check
    if (srcNode == tgtNode)
    {
        return 0;
    }

    // Validate source and target nodes exist
    if (!findNode(srcNode) || !findNode(tgtNode))
    {
        return 0;
    }

    // AUDIT.md §M5 / FIXPLAN: clamp pin names on the editor path too.
    // The on-disk load routes through clampString in fromJson (see below);
    // the editor previously did not, leaving unbounded pin-name growth
    // possible via repeated addConnection calls from a scripted editor
    // action.
    const std::string clampedSrcPin = clampString(srcPin, "Output pin name on node", srcNode);
    const std::string clampedTgtPin = clampString(tgtPin, "Input pin name on node", tgtNode);

    // Duplicate check
    for (const auto& c : connections)
    {
        if (c.sourceNode == srcNode && c.sourcePin == clampedSrcPin &&
            c.targetNode == tgtNode && c.targetPin == clampedTgtPin)
        {
            return 0;
        }
    }

    // Check that target input does not already have a connection
    // (each input pin accepts only one connection)
    for (const auto& c : connections)
    {
        if (c.targetNode == tgtNode && c.targetPin == clampedTgtPin)
        {
            return 0;
        }
    }

    ScriptConnection conn;
    conn.id = nextConnectionId++;
    conn.sourceNode = srcNode;
    conn.sourcePin = clampedSrcPin;
    conn.targetNode = tgtNode;
    conn.targetPin = clampedTgtPin;
    connections.push_back(conn);
    return conn.id;
}

bool ScriptGraph::removeConnection(uint32_t connectionId)
{
    auto it = std::find_if(connections.begin(), connections.end(),
        [connectionId](const ScriptConnection& c) { return c.id == connectionId; });

    if (it == connections.end())
    {
        return false;
    }

    connections.erase(it);
    return true;
}

std::vector<const ScriptConnection*> ScriptGraph::getNodeConnections(
    uint32_t nodeId) const
{
    std::vector<const ScriptConnection*> result;
    for (const auto& c : connections)
    {
        if (c.sourceNode == nodeId || c.targetNode == nodeId)
        {
            result.push_back(&c);
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

bool ScriptGraph::validate(std::string& errorOut) const
{
    std::unordered_set<uint32_t> nodeIds;
    nodeIds.reserve(nodes.size());
    for (const auto& node : nodes)
    {
        if (!nodeIds.insert(node.id).second)
        {
            errorOut = "Duplicate node ID: " + std::to_string(node.id);
            return false;
        }
    }

    // Check all connections reference valid nodes
    for (const auto& c : connections)
    {
        if (nodeIds.count(c.sourceNode) == 0)
        {
            errorOut = "Connection " + std::to_string(c.id) +
                       " references missing source node " +
                       std::to_string(c.sourceNode);
            return false;
        }
        if (nodeIds.count(c.targetNode) == 0)
        {
            errorOut = "Connection " + std::to_string(c.id) +
                       " references missing target node " +
                       std::to_string(c.targetNode);
            return false;
        }
    }

    return true;
}

// ---------------------------------------------------------------------------
// JSON serialization
// ---------------------------------------------------------------------------

nlohmann::json ScriptGraph::toJson() const
{
    nlohmann::json j;
    j["version"] = version;
    j["name"] = name;
    j["nextNodeId"] = nextNodeId;
    j["nextConnectionId"] = nextConnectionId;

    // Nodes
    auto& nodesArr = j["nodes"] = nlohmann::json::array();
    for (const auto& node : nodes)
    {
        nlohmann::json nj;
        nj["id"] = node.id;
        nj["type"] = node.typeName;
        nj["posX"] = node.posX;
        nj["posY"] = node.posY;

        if (!node.properties.empty())
        {
            nlohmann::json props = nlohmann::json::object();
            for (const auto& [key, val] : node.properties)
            {
                props[key] = val.toJson();
            }
            nj["properties"] = props;
        }

        nodesArr.push_back(nj);
    }

    // Connections
    auto& connsArr = j["connections"] = nlohmann::json::array();
    for (const auto& c : connections)
    {
        nlohmann::json cj;
        cj["id"] = c.id;
        cj["srcNode"] = c.sourceNode;
        cj["srcPin"] = c.sourcePin;
        cj["tgtNode"] = c.targetNode;
        cj["tgtPin"] = c.targetPin;
        connsArr.push_back(cj);
    }

    // Variables
    auto& varsArr = j["variables"] = nlohmann::json::array();
    for (const auto& v : variables)
    {
        varsArr.push_back(v.toJson());
    }

    return j;
}

ScriptGraph ScriptGraph::fromJson(const nlohmann::json& j)
{
    ScriptGraph graph;
    graph.version = JsonNumber::valueOr(j, "version", 1);
    graph.name = clampString(j.value("name", std::string{}), "The graph name");
    graph.nextNodeId = JsonNumber::valueOr(j, "nextNodeId", uint32_t{1});
    graph.nextConnectionId = JsonNumber::valueOr(j, "nextConnectionId", uint32_t{1});

    // Nodes — cap count to reject crafted graphs that would exhaust memory.
    if (j.contains("nodes") && j["nodes"].is_array())
    {
        const auto& nodesArr = j["nodes"];
        if (nodesArr.size() > MAX_NODES)
        {
            Logger::error("[ScriptGraph] Node count " +
                          std::to_string(nodesArr.size()) +
                          " exceeds MAX_NODES (" + std::to_string(MAX_NODES) +
                          ") — truncating");
        }
        const size_t nodeLimit = std::min<size_t>(nodesArr.size(), MAX_NODES);
        graph.nodes.reserve(nodeLimit);
        for (size_t i = 0; i < nodeLimit; ++i)
        {
            const auto& nj = nodesArr[i];
            ScriptNodeDef node;
            node.id = JsonNumber::valueOr(nj, "id", uint32_t{0});
            node.typeName = clampString(nj.value("type", std::string{}),
                                        "Type name of node", node.id);
            node.posX = JsonNumber::valueOr(nj, "posX", 0.0f);
            node.posY = JsonNumber::valueOr(nj, "posY", 0.0f);

            if (nj.contains("properties") && nj["properties"].is_object())
            {
                for (auto it = nj["properties"].begin();
                     it != nj["properties"].end(); ++it)
                {
                    std::string key = clampString(
                        it.key(), "A property name of node", node.id);
                    node.properties[key] = ScriptValue::fromJson(it.value());
                    if (holdsTooLongText(it.value()))
                    {
                        warnTextCut("Property '" + key + "' of node " +
                                    std::to_string(node.id));
                    }
                }
            }

            graph.nodes.push_back(std::move(node));
        }
    }

    // Connections — cap count.
    if (j.contains("connections") && j["connections"].is_array())
    {
        const auto& connsArr = j["connections"];
        if (connsArr.size() > MAX_CONNECTIONS)
        {
            Logger::error("[ScriptGraph] Connection count " +
                          std::to_string(connsArr.size()) +
                          " exceeds MAX_CONNECTIONS (" +
                          std::to_string(MAX_CONNECTIONS) + ") — truncating");
        }
        const size_t connLimit = std::min<size_t>(connsArr.size(),
                                                   MAX_CONNECTIONS);
        graph.connections.reserve(connLimit);
        for (size_t i = 0; i < connLimit; ++i)
        {
            const auto& cj = connsArr[i];
            ScriptConnection c;
            c.id = JsonNumber::valueOr(cj, "id", uint32_t{0});
            c.sourceNode = JsonNumber::valueOr(cj, "srcNode", uint32_t{0});
            c.sourcePin = clampString(cj.value("srcPin", std::string{}),
                                      "Output pin name on node", c.sourceNode);
            c.targetNode = JsonNumber::valueOr(cj, "tgtNode", uint32_t{0});
            c.targetPin = clampString(cj.value("tgtPin", std::string{}),
                                      "Input pin name on node", c.targetNode);
            graph.connections.push_back(c);
        }
    }

    // Variables — cap count.
    if (j.contains("variables") && j["variables"].is_array())
    {
        const auto& varsArr = j["variables"];
        if (varsArr.size() > MAX_VARIABLES)
        {
            Logger::error("[ScriptGraph] Variable count " +
                          std::to_string(varsArr.size()) +
                          " exceeds MAX_VARIABLES (" +
                          std::to_string(MAX_VARIABLES) + ") — truncating");
        }
        const size_t varLimit = std::min<size_t>(varsArr.size(), MAX_VARIABLES);
        graph.variables.reserve(varLimit);
        for (size_t i = 0; i < varLimit; ++i)
        {
            graph.variables.push_back(VariableDef::fromJson(varsArr[i]));
            const auto defaultIt = varsArr[i].find("default");
            if (defaultIt != varsArr[i].end() && holdsTooLongText(*defaultIt))
            {
                warnTextCut("Default of variable '" +
                            utf8::truncated(graph.variables.back().name, MAX_STRING_BYTES) + "'");
            }
        }
    }

    makeRoomForNewIds(graph);
    return graph;
}

// ---------------------------------------------------------------------------
// File I/O
// ---------------------------------------------------------------------------

ScriptGraph ScriptGraph::loadFromFile(const std::string& filePath,
                                      const std::filesystem::path& assetRoot)
{
    // The real path, after links are followed, must be a .vscript file
    // inside the asset root.
    const std::string safePath = PathSandbox::resolveUriIntoBase(assetRoot, filePath);
    if (safePath.empty() || std::filesystem::path(safePath).extension() != ".vscript")
    {
        Logger::error("[ScriptGraph] Rejected path (outside the asset root or not .vscript): "
                      + Logger::fileNameForLog(filePath));
        return {};
    }
    return loadFromChosenFile(safePath).value_or(ScriptGraph{});
}

std::optional<ScriptGraph> ScriptGraph::loadFromChosenFile(const std::string& filePath)
{
    // The byte cap runs before the parse (3D_E-1036); MAX_NODES and the
    // other caps only see the parsed tree.
    auto parsed = JsonSizeCap::loadJsonWithSizeCap(
        filePath, "[ScriptGraph]", MAX_FILE_BYTES, true);
    if (!parsed)
    {
        return {};
    }

    try
    {
        const nlohmann::json& j = *parsed;
        if (const std::string reason = refusalReason(j); !reason.empty())
        {
            Logger::error("[ScriptGraph] Refused " + Logger::fileNameForLog(filePath) + ": " + reason);
            return {};
        }
        auto graph = fromJson(j);

        // Post-load validation: reject graphs with dangling connections or
        // duplicate node IDs rather than failing opaquely during execution.
        std::string validateErr;
        if (!graph.validate(validateErr))
        {
            Logger::error("[ScriptGraph] Validation failed for " + Logger::fileNameForLog(filePath) +
                          ": " + validateErr);
            return {};
        }

        Logger::info("[ScriptGraph] Loaded: " + Logger::fileNameForLog(filePath) + " (" +
                     std::to_string(graph.nodes.size()) + " nodes, " +
                     std::to_string(graph.connections.size()) + " connections)");
        return graph;
    }
    catch (const nlohmann::json::exception& e)
    {
        Logger::error("[ScriptGraph] Parse error in " + Logger::fileNameForLog(filePath) + ": " + e.what());
        return {};
    }
}

bool ScriptGraph::saveToFile(const std::string& filePath) const
{
    // The whole text first: a throw must not have touched the user's file.
    std::string text;
    try
    {
        text = toJson().dump(4);
    }
    catch (const std::exception& e)
    {
        Logger::error("[ScriptGraph] Not saved: " + Logger::fileNameForLog(filePath) + ": " + e.what());
        return false;
    }
    const AtomicWrite::Status status = AtomicWrite::writeFile(filePath, text);
    if (status != AtomicWrite::Status::Ok)
    {
        Logger::error("[ScriptGraph] Not saved: " + Logger::fileNameForLog(filePath) + ": "
                      + AtomicWrite::describe(status));
        return false;
    }
    Logger::info("[ScriptGraph] Saved: " + Logger::fileNameForLog(filePath));
    return true;
}

} // namespace Vestige
