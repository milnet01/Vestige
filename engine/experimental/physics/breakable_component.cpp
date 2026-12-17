// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file breakable_component.cpp
/// @brief BreakableComponent implementation.

#include "experimental/physics/breakable_component.h"
#include "core/logger.h"
#include "scene/entity.h"

#include <cstring>

namespace Vestige
{

namespace
{

/// Adds one float to an FNV-1a hash through its bit pattern, so the result is
/// the same with every standard library (std::hash<float> is not). +0 and -0
/// hash alike.
uint32_t hashFloatBits(uint32_t hash, float value)
{
    uint32_t bits = 0;
    if (value != 0.0f)
    {
        std::memcpy(&bits, &value, sizeof(bits));
    }
    for (int shift = 0; shift < 32; shift += 8)
    {
        hash ^= (bits >> shift) & 0xFFu;
        hash *= 16777619u;
    }
    return hash;
}

} // namespace

void BreakableComponent::update(float deltaTime)
{
    // Fragment lifetime tracking is handled externally by the scene/game code
    (void)deltaTime;
}

std::unique_ptr<Component> BreakableComponent::clone() const
{
    auto copy = std::make_unique<BreakableComponent>();
    copy->breakImpulse = breakImpulse;
    copy->fragmentCount = fragmentCount;
    copy->fragmentLifetime = fragmentLifetime;
    copy->fragmentMassDensity = fragmentMassDensity;
    copy->interiorMaterial = interiorMaterial;
    return copy;
}

bool BreakableComponent::fracture(const glm::vec3& impactPoint, const glm::vec3& impulse)
{
    if (m_fractured)
        return false;

    // Written as "not at least" so a NaN impulse does not break it either.
    if (!(glm::length(impulse) >= breakImpulse))
        return false;

    if (!m_sourceVertices.empty())
    {
        glm::vec3 impactLocal = impactPoint;
        if (const Entity* owner = getOwner())
        {
            impactLocal = glm::vec3(glm::inverse(owner->getWorldMatrix())
                                    * glm::vec4(impactPoint, 1.0f));
        }
        auto result = Fracture::fractureConvex(
            m_sourceVertices, m_sourceIndices, fragmentCount, impactLocal, m_fractureSeed);
        if (result.success)
        {
            m_fragments = std::move(result.fragments);
        }
    }

    // No mesh (or a refused one) and no fragments from setup: nothing to break into.
    if (m_fragments.empty())
        return false;

    m_fractured = true;

    Logger::info("Entity fractured at (" +
        std::to_string(impactPoint.x) + ", " +
        std::to_string(impactPoint.y) + ", " +
        std::to_string(impactPoint.z) + ")");
    return true;
}

void BreakableComponent::precomputeFragments(const std::vector<glm::vec3>& vertices,
                                              const std::vector<uint32_t>& indices)
{
    // A hash of the vertex data seeds the fracture, so the same mesh breaks
    // the same way on every platform.
    uint32_t seed = 2166136261u;  // FNV-1a offset basis
    for (const auto& v : vertices)
    {
        seed = hashFloatBits(seed, v.x);
        seed = hashFloatBits(seed, v.y);
        seed = hashFloatBits(seed, v.z);
    }
    m_fractureSeed = seed;

    // fractureConvex would cut a concave mesh down to the intersection of its
    // faces' half-spaces, which is not the object.
    if (!Fracture::isConvex(vertices, indices))
    {
        Logger::warning("Breakable mesh is not convex; it will not break");
        m_sourceVertices.clear();
        m_sourceIndices.clear();
        m_fragments.clear();
        return;
    }
    m_sourceVertices = vertices;
    m_sourceIndices = indices;

    // Use center of vertices as default impact point for pre-computation
    glm::vec3 center(0.0f);
    for (const auto& v : vertices)
    {
        center += v;
    }
    if (!vertices.empty())
    {
        center /= static_cast<float>(vertices.size());
    }

    auto result = Fracture::fractureConvex(
        vertices, indices, fragmentCount, center, m_fractureSeed);

    if (result.success)
    {
        m_fragments = std::move(result.fragments);
        Logger::info("Pre-computed " + std::to_string(m_fragments.size()) + " fracture fragments");
    }
    else
    {
        Logger::warning("Failed to pre-compute fracture fragments");
    }
}

} // namespace Vestige
