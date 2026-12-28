// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_instance.cpp
/// @brief ScriptInstance implementation.
#include "scripting/script_instance.h"

#include "core/logger.h"
#include "scripting/scripting_system.h"

#include <algorithm>
#include <cassert>
#include <string>

namespace Vestige
{

namespace
{

/// @brief A number no other call has returned. Never 0, which means "not
/// initialized yet". Main thread only, like everything in this class.
uint32_t nextGeneration()
{
    static uint32_t s_last = 0;
    return ++s_last;
}

} // namespace

ScriptInstance::~ScriptInstance()
{
    if (m_runningChains > 0)
    {
        // Too late to prevent: the chain goes on with this object's memory.
        Logger::error("[ScriptInstance] Script '" + m_graph->name +
                      "' was destroyed by its own running chain; what follows may crash");
        assert(!"a script must not be destroyed while its chain runs");
    }
    if (m_registeredWith)
    {
        m_registeredWith->unregisterInstance(*this);
    }
}

void ScriptInstance::initialize(const ScriptGraph& graph, uint32_t entityId)
{
    if (m_runningChains > 0)
    {
        // The chain is walking the lists that this would clear.
        Logger::error("[ScriptInstance] Script '" + m_graph->name +
                      "' was initialized by its own running chain; it stays as it was");
        assert(!"a script must not be initialized while its chain runs");
        return;
    }
    if (m_registeredWith)
    {
        m_registeredWith->unregisterInstance(*this);
    }
    m_graph = &graph;
    m_entityId = entityId;
    m_active = false;
    m_nodeInstances.clear();
    m_graphBlackboard.clear();
    m_pendingActions.clear();
    m_pendingLimitReported = false;
    m_noEntityStoreReported = false;
    m_subscriptions.clear();

    // Callbacks captured under a previous generation see the mismatch and
    // drop rather than dereference nodeId into the rebuilt instance
    // (AUDIT.md §H9, FIXPLAN D4).
    m_generation = nextGeneration();

    // Create runtime node instances from the graph definition
    for (const auto& nodeDef : graph.nodes)
    {
        ScriptNodeInstance inst;
        inst.nodeId = nodeDef.id;
        inst.typeName = nodeDef.typeName;
        inst.properties = nodeDef.properties;
        m_nodeInstances[nodeDef.id] = std::move(inst);
    }

    // Initialize graph-scope variables with their defaults
    for (const auto& varDef : graph.variables)
    {
        if (varDef.scope == VariableScope::GRAPH)
        {
            m_graphBlackboard.set(varDef.name, varDef.defaultValue);
        }
    }

    rebuildCaches();
}

void ScriptInstance::rebuildCaches()
{
    m_typeIndex.clear();
    m_outputByNode.clear();
    m_inputByNode.clear();

    if (!m_graph)
    {
        return;
    }

    // Generalised type → node-ids index (audit M9). Subsumes the OnUpdate-only
    // cache from Batch 2 H3: every type that appears in the graph gets its
    // own entry, looked up via nodesByType(typeName). A graph with N nodes
    // costs O(N) to build once and O(1) per query thereafter.
    for (const auto& [id, inst] : m_nodeInstances)
    {
        m_typeIndex[inst.typeName].push_back(id);
    }

    // Connection indices. Connections are immutable after load, so building
    // an index once at init is cheap and collapses the pin-lookup hot path
    // from O(total-connections) to O(pins-per-node) (audit H4). Pin names
    // get interned to PinId here so subsequent lookups compare integers
    // rather than strings (audit M10).
    for (const auto& c : m_graph->connections)
    {
        m_outputByNode[c.sourceNode].push_back({internPin(c.sourcePin), &c});
        m_inputByNode[c.targetNode].push_back({internPin(c.targetPin), &c});
    }
}

ScriptNodeInstance* ScriptInstance::getNodeInstance(uint32_t nodeId)
{
    auto it = m_nodeInstances.find(nodeId);
    return it != m_nodeInstances.end() ? &it->second : nullptr;
}

const ScriptNodeInstance* ScriptInstance::getNodeInstance(uint32_t nodeId) const
{
    auto it = m_nodeInstances.find(nodeId);
    return it != m_nodeInstances.end() ? &it->second : nullptr;
}

Blackboard& ScriptInstance::blackboard(VariableScope scope)
{
    Blackboard* shared = nullptr;
    switch (scope)
    {
    case VariableScope::ENTITY:      shared = m_shared.entity; break;
    case VariableScope::SCENE:       shared = m_shared.scene; break;
    case VariableScope::APPLICATION: shared = m_shared.application; break;
    case VariableScope::FLOW:
    case VariableScope::GRAPH:
    case VariableScope::SAVED:       break;
    }
    if (scope == VariableScope::ENTITY && !shared && !m_noEntityStoreReported)
    {
        m_noEntityStoreReported = true;
        Logger::warning("[ScriptInstance] Graph '" + (m_graph ? m_graph->name : std::string())
                        + "' has no entity store: its entity variables are not shared "
                          "with the entity's other scripts");
    }
    return shared ? *shared : m_graphBlackboard;
}

void ScriptInstance::addLatentAction(PendingLatentAction action)
{
    const auto isSameNode = [&action](const PendingLatentAction& waiting)
    { return waiting.nodeId == action.nodeId; };
    const size_t waiting = m_pendingActions.size();
    const bool isFull = waiting >= MAX_PENDING_ACTIONS
        || (waiting >= MAX_PENDING_ACTIONS_PER_NODE
            && static_cast<size_t>(std::count_if(m_pendingActions.begin(), m_pendingActions.end(),
                                                 isSameNode)) >= MAX_PENDING_ACTIONS_PER_NODE);
    if (isFull)
    {
        if (!m_pendingLimitReported)
        {
            m_pendingLimitReported = true;
            Logger::warning("[ScriptInstance] Too many waiting actions in graph '"
                            + (m_graph ? m_graph->name : std::string()) + "': node "
                            + std::to_string(action.nodeId)
                            + " starts waits faster than they end. New ones are dropped.");
        }
        return;
    }
    m_pendingActions.push_back(std::move(action));
}

void ScriptInstance::addSubscription(uint32_t subscriptionId)
{
    m_subscriptions.push_back(subscriptionId);
}

const std::vector<uint32_t>& ScriptInstance::nodesByType(
    const std::string& typeName) const
{
    auto it = m_typeIndex.find(typeName);
    if (it != m_typeIndex.end())
    {
        return it->second;
    }
    // Stable empty result so callers can iterate without nullptr-checking
    // or worrying about missing-type cases.
    static const std::vector<uint32_t> empty;
    return empty;
}

std::vector<uint32_t> ScriptInstance::findNodesByType(
    const std::string& typeName) const
{
    // By-value compat shim for tests / older code; copies from the cache.
    return nodesByType(typeName);
}

const std::vector<uint32_t>& ScriptInstance::updateNodes() const
{
    return nodesByType("OnUpdate");
}

const ScriptConnection* ScriptInstance::findOutputConnection(
    uint32_t nodeId, PinId pinId) const
{
    auto it = m_outputByNode.find(nodeId);
    if (it == m_outputByNode.end())
    {
        return nullptr;
    }
    for (const auto& pc : it->second)
    {
        if (pc.pin == pinId)
        {
            return pc.conn;
        }
    }
    return nullptr;
}

const ScriptConnection* ScriptInstance::findOutputConnection(
    uint32_t nodeId, const std::string& pinName) const
{
    return findOutputConnection(nodeId, internPin(pinName));
}

const ScriptConnection* ScriptInstance::findInputConnection(
    uint32_t nodeId, PinId pinId) const
{
    auto it = m_inputByNode.find(nodeId);
    if (it == m_inputByNode.end())
    {
        return nullptr;
    }
    for (const auto& pc : it->second)
    {
        if (pc.pin == pinId)
        {
            return pc.conn;
        }
    }
    return nullptr;
}

const ScriptConnection* ScriptInstance::findInputConnection(
    uint32_t nodeId, const std::string& pinName) const
{
    return findInputConnection(nodeId, internPin(pinName));
}

} // namespace Vestige
