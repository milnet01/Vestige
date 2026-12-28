// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file script_component.h
/// @brief Entity component that attaches visual scripts to an entity.
#pragma once

#include "scripting/blackboard.h"
#include "scripting/script_instance.h"

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class ScriptingSystem;

/// @brief Component that holds one or more visual script instances on an entity.
///
/// Each entity with gameplay scripting has a ScriptComponent. The component
/// owns ScriptInstance objects (one per attached graph) and an entity-scope
/// Blackboard shared across all scripts on this entity.
class ScriptComponent
{
public:
    /// @brief Add a script by graph asset path.
    /// The graph is not loaded here. Not wired yet: ScriptingSystem::onSceneLoad
    /// only logs and nothing reads ScriptComponent, so the script does not run.
    void addScript(const std::string& graphAssetPath);

    /// @brief Remove a script by index. A registered instance is unregistered
    ///        from @a scripting before it is destroyed. Not while a chain of
    ///        that script runs (see ScriptInstance).
    void removeScript(size_t index, ScriptingSystem& scripting);

    /// @brief Get the list of graph asset paths.
    const std::vector<std::string>& scriptPaths() const { return m_scriptPaths; }

    /// @brief Get the runtime instances (not populated yet: ScriptingSystem does not fill it).
    /// Each lives on the heap, so the address ScriptingSystem::registerInstance
    /// keeps survives this list growing or a script being removed.
    std::vector<std::unique_ptr<ScriptInstance>>& instances() { return m_instances; }
    const std::vector<std::unique_ptr<ScriptInstance>>& instances() const { return m_instances; }

    /// @brief Per-entity shared blackboard (Entity scope variables).
    Blackboard& entityBlackboard() { return m_entityBlackboard; }
    const Blackboard& entityBlackboard() const { return m_entityBlackboard; }

private:
    std::vector<std::string> m_scriptPaths;
    std::vector<std::unique_ptr<ScriptInstance>> m_instances;
    Blackboard m_entityBlackboard;
};

} // namespace Vestige
