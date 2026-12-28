// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file entity_references.cpp
/// @brief EntityReferences implementation.
#include "utils/entity_references.h"

#include "animation/ik_component.h"
#include "core/logger.h"
#include "physics/joint_component.h"
#include "scene/entity.h"
#include "utils/json_number.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <unordered_set>

namespace Vestige::EntityReferences
{

namespace
{

/// One component field that holds another entity's id (0 = none).
struct ReferenceField
{
    const char* component;  ///< The component's name in the serializer registry.
    const char* key;        ///< The field's JSON key.
    uint32_t* (*find)(Entity&);
};

template <typename T, uint32_t T::*Field>
uint32_t* findField(Entity& entity)
{
    T* component = entity.getComponent<T>();
    return component ? &(component->*Field) : nullptr;
}

const ReferenceField REFERENCE_FIELDS[] = {
    {"Joint", "connectedEntityId", findField<JointComponent, &JointComponent::connectedEntityId>},
    {"IK", "targetEntityId", findField<IKComponent, &IKComponent::targetEntityId>},
};

/// Calls @a visit for each entity a file would hold, in the order it lists
/// them: @a entity itself, transient or not, and what is below it and not
/// transient, as the serializer writes them.
template <typename Visit>
void forEachSaved(const Entity& entity, const Visit& visit)
{
    visit(entity);
    for (const auto& child : entity.getChildren())
    {
        if (!child->isTransient())
        {
            forEachSaved(*child, visit);
        }
    }
}

/// Calls @a visit with each entity of @a original's tree and its copy.
template <typename Visit>
void forEachCopied(const Entity& original, Entity& copy, const Visit& visit)
{
    visit(original, copy);
    const auto& from = original.getChildren();
    const auto& to = copy.getChildren();
    for (size_t i = 0; i < from.size() && i < to.size(); ++i)
    {
        forEachCopied(*from[i], *to[i], visit);
    }
}

} // namespace

void retargetCopy(const Entity& original, Entity& copy)
{
    std::unordered_map<uint32_t, uint32_t> copyOf;
    forEachCopied(original, copy, [&copyOf](const Entity& from, const Entity& to)
    {
        copyOf.emplace(from.getId(), to.getId());
    });
    forEachCopied(original, copy, [&copyOf](const Entity&, Entity& to)
    {
        for (const ReferenceField& field : REFERENCE_FIELDS)
        {
            uint32_t* target = field.find(to);
            const auto found = target ? copyOf.find(*target) : copyOf.end();
            if (found != copyOf.end())
            {
                *target = found->second;
            }
        }
    });
}

FileNumbers numberTargets(const std::vector<const Entity*>& roots)
{
    std::unordered_set<uint32_t> targets;
    for (const Entity* root : roots)
    {
        forEachSaved(*root, [&targets](const Entity& entity)
        {
            for (const ReferenceField& field : REFERENCE_FIELDS)
            {
                // getComponent hands out a changeable field only from a
                // changeable entity; this only reads it.
                const uint32_t* id = field.find(const_cast<Entity&>(entity));
                if (id && *id != 0)
                {
                    targets.insert(*id);
                }
            }
        });
    }

    FileNumbers numbers;
    if (targets.empty())
    {
        return numbers;
    }
    for (const Entity* root : roots)
    {
        forEachSaved(*root, [&targets, &numbers](const Entity& entity)
        {
            if (targets.count(entity.getId()) != 0)
            {
                numbers.emplace(entity.getId(), static_cast<uint32_t>(numbers.size()) + 1);
            }
        });
    }
    return numbers;
}

void writeFileNumbers(nlohmann::json& components, const FileNumbers& numbers,
                      const std::string& entityName)
{
    for (const ReferenceField& field : REFERENCE_FIELDS)
    {
        const auto component = components.find(field.component);
        if (component == components.end())
        {
            continue;
        }
        nlohmann::json& value = (*component)[field.key];
        const uint32_t id = value.get<uint32_t>();
        if (id == 0)
        {
            continue;
        }
        const auto number = numbers.find(id);
        if (number != numbers.end())
        {
            value = number->second;
            continue;
        }
        value = MISSING_ENTITY;
        Logger::warning("Save: entity '" + entityName + "': the entity its "
                        + field.component + " names is not saved with it, so the link is lost");
    }
}

void Loader::add(Entity& entity, const nlohmann::json& entityJson)
{
    const auto own = entityJson.find("refId");
    uint32_t number = 0;
    if (own != entityJson.end() && JsonNumber::toInt(*own, number) && number != 0)
    {
        m_idByNumber.emplace(number, entity.getId());
    }
    const bool namesAnother = std::any_of(
        std::begin(REFERENCE_FIELDS), std::end(REFERENCE_FIELDS), [&entity](const ReferenceField& field)
        {
            const uint32_t* target = field.find(entity);
            return target && *target != 0;
        });
    if (namesAnother)
    {
        m_withReferences.push_back(&entity);
    }
}

void Loader::resolve()
{
    for (Entity* entity : m_withReferences)
    {
        for (const ReferenceField& field : REFERENCE_FIELDS)
        {
            uint32_t* target = field.find(*entity);
            if (!target || *target == 0)
            {
                continue;
            }
            const auto id = m_idByNumber.find(*target);
            if (id != m_idByNumber.end())
            {
                *target = id->second;
                continue;
            }
            *target = MISSING_ENTITY;
            Logger::warning("Load: entity '" + entity->getName() + "': the entity its "
                            + field.component + " names is not in the file; pick it again");
        }
    }
    m_withReferences.clear();
    m_idByNumber.clear();
}

} // namespace Vestige::EntityReferences
