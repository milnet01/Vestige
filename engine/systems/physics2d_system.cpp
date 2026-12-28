// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics2d_system.cpp
/// @brief Physics2DSystem implementation.
#include "systems/physics2d_system.h"
#include "core/engine.h"
#include "core/logger.h"
#include "physics/jolt_helpers.h"
#include "physics/physics_layers.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/AllowedDOFs.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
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
#include <optional>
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

/// @brief Where an entity puts its body: its place, at the collider's zOffset,
/// and its angle about Z.
struct BodyPose
{
    BodyPose(const glm::mat4& world, float scaleX, float zOffset)
        : position(glm::vec3(world[3]) + glm::vec3(0.0f, 0.0f, zOffset))
        , rotation(glm::angleAxis(zAngleOf(world, scaleX), glm::vec3(0.0f, 0.0f, 1.0f)))
    {
    }

    glm::vec3 position;
    glm::quat rotation;
};

/// Bodies at most this far apart (m) touch: Jolt lets resting ones sink into
/// each other or stand apart by 0.02 m.
constexpr float TOUCH_DISTANCE = 0.05f;
/// How much of a contact's direction must point up for it to be ground, or
/// sideways for it to be a wall: 45 degrees.
constexpr float FACING = 0.7f;
/// Faster than this (m/s) to or from a surface, a body is not standing on it.
/// It keeps the seams of a wall made of stacked boxes from being ground.
constexpr float MAX_STANDING_SPEED = 0.5f;

/// @brief Every body but one, and no sensor.
class OtherSolidBodies final : public JPH::BodyFilter
{
public:
    explicit OtherSolidBodies(JPH::BodyID self) : m_self(self) {}
    bool ShouldCollide(const JPH::BodyID& id) const override { return id != m_self; }
    bool ShouldCollideLocked(const JPH::Body& body) const override { return !body.IsSensor(); }

private:
    JPH::BodyID m_self;
};

/// @brief Sorts what a body touches into ground and walls.
class SurfaceCollector final : public JPH::CollideShapeCollector
{
public:
    explicit SurfaceCollector(JPH::Vec3 velocity) : m_velocity(velocity) {}

    void OnBody(const JPH::Body& other) override
    {
        m_otherCentre = other.GetCenterOfMassPosition();
        m_otherVelocity = other.GetLinearVelocity();
        m_otherSpin = other.GetAngularVelocity();
    }

    void AddHit(const JPH::CollideShapeResult& hit) override
    {
        // Points from the other body to ours.
        const JPH::Vec3 normal = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
        if (std::abs(normal.GetX()) > FACING)
        {
            contacts.wallDirection = normal.GetX() > 0.0f ? -1 : 1;
        }
        if (normal.GetY() > FACING)
        {
            const JPH::Vec3 surface = m_otherVelocity
                + m_otherSpin.Cross(hit.mContactPointOn2 - m_otherCentre);
            const float speed = (m_velocity - surface).Dot(normal);
            contacts.ground = contacts.ground || std::abs(speed) < MAX_STANDING_SPEED;
        }
    }

    Physics2DSystem::SurfaceContacts contacts;

private:
    JPH::Vec3 m_velocity;
    JPH::Vec3 m_otherCentre = JPH::Vec3::sZero();
    JPH::Vec3 m_otherVelocity = JPH::Vec3::sZero();
    JPH::Vec3 m_otherSpin = JPH::Vec3::sZero();
};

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

Physics2DSystem::BodySource::BodySource(const RigidBody2DComponent& rb,
                                        const Collider2DComponent& cc)
    : type(rb.type)
    , mass(rb.mass)
    , linearDamping(rb.linearDamping)
    , angularDamping(rb.angularDamping)
    , gravityScale(rb.gravityScale)
    , fixedRotation(rb.fixedRotation)
    , shape(cc.shape)
    , halfExtents(cc.halfExtents)
    , radius(cc.radius)
    , height(cc.height)
    , vertices(cc.vertices)
    , isSensor(cc.isSensor)
    , zThickness(cc.zThickness)
    , zOffset(cc.zOffset)
{
}

bool Physics2DSystem::BodySource::isStillFor(const RigidBody2DComponent& rb,
                                             const Collider2DComponent& cc) const
{
    return type == rb.type && mass == rb.mass && linearDamping == rb.linearDamping
        && angularDamping == rb.angularDamping && gravityScale == rb.gravityScale
        && fixedRotation == rb.fixedRotation && shape == cc.shape
        && halfExtents == cc.halfExtents && radius == cc.radius && height == cc.height
        && vertices == cc.vertices && isSensor == cc.isSensor
        && zThickness == cc.zThickness && zOffset == cc.zOffset;
}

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

    if (!m_physicsWorld->isPausedForEditing())
    {
        syncTransforms(*scene);  // in Edit mode the entity is the authority
    }
}

Physics2DSystem::Motion Physics2DSystem::motionOf(JPH::BodyID id) const
{
    const auto& bodies = m_physicsWorld->getBodyInterface();
    const JPH::Vec3 position = bodies.GetPosition(id);
    const JPH::Quat rotation = bodies.GetRotation(id);
    const JPH::Vec3 velocity = bodies.GetLinearVelocity(id);
    Motion motion;
    motion.position = glm::vec2(position.GetX(), position.GetY());
    motion.rotation = 2.0f * std::atan2(rotation.GetZ(), rotation.GetW());
    motion.velocity = glm::vec2(velocity.GetX(), velocity.GetY());
    motion.spin = bodies.GetAngularVelocity(id).GetZ();
    return motion;
}

void Physics2DSystem::followEntity(TrackedBody& tracked, const Entity& entity,
                                   const RigidBody2DComponent& rb,
                                   const Collider2DComponent& cc)
{
    if (rb.friction != tracked.friction || rb.restitution != tracked.restitution)
    {
        tracked.friction = rb.friction;
        tracked.restitution = rb.restitution;
        m_physicsWorld->setBodySurface(tracked.id, rb.friction, rb.restitution);
        m_physicsWorld->wakeBodiesNear(tracked.id);  // what rests on it may slide now
    }

    const bool isStatic = rb.type == BodyType2D::Static;
    if (!isStatic && !m_physicsWorld->isPausedForEditing())
    {
        return;  // physics moves it
    }
    const glm::mat4 world = currentWorldMatrix(entity);
    const BodyPose pose(world, entity.transform.scale.x, cc.zOffset);
    if (!isStatic)
    {
        m_physicsWorld->holdBodyAt(tracked.id, pose.position, pose.rotation);
    }
    else if (world != tracked.placedAt)
    {
        // Only when the entity moved, so setTransform() can place it apart.
        tracked.placedAt = world;
        m_physicsWorld->moveStaticBody(tracked.id, pose.position, pose.rotation);
    }
}

void Physics2DSystem::makeMissingBodies(Scene& scene)
{
    scene.forEachEntity([this](Entity& e)
    {
        if (e.getComponent<RigidBody2DComponent>() && e.getComponent<Collider2DComponent>()
            && m_bodyByEntity.count(e.getId()) == 0 && m_physicsWorld->hasRoomForBody())
        {
            ensureBody(e);
        }
    });
}

void Physics2DSystem::syncBodies(Scene& scene)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }
    const bool isEditing = m_physicsWorld->isPausedForEditing();
    struct Remake
    {
        Entity* entity;
        std::optional<Motion> motion;  ///< Of the body it had, where physics moved it.
    };
    std::vector<Remake> toRemake;
    for (auto it = m_bodyByEntity.begin(); it != m_bodyByEntity.end(); )
    {
        TrackedBody& tracked = it->second;
        Entity* entity = scene.findEntityById(it->first);
        auto* rb = entity ? entity->getComponent<RigidBody2DComponent>() : nullptr;
        const auto* cc = entity ? entity->getComponent<Collider2DComponent>() : nullptr;
        const bool complete = rb && cc;
        const bool hasOwnBody = complete && !tracked.id.IsInvalid() && rb->bodyId == tracked.id;
        if (complete && (hasOwnBody || tracked.isRefused) && tracked.madeFrom.isStillFor(*rb, *cc))
        {
            if (hasOwnBody)
            {
                followEntity(tracked, *entity, *rb, *cc);
            }
            ++it;
            continue;
        }

        std::optional<Motion> motion;
        if (hasOwnBody && !isEditing && tracked.madeFrom.type != BodyType2D::Static
            && rb->type != BodyType2D::Static)
        {
            motion = motionOf(tracked.id);
        }
        destroyTracked(tracked);
        if (rb)
        {
            rb->bodyId = JPH::BodyID();
        }
        if (complete)
        {
            toRemake.push_back({entity, motion});  // ensureBody tracks it again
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
    for (const Remake& remake : toRemake)
    {
        const JPH::BodyID id = ensureBody(*remake.entity);
        if (remake.motion && !id.IsInvalid())
        {
            setTransform(*remake.entity, remake.motion->position, remake.motion->rotation);
            m_physicsWorld->getBodyInterface().SetLinearAndAngularVelocity(
                id, JPH::Vec3(remake.motion->velocity.x, remake.motion->velocity.y, 0.0f),
                JPH::Vec3(0.0f, 0.0f, remake.motion->spin));
        }
    }
    if (isEditing)
    {
        makeMissingBodies(scene);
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

    // Until a body is made, the settings count as refused: syncBodies then
    // tries again only when they change.
    TrackedBody tracked;
    tracked.madeFrom = BodySource(*rb, *cc);
    tracked.isRefused = true;
    rb->bodyId = {};
    rb->lifeToken = std::make_shared<char>();
    tracked.owner = rb->lifeToken;
    m_bodyByEntity[entity.getId()] = tracked;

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
    const BodyPose pose(world, entity.transform.scale.x, cc->zOffset);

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

    JPH::BodyCreationSettings settings(shape, toJolt(pose.position), toJolt(pose.rotation),
                                       motion, layer);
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
        // The world is full, which is no fault of the settings.
        Logger::warning("[Physics2DSystem] No body created for '" + entity.getName() + "'");
        m_bodyByEntity.erase(entity.getId());
        return {};
    }
    // Collision events name the entity by this tag. A 2D collider has no
    // surface material.
    m_physicsWorld->setBodyTags(id, entity.getId(), SurfaceMaterial::Default);

    rb->bodyId = id;
    tracked.id = id;
    tracked.isRefused = false;
    tracked.friction = rb->friction;
    tracked.restitution = rb->restitution;
    tracked.placedAt = world;
    m_bodyByEntity[entity.getId()] = std::move(tracked);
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

Physics2DSystem::SurfaceContacts Physics2DSystem::findSurfaceContacts(
    const Entity& entity) const
{
    const auto* rb = entity.getComponent<RigidBody2DComponent>();
    if (!m_physicsWorld || !m_physicsWorld->isInitialized() || !rb || rb->bodyId.IsInvalid())
    {
        return {};
    }
    const JPH::PhysicsSystem& physics = *m_physicsWorld->getSystem();
    const JPH::BodyInterface& bodies = m_physicsWorld->getBodyInterface();
    const JPH::RefConst<JPH::Shape> shape = bodies.GetShape(rb->bodyId);
    if (!shape)
    {
        return {};
    }
    JPH::CollideShapeSettings settings;
    settings.mMaxSeparationDistance = TOUCH_DISTANCE;
    settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;  // an edge chain is thin
    SurfaceCollector collector(bodies.GetLinearVelocity(rb->bodyId));
    const JPH::ObjectLayer layer = bodies.GetObjectLayer(rb->bodyId);
    physics.GetNarrowPhaseQuery().CollideShape(
        shape, JPH::Vec3::sReplicate(1.0f), bodies.GetCenterOfMassTransform(rb->bodyId), settings,
        JPH::RVec3::sZero(), collector, physics.GetDefaultBroadPhaseLayerFilter(layer),
        physics.GetDefaultLayerFilter(layer), OtherSolidBodies(rb->bodyId));
    return collector.contacts;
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
