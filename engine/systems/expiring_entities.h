// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file expiring_entities.h
/// @brief A bounded list of entities that go after a time.
#pragma once

#include "scene/entity.h"
#include "scene/scene.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Debris a system put in the scene: each entity goes after its time,
///        or sooner when too many are there, the oldest first.
class ExpiringEntities
{
public:
    void add(std::uint32_t entityId, float seconds) { m_entities.push_back({entityId, seconds}); }

    std::size_t size() const { return m_entities.size(); }
    bool empty() const { return m_entities.empty(); }

    bool contains(std::uint32_t entityId) const
    {
        return std::any_of(m_entities.begin(), m_entities.end(),
                           [entityId](const Expiring& entity) { return entity.id == entityId; });
    }

    /// @brief Forgets them without removing them, when their scene has gone.
    void forget() { m_entities.clear(); }

    /// @brief Counts down and removes those whose time is over.
    void update(Scene& scene, float deltaTime)
    {
        const auto expired = [&](Expiring& entity)
        {
            entity.secondsLeft -= deltaTime;
            if (entity.secondsLeft > 0.0f && scene.findEntityById(entity.id))
            {
                return false;
            }
            scene.removeEntity(entity.id);
            return true;
        };
        m_entities.erase(std::remove_if(m_entities.begin(), m_entities.end(), expired),
                         m_entities.end());
    }

    /// @brief Removes the oldest until at most @a most are left.
    void trimTo(Scene& scene, std::size_t most)
    {
        const std::size_t count = m_entities.size() > most ? m_entities.size() - most : 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            scene.removeEntity(m_entities[i].id);
        }
        m_entities.erase(m_entities.begin(),
                         m_entities.begin() + static_cast<std::ptrdiff_t>(count));
    }

private:
    struct Expiring
    {
        std::uint32_t id = 0;
        float secondsLeft = 0.0f;
    };

    std::vector<Expiring> m_entities;  ///< Oldest first.
};

} // namespace Vestige
