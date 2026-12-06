// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_graph.h
/// @brief Script graph asset — the serializable definition of a visual script.
#pragma once

#include "scripting/blackboard.h"
#include "scripting/script_common.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief A complete visual script graph, serializable as a .vscript JSON asset.
///
/// Contains nodes, connections between them, and variable definitions. This is
/// the "template" from which ScriptInstance objects are created at runtime.
struct ScriptGraph
{
    static constexpr int CURRENT_VERSION = 1;

    // -- Deserialization safety caps (reject crafted .vscript files that would
    //    exhaust memory). See PHASE9E_AUDIT_REPORT C1/H6/H7/M7/M8.
    static constexpr size_t MAX_NODES        = 10'000;
    static constexpr size_t MAX_CONNECTIONS  = 100'000;
    static constexpr size_t MAX_VARIABLES    = 1'024;
    static constexpr size_t MAX_STRING_BYTES = 256;
    /// Largest graph file read; checked before parsing, as the caps above
    /// run only on the parsed tree.
    static constexpr std::uintmax_t MAX_FILE_BYTES = std::uintmax_t{16} * 1024 * 1024;

    int version = CURRENT_VERSION;
    std::string name;

    std::vector<ScriptNodeDef> nodes;
    std::vector<ScriptConnection> connections;
    std::vector<VariableDef> variables;

    // -- ID generation (for editor use) --
    uint32_t nextNodeId = 1;
    uint32_t nextConnectionId = 1;

    // -- Node management --

    /// @brief Add a node and assign it an ID.
    /// @return The assigned node ID.
    uint32_t addNode(const std::string& typeName, float posX = 0.0f,
                     float posY = 0.0f);

    /// @brief Remove a node and all its connections.
    bool removeNode(uint32_t nodeId);

    /// @brief Find a node by ID.
    ScriptNodeDef* findNode(uint32_t nodeId);
    const ScriptNodeDef* findNode(uint32_t nodeId) const;

    // -- Connection management --

    /// @brief Add a connection between two pins.
    /// @return Connection ID, or 0 if invalid.
    uint32_t addConnection(uint32_t srcNode, const std::string& srcPin,
                           uint32_t tgtNode, const std::string& tgtPin);

    /// @brief Remove a connection by ID.
    bool removeConnection(uint32_t connectionId);

    /// @brief Find all connections involving a specific node.
    std::vector<const ScriptConnection*> getNodeConnections(uint32_t nodeId) const;

    // -- Validation --

    /// @brief Validate graph structure (no missing node references, etc.).
    /// @param errorOut Receives error description on failure.
    bool validate(std::string& errorOut) const;

    // -- Serialization --

    nlohmann::json toJson() const;
    static ScriptGraph fromJson(const nlohmann::json& j);

    /// @brief Load a ScriptGraph from a .vscript path read from data (a scene
    /// or another file). @a filePath is relative to @a assetRoot; it is refused
    /// unless it is rooted nowhere, ends in `.vscript` and, with links
    /// followed, stays inside @a assetRoot.
    static ScriptGraph loadFromFile(const std::string& filePath,
                                    const std::filesystem::path& assetRoot);

    /// @brief Load a ScriptGraph from a path the user picked in a file dialog.
    /// The pick is trusted, so any path is accepted (user decision 2026-11-11).
    /// @return The graph, or nullopt when the file cannot be opened, parsed or
    ///         validated. An empty graph is a valid result, not a failure.
    static std::optional<ScriptGraph> loadFromChosenFile(const std::string& filePath);

    /// @brief Save this ScriptGraph to a .vscript file. The path is the user's
    /// own pick (the editor's Save As), so it is not restricted.
    bool saveToFile(const std::string& filePath) const;
};

} // namespace Vestige
