// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ground_probe.cpp
/// @brief findGround implementation.
#include "physics/ground_probe.h"

#include "physics/jolt_helpers.h"
#include "scene/entity.h"

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>

#include <algorithm>

namespace Vestige
{

namespace
{

bool isInBranch(const Entity& root, EntityId entity)
{
    const auto& children = root.getChildren();
    return root.getId() == entity
        || std::any_of(children.begin(), children.end(),
                       [entity](const auto& child) { return isInBranch(*child, entity); });
}

/// Lets a ray find what a character can stand on. See findGround().
class GroundFilter final : public JPH::BodyFilter
{
public:
    GroundFilter(const Entity* self, EntityId other) : m_self(self), m_other(other) {}

    bool ShouldCollideLocked(const JPH::Body& body) const override
    {
        // Only the parts of a ragdoll have a group filter.
        if (body.IsSensor() || body.GetCollisionGroup().GetGroupFilter() != nullptr)
        {
            return false;
        }
        const EntityId entity = unpackEntity(body.GetUserData());
        return entity == 0 || (entity != m_other && !(m_self && isInBranch(*m_self, entity)));
    }

private:
    const Entity* m_self;
    EntityId m_other;
};

/// True when @a body closes round @a from: what is above it there is a surface
/// seen from behind, as from inside a solid made of triangles.
bool isInside(const JPH::Body& body, const JPH::RVec3& from, const JPH::RayCastSettings& settings)
{
    const float up = body.GetWorldSpaceBounds().mMax.GetY() - static_cast<float>(from.GetY()) + 1.0f;
    if (up <= 0.0f)
    {
        return false;
    }
    const JPH::RRayCast ray(from, JPH::Vec3(0.0f, up, 0.0f));
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> nearest;
    body.GetTransformedShape().CastRay(ray, settings, nearest);
    return nearest.HadHit()
        && body.GetWorldSpaceSurfaceNormal(nearest.mHit.mSubShapeID2,
                                           ray.GetPointOnRay(nearest.mHit.mFraction)).GetY() > 0.0f;
}

} // namespace

std::optional<GroundHit> findGround(const PhysicsWorld& physics, const glm::vec3& from, float reach,
                                    const Entity* self, EntityId other)
{
    const JPH::PhysicsSystem& system = *physics.getSystem();
    const GroundFilter filter(self, other);
    JPH::RayCastSettings settings;
    settings.mTreatConvexAsSolid = false;  // it does not find what it starts in
    // A floor made of triangles is ground whichever way they are wound.
    settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
    constexpr int MOST_SOLIDS = 8;     // one inside or below another
    constexpr float STEP_PAST = 1e-3f;
    const float bottom = from.y - reach;
    float top = from.y;
    for (int i = 0; i < MOST_SOLIDS && top > bottom; ++i)
    {
        const JPH::RRayCast ray(JPH::RVec3(from.x, top, from.z), JPH::Vec3(0.0f, bottom - top, 0.0f));
        JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> nearest;
        system.GetNarrowPhaseQuery().CastRay(ray, settings, nearest, JPH::BroadPhaseLayerFilter{},
                                             JPH::ObjectLayerFilter{}, filter);
        if (!nearest.HadHit())
        {
            return std::nullopt;
        }
        GroundHit hit;
        hit.height = top + (bottom - top) * nearest.mHit.mFraction;
        hit.body = nearest.mHit.mBodyID;
        const JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.body);
        if (!lock.Succeeded())
        {
            return std::nullopt;
        }
        const JPH::Vec3 normal = lock.GetBody().GetWorldSpaceSurfaceNormal(
            nearest.mHit.mSubShapeID2, ray.GetPointOnRay(nearest.mHit.mFraction));
        hit.normal = glm::vec3(normal.GetX(), normal.GetY(), normal.GetZ());
        if (hit.normal.y >= 0.0f || !isInside(lock.GetBody(), ray.mOrigin, settings))
        {
            return hit;
        }
        top = hit.height - STEP_PAST;  // the underside of a solid it is in: on below it
    }
    return std::nullopt;
}

} // namespace Vestige
