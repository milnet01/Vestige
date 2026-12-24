// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics2d_system.cpp
/// @brief Physics2DSystem implementation.
#include "systems/physics2d_system.h"
#include "core/engine.h"
#include "core/logger.h"
#include "physics/physics_layers.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/AllowedDOFs.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace Vestige
{

namespace
{

/// @brief The entity's world matrix, worked out now from its parents.
/// Entity::getWorldMatrix() is a cache that Scene::update() fills, and a
/// scene's bodies are made when it loads, before its first update.
glm::mat4 currentWorldMatrix(const Entity& entity)
{
    glm::mat4 world = entity.transform.getLocalMatrix();
    for (const Entity* parent = entity.getParent(); parent != nullptr;
         parent = parent->getParent())
    {
        world = parent->transform.getLocalMatrix() * world;
    }
    return world;
}

/// @brief The angle about Z, in radians, that a matrix turns the entity's
/// X axis by. @a scaleX is the entity's own X scale: a mirrored sprite
/// (negative scale) points its X column backwards without being turned.
float zAngleOf(const glm::mat4& matrix, float scaleX)
{
    const float sign = scaleX < 0.0f ? -1.0f : 1.0f;
    return std::atan2(matrix[0][1] * sign, matrix[0][0] * sign);
}

/// @brief Builds a refcounted Jolt shape matching a 2D collider.
/// Returns an empty Ref on malformed input. Z-extrusion makes the shape
/// thin but finite so it interacts with the shared 3D broadphase.
JPH::ShapeRefC makeShape(const Collider2DComponent& collider)
{
    // Jolt's default convex radius is 0.05 m. Box / cylinder shapes
    // require every half-extent to be ≥ that radius or Create() rejects
    // the settings, so clamp the extruded Z slab thickness above it.
    // Authored zThickness smaller than this is silently widened so
    // designers don't have to think about Jolt's internal margin.
    constexpr float kMinHalfZ = 0.06f;
    const float halfZ = std::max(kMinHalfZ, collider.zThickness * 0.5f);
    switch (collider.shape)
    {
        case ColliderShape2D::Box:
        {
            JPH::Vec3 extents(std::max(0.01f, collider.halfExtents.x),
                              std::max(0.01f, collider.halfExtents.y),
                              halfZ);
            JPH::BoxShapeSettings settings(extents);
            auto result = settings.Create();
            if (result.HasError()) { return {}; }
            return result.Get();
        }
        case ColliderShape2D::Circle:
        {
            // Cylinder extruded along Z is a 2D disc when the sim is
            // locked to XY. A SphereShape would work too but a cylinder
            // is closer to the actual 2D semantics (hard edges on the
            // Z faces instead of a rounded sphere surface).
            JPH::CylinderShapeSettings settings(halfZ,
                                                std::max(0.01f, collider.radius));
            auto cylinder = settings.Create();
            if (cylinder.HasError()) { return {}; }
            // Rotate the cylinder so its axis lies along Z (default Jolt
            // cylinder is along Y).
            JPH::RotatedTranslatedShapeSettings upright(
                JPH::Vec3::sZero(),
                JPH::Quat::sRotation(JPH::Vec3::sAxisX(), 0.5f * JPH::JPH_PI),
                cylinder.Get());
            auto result = upright.Create();
            if (result.HasError()) { return {}; }
            return result.Get();
        }
        case ColliderShape2D::Capsule:
        {
            const float halfH = std::max(collider.radius,
                                         collider.height * 0.5f);
            JPH::CapsuleShapeSettings settings(
                std::max(0.01f, halfH - collider.radius),
                std::max(0.01f, collider.radius));
            auto result = settings.Create();
            if (result.HasError()) { return {}; }
            return result.Get();
        }
        case ColliderShape2D::Polygon:
        {
            if (collider.vertices.size() < 3)
            {
                return {};
            }
            JPH::Array<JPH::Vec3> points;
            points.reserve(collider.vertices.size() * 2);
            for (const auto& v : collider.vertices)
            {
                points.emplace_back(v.x, v.y, -halfZ);
                points.emplace_back(v.x, v.y,  halfZ);
            }
            JPH::ConvexHullShapeSettings settings(points);
            auto result = settings.Create();
            if (result.HasError()) { return {}; }
            return result.Get();
        }
        case ColliderShape2D::EdgeChain:
        {
            // Static-only. Encoded as a mesh of triangles: each segment
            // becomes two triangles (front + back of the extruded slab)
            // so contacts resolve on either side.
            if (collider.vertices.size() < 2)
            {
                return {};
            }
            JPH::TriangleList triangles;
            triangles.reserve((collider.vertices.size() - 1) * 2);
            for (std::size_t i = 0; i + 1 < collider.vertices.size(); ++i)
            {
                const auto& a = collider.vertices[i];
                const auto& b = collider.vertices[i + 1];
                JPH::Float3 fa(a.x, a.y, -halfZ);
                JPH::Float3 fb(b.x, b.y, -halfZ);
                JPH::Float3 fc(b.x, b.y,  halfZ);
                JPH::Float3 fd(a.x, a.y,  halfZ);
                triangles.emplace_back(fa, fb, fc);
                triangles.emplace_back(fa, fc, fd);
            }
            JPH::MeshShapeSettings settings(triangles);
            auto result = settings.Create();
            if (result.HasError()) { return {}; }
            return result.Get();
        }
    }
    return {};
}

JPH::EAllowedDOFs resolveDofs(const RigidBody2DComponent& rb)
{
    JPH::EAllowedDOFs dofs = JPH::EAllowedDOFs::Plane2D;
    if (rb.fixedRotation)
    {
        // Plane2D allows RotationZ — strip it for fixed-rotation bodies
        // like the platformer character.
        dofs = dofs & ~JPH::EAllowedDOFs::RotationZ;
    }
    return dofs;
}

} // namespace

bool Physics2DSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    m_physicsWorld = &engine.getPhysicsWorld();
    Logger::info("[Physics2DSystem] Initialized (shared PhysicsWorld, Plane2D DOF)");
    return true;
}

void Physics2DSystem::shutdown()
{
    // Remove any lingering bodies — the shared PhysicsWorld might outlive
    // us if another subsystem holds a reference, and orphaned bodies
    // would silently leak.
    destroyAllBodies();
    m_physicsWorld = nullptr;
    m_engine = nullptr;
}

void Physics2DSystem::destroyTracked(TrackedBody& tracked)
{
    if (m_physicsWorld && m_physicsWorld->isInitialized())
    {
        m_physicsWorld->destroyBody(tracked.id);  // ignores an invalid id
    }
    tracked.id = JPH::BodyID();
}

void Physics2DSystem::destroyAllBodies()
{
    for (auto& [entityId, tracked] : m_bodyByEntity)
    {
        destroyTracked(tracked);
    }
    m_bodyByEntity.clear();
}

std::size_t Physics2DSystem::liveBodyCount() const
{
    return static_cast<std::size_t>(
        std::count_if(m_bodyByEntity.begin(), m_bodyByEntity.end(),
                      [](const auto& entry) { return !entry.second.id.IsInvalid(); }));
}

void Physics2DSystem::update(float /*deltaTime*/)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }

    if (!m_engine)
    {
        return;
    }
    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (!scene)
    {
        return;
    }
    syncBodies(*scene);

    // Each body's velocities go to its component, where gameplay code and
    // script nodes read them without touching Jolt.
    auto& bodyInterface = m_physicsWorld->getBodyInterface();
    for (const auto& [entityId, tracked] : m_bodyByEntity)
    {
        const JPH::BodyID bodyId = tracked.id;
        if (bodyId.IsInvalid())
        {
            continue;
        }
        Entity* entity = scene->findEntityById(entityId);
        if (!entity)
        {
            continue;
        }
        auto* rb = entity->getComponent<RigidBody2DComponent>();
        if (!rb)
        {
            continue;
        }
        const auto vLinear  = bodyInterface.GetLinearVelocity(bodyId);
        const auto vAngular = bodyInterface.GetAngularVelocity(bodyId);
        rb->linearVelocity  = glm::vec2(vLinear.GetX(), vLinear.GetY());
        rb->angularVelocity = vAngular.GetZ();
    }

    syncTransforms(*scene);
}

void Physics2DSystem::syncBodies(Scene& scene)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    std::vector<Entity*> toRemake;
    for (auto it = m_bodyByEntity.begin(); it != m_bodyByEntity.end(); )
    {
        TrackedBody& tracked = it->second;
        Entity* entity = scene.findEntityById(it->first);
        auto* rb = entity ? entity->getComponent<RigidBody2DComponent>() : nullptr;
        const bool complete = rb && entity->getComponent<Collider2DComponent>();
        if (complete && !tracked.id.IsInvalid() && rb->bodyId == tracked.id)
        {
            ++it;
            continue;
        }

        destroyTracked(tracked);
        if (rb)
        {
            rb->bodyId = JPH::BodyID();
        }
        if (complete)
        {
            toRemake.push_back(entity);  // ensureBody tracks it again
            it = m_bodyByEntity.erase(it);
        }
        else if (!entity && tracked.owner.expired())
        {
            it = m_bodyByEntity.erase(it);  // gone for good
        }
        else
        {
            ++it;  // undo can still bring the entity or its components back
        }
    }
    for (Entity* entity : toRemake)
    {
        ensureBody(*entity);
    }
}

void Physics2DSystem::syncTransforms(Scene& scene)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    auto& bodyInterface = m_physicsWorld->getBodyInterface();
    for (const auto& [entityId, tracked] : m_bodyByEntity)
    {
        const JPH::BodyID bodyId = tracked.id;
        if (bodyId.IsInvalid()
            || bodyInterface.GetMotionType(bodyId) == JPH::EMotionType::Static)
        {
            continue;
        }
        Entity* entity = scene.findEntityById(entityId);
        if (!entity)
        {
            continue;
        }

        // The body's pose is in world space, at the collider's zOffset.
        const JPH::Vec3 bodyPos = bodyInterface.GetPosition(bodyId);
        const JPH::Quat bodyRot = bodyInterface.GetRotation(bodyId);
        const auto* cc = entity->getComponent<Collider2DComponent>();
        const float zOffset = cc ? cc->zOffset : 0.0f;
        glm::mat4 pose = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(bodyPos.GetX(), bodyPos.GetY(), bodyPos.GetZ() - zOffset));
        // A body locked to the plane turns about Z only.
        pose = glm::rotate(pose, 2.0f * std::atan2(bodyRot.GetZ(), bodyRot.GetW()),
                           glm::vec3(0.0f, 0.0f, 1.0f));

        // The Transform is local to the parent. A parent with zero scale
        // cannot be inverted: then the pose is written as if there were none.
        if (const Entity* parent = entity->getParent())
        {
            const glm::mat4 parentWorld = currentWorldMatrix(*parent);
            if (std::abs(glm::determinant(glm::mat3(parentWorld))) > 1e-12f)
            {
                pose = glm::inverse(parentWorld) * pose;
            }
        }

        // Rotation about Z alone loses nothing as an Euler angle, so the
        // plain fields are written and the inspector shows real values.
        entity->transform.position   = glm::vec3(pose[3]);
        entity->transform.rotation.z = glm::degrees(zAngleOf(pose, 1.0f));
    }
}

void Physics2DSystem::onSceneLoad(Scene& scene)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    scene.forEachEntity([this](Entity& e) {
        if (e.getComponent<RigidBody2DComponent>() &&
            e.getComponent<Collider2DComponent>())
        {
            ensureBody(e);
        }
    });
}

void Physics2DSystem::onSceneUnload(Scene& scene)
{
    scene.forEachEntity([this](Entity& e) { removeBody(e); });
    // Those left belong to entities deleted since the last update().
    destroyAllBodies();
}

JPH::BodyID Physics2DSystem::ensureBody(Entity& entity)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return {};
    }
    auto* rb = entity.getComponent<RigidBody2DComponent>();
    auto* cc = entity.getComponent<Collider2DComponent>();
    if (!rb || !cc)
    {
        return {};
    }

    const auto existing = m_bodyByEntity.find(entity.getId());
    if (existing != m_bodyByEntity.end() && !existing->second.id.IsInvalid())
    {
        if (rb->bodyId == existing->second.id)
        {
            return existing->second.id;
        }
        destroyTracked(existing->second);  // made for an earlier owner of this id
    }

    if (cc->shape == ColliderShape2D::EdgeChain && rb->type == BodyType2D::Dynamic)
    {
        // A triangle mesh has no volume, so Jolt cannot give it a mass.
        Logger::warning("[Physics2DSystem] Edge chain collider on dynamic entity '" +
                        entity.getName() + "': body skipped. Use a static or kinematic body.");
        return {};
    }

    JPH::ShapeRefC shape = makeShape(*cc);
    if (shape == nullptr)
    {
        Logger::warning("[Physics2DSystem] Collider on entity '" +
                        entity.getName() +
                        "' produced no valid shape; body skipped.");
        return {};
    }

    const glm::mat4 world = currentWorldMatrix(entity);
    const glm::vec3 pos(world[3]);
    JPH::Vec3 position(pos.x, pos.y, pos.z + cc->zOffset);

    // Z rotation only — 2D.
    const float zRadians = zAngleOf(world, entity.transform.scale.x);
    JPH::Quat rotation = JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), zRadians);

    JPH::EMotionType motion = JPH::EMotionType::Dynamic;
    JPH::ObjectLayer layer = ObjectLayers::DYNAMIC;
    switch (rb->type)
    {
        case BodyType2D::Static:
            motion = JPH::EMotionType::Static;
            layer  = ObjectLayers::STATIC;
            break;
        case BodyType2D::Kinematic:
            motion = JPH::EMotionType::Kinematic;
            break;
        case BodyType2D::Dynamic:
            break;
    }

    JPH::BodyCreationSettings settings(shape, position, rotation, motion, layer);
    settings.mAllowedDOFs = resolveDofs(*rb);
    settings.mFriction = rb->friction;
    settings.mRestitution = rb->restitution;
    settings.mLinearDamping = rb->linearDamping;
    settings.mAngularDamping = rb->angularDamping;
    settings.mGravityFactor = rb->gravityScale;
    settings.mIsSensor = cc->isSensor;
    if (rb->type == BodyType2D::Dynamic)
    {
        settings.mOverrideMassProperties =
            JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = std::max(0.001f, rb->mass);
    }

    const JPH::BodyID id = m_physicsWorld->createBody(settings);
    if (id.IsInvalid())
    {
        Logger::warning("[Physics2DSystem] No body created for '" + entity.getName() + "'");
        return {};
    }
    // Collision events name the entity by this tag. A 2D collider has no
    // surface material.
    m_physicsWorld->setBodyTags(id, entity.getId(), SurfaceMaterial::Default);

    rb->bodyId = id;
    rb->lifeToken = std::make_shared<char>();
    m_bodyByEntity[entity.getId()] = TrackedBody{id, rb->lifeToken};
    return id;
}

void Physics2DSystem::removeBody(Entity& entity)
{
    const auto it = m_bodyByEntity.find(entity.getId());
    if (it == m_bodyByEntity.end())
    {
        return;
    }
    destroyTracked(it->second);
    if (auto* rb = entity.getComponent<RigidBody2DComponent>())
    {
        rb->bodyId = {};
    }
    m_bodyByEntity.erase(it);
}

void Physics2DSystem::applyImpulse(Entity& entity, const glm::vec2& impulse)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    auto* rb = entity.getComponent<RigidBody2DComponent>();
    if (!rb || rb->bodyId.IsInvalid())
    {
        return;
    }
    m_physicsWorld->getBodyInterface().AddImpulse(
        rb->bodyId, JPH::Vec3(impulse.x, impulse.y, 0.0f));
}

void Physics2DSystem::setLinearVelocity(Entity& entity, const glm::vec2& velocity)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    auto* rb = entity.getComponent<RigidBody2DComponent>();
    if (!rb || rb->bodyId.IsInvalid())
    {
        return;
    }
    m_physicsWorld->getBodyInterface().SetLinearVelocity(
        rb->bodyId, JPH::Vec3(velocity.x, velocity.y, 0.0f));
}

glm::vec2 Physics2DSystem::getLinearVelocity(const Entity& entity) const
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return glm::vec2(0.0f);
    }
    const auto* rb = entity.getComponent<RigidBody2DComponent>();
    if (!rb || rb->bodyId.IsInvalid())
    {
        return glm::vec2(0.0f);
    }
    auto v = m_physicsWorld->getBodyInterface().GetLinearVelocity(rb->bodyId);
    return glm::vec2(v.GetX(), v.GetY());
}

void Physics2DSystem::setTransform(Entity& entity, const glm::vec2& position,
                                   float rotationRadians)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    auto* rb = entity.getComponent<RigidBody2DComponent>();
    if (!rb || rb->bodyId.IsInvalid())
    {
        return;
    }
    auto rot = JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), rotationRadians);
    // The body stays in the plane ensureBody put it in.
    auto& bodyInterface = m_physicsWorld->getBodyInterface();
    const float planeZ = bodyInterface.GetPosition(rb->bodyId).GetZ();
    bodyInterface.SetPositionAndRotation(
        rb->bodyId,
        JPH::Vec3(position.x, position.y, planeZ),
        rot,
        JPH::EActivation::Activate);
}

bool Physics2DSystem::isInitialized() const
{
    return m_physicsWorld && m_physicsWorld->isInitialized();
}

} // namespace Vestige
