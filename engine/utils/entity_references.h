// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file entity_references.h
/// @brief Keeps one entity's link to another through a save and a load.
#pragma once

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class Entity;

/// @brief A joint's other body and an IK target name an entity by its id. Ids
///        are handed out afresh on every load, so a saved id would name
///        nothing, or some other entity (3D_E-1425).
///
/// In a file, an entity that another one names carries a number of its own,
/// `"refId"`, and the field that names it holds that number. Numbers count up
/// from 1 in the order the file lists the entities, so saving a scene again
/// writes the same ones. Loading turns them back into ids. The fields covered
/// are the table in entity_references.cpp; a component that names an entity by
/// id adds a row there.
namespace EntityReferences
{

/// @brief Stands for a target that was not saved with the entity naming it.
///        No entity has this id, so a joint waits and an IK rests, where 0
///        would tie the joint to the world.
constexpr uint32_t MISSING_ENTITY = std::numeric_limits<uint32_t>::max();

/// @brief The number each named entity has in the file, by its id.
using FileNumbers = std::unordered_map<uint32_t, uint32_t>;

/// @brief Numbers every entity in @a roots' trees that another one there
///        names. Transient entities, which are not saved, get none.
FileNumbers numberTargets(const std::vector<const Entity*>& roots);

/// @brief Replaces the ids in an entity's saved `"components"` with
///        @a numbers. A target that has no number becomes MISSING_ENTITY,
///        with a warning that names @a entityName.
void writeFileNumbers(nlohmann::json& components, const FileNumbers& numbers,
                      const std::string& entityName);

/// @brief Points each link inside @a copy that names an entity of @a original's
///        tree at that entity's copy. A link to anything else stays.
/// @param copy What @a original.clone() returned, children in the same order.
void retargetCopy(const Entity& original, Entity& copy);

/// @brief Collects entities as they load, then turns their numbers into ids.
class Loader
{
public:
    /// @brief Notes @a entity's own number and whether it names another.
    ///        Call once its components exist.
    /// @param entityJson What @a entity was read from.
    void add(Entity& entity, const nlohmann::json& entityJson);

    /// @brief Call once, after every entity of the file has been added and
    ///        while all of them still exist.
    void resolve();

    /// @brief Notes the entity that carries the scene's active camera.
    void noteActiveCamera(uint32_t entityId) { m_activeCameraEntityId = entityId; }

    /// @brief The entity noted last, or 0 when the file marks none.
    uint32_t activeCameraEntityId() const { return m_activeCameraEntityId; }

    /// @brief Adds models or textures an entity of this load could not find.
    void addMissingAssets(int count) { m_missingAssets += count; }
    int missingAssets() const { return m_missingAssets; }

    /// @brief Adds fields of this load whose value could not be used.
    void addWarnings(int count) { m_warnings += count; }
    int warnings() const { return m_warnings; }

private:
    int m_missingAssets = 0;
    int m_warnings = 0;
    uint32_t m_activeCameraEntityId = 0;
    std::unordered_map<uint32_t, uint32_t> m_idByNumber;
    std::vector<Entity*> m_withReferences;
};

} // namespace EntityReferences
} // namespace Vestige
