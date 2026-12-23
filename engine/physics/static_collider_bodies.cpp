// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file static_collider_bodies.cpp
/// @brief Static collider bodies kept in step with the scene (3D_E-0796).
#include "physics/static_collider_bodies.h"
#include "physics/physics_world.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Vestige
{

namespace
{
/// False for an inside-out box (a min above its max) or one with a
/// non-finite corner: no collider, and Jolt asserts on it.
bool isColliderBox(const AABB& box)
{
    for (int a = 0; a < 3; ++a)
    {
        if (!std::isfinite(box.min[a]) || !std::isfinite(box.max[a]) || box.max[a] < box.min[a])
        {
            return false;
        }
    }
    return true;
}
} // namespace

std::uint64_t hashColliders(const std::vector<AABB>& colliders,
                            const std::vector<BodyTag>& tags)
{
    // FNV-1a over each box's six floats, then each tag, in order. The order
    // is the scene walk's, which only changes when the scene does.
    std::uint64_t hash = 14695981039346656037ULL;
    const auto mixBits = [&hash](std::uint32_t bits)
    {
        for (int i = 0; i < 4; ++i)
        {
            hash ^= (bits >> (8 * i)) & 0xFFu;
            hash *= 1099511628211ULL;
        }
    };
    const auto mix = [&mixBits](float f)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof bits);
        mixBits(bits);
    };
    for (const AABB& box : colliders)
    {
        mix(box.min.x); mix(box.min.y); mix(box.min.z);
        mix(box.max.x); mix(box.max.y); mix(box.max.z);
    }
    for (const BodyTag& tag : tags)
    {
        mixBits(tag.entity);
        mixBits(static_cast<std::uint32_t>(tag.material));
    }
    return hash;
}

bool StaticColliderBodies::update(PhysicsWorld& world, const std::vector<AABB>& colliders,
                                  const std::vector<BodyTag>& tags)
{
    if (m_boxRemoved)
    {
        m_sync.markBuilt(hashColliders(m_builtColliders, m_builtTags));
        m_boxRemoved = false;
    }
    if (!m_sync.shouldRebuild(hashColliders(colliders, tags)))
    {
        return false;
    }
    rebuild(world, colliders, tags);
    return true;
}

void StaticColliderBodies::rebuild(PhysicsWorld& world, const std::vector<AABB>& colliders,
                                   const std::vector<BodyTag>& tags)
{
    m_sync.markBuilt(hashColliders(colliders, tags));
    clear(world);
    m_builtColliders = colliders;
    m_builtTags = tags;
    m_boxRemoved = false;
    m_failedCount = 0;

    for (size_t i = 0; i < colliders.size(); ++i)
    {
        const AABB& box = colliders[i];
        if (!isColliderBox(box))
        {
            continue;
        }
        // A thin or flat box keeps its real size: BoxShape lowers its convex
        // radius to the smallest half-extent itself, and a zero-thickness box
        // still collides.
        const glm::vec3 halfExtents = box.getSize() * 0.5f;
        JPH::BoxShape* const shape = new JPH::BoxShape(
            JPH::Vec3(halfExtents.x, halfExtents.y, halfExtents.z));
        const JPH::BodyID id = world.createStaticBody(shape, box.getCenter());
        if (id.IsInvalid())
        {
            ++m_failedCount;  // The world logged why (its body limit).
            continue;
        }
        if (i < tags.size())
        {
            world.setBodyTags(id, tags[i].entity, tags[i].material);
        }
        m_bodies.push_back(id);
    }
}

void StaticColliderBodies::removeBoxesOf(PhysicsWorld& world, EntityId entity)
{
    const auto isIts = [entity](const BodyTag& tag) { return tag.entity == entity; };
    if (entity == 0 || std::none_of(m_builtTags.begin(), m_builtTags.end(), isIts))
    {
        return;
    }
    m_bodies.erase(std::remove_if(m_bodies.begin(), m_bodies.end(), [&](JPH::BodyID id)
    {
        if (world.getBodyEntity(id) != entity)
        {
            return false;
        }
        world.destroyBody(id);
        return true;
    }), m_bodies.end());

    std::size_t kept = 0;
    for (std::size_t i = 0; i < m_builtColliders.size(); ++i)
    {
        if (i >= m_builtTags.size() || !isIts(m_builtTags[i]))
        {
            m_builtColliders[kept++] = m_builtColliders[i];
        }
    }
    m_builtColliders.resize(kept);
    m_builtTags.erase(std::remove_if(m_builtTags.begin(), m_builtTags.end(), isIts),
                      m_builtTags.end());
    m_boxRemoved = true;
}

void StaticColliderBodies::clear(PhysicsWorld& world)
{
    for (const JPH::BodyID id : m_bodies)
    {
        world.destroyBody(id);
    }
    m_bodies.clear();
}

} // namespace Vestige
