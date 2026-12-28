// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file rigid_body.cpp
/// @brief RigidBody component implementation.
#define GLM_ENABLE_EXPERIMENTAL
#include "physics/rigid_body.h"
#include "physics/jolt_helpers.h"
#include "renderer/mesh.h"
#include "scene/component_limits.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "utils/weld.h"
#include "core/logger.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/ScaleHelpers.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>

#include <array>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/euler_angles.hpp>

namespace Vestige
{

// Gram-Schmidt keeps the X axis's direction and the X-Y plane, and Z is
// X cross Y. So a mirrored basis (negative scale) still gives a proper
// rotation, and a zero Z scale does not matter. A zero-length X axis, or
// a Y axis parallel to X, has no rotation to recover: that gives identity,
// never NaN, because Jolt asserts on a quaternion that is not unit length.
glm::quat worldRotationOf(const glm::mat4& matrix)
{
    constexpr float kMinAxisLength = 1e-6f;
    const glm::quat identity(1.0f, 0.0f, 0.0f, 0.0f);

    const glm::vec3 xIn(matrix[0]);
    const float xLength = glm::length(xIn);
    if (xLength < kMinAxisLength)
    {
        return identity;
    }
    const glm::vec3 x = xIn / xLength;

    const glm::vec3 yColumn(matrix[1]);
    const glm::vec3 yIn = yColumn - glm::dot(yColumn, x) * x;
    const float yLength = glm::length(yIn);
    if (yLength < kMinAxisLength)
    {
        return identity;
    }
    const glm::vec3 y = yIn / yLength;

    return glm::normalize(glm::quat_cast(glm::mat3(x, y, glm::cross(x, y))));
}

namespace
{

/// The size an entity is drawn with along its body's axes, from the lengths of
/// its own axes. worldRotationOf points the body's X and Y along the entity's
/// and makes Z their cross product, so mirroring is left in Z alone.
glm::vec3 scaleOnBodyAxes(const glm::vec3& lengths, bool mirrored)
{
    return {lengths.x, lengths.y, mirrored ? -lengths.z : lengths.z};
}

/// As above, for the size an entity has in the world.
glm::vec3 sizeOnBodyAxes(const glm::mat4& world)
{
    return scaleOnBodyAxes(glm::vec3(glm::length(glm::vec3(world[0])),
                                     glm::length(glm::vec3(world[1])),
                                     glm::length(glm::vec3(world[2]))),
                           glm::determinant(glm::mat3(world)) < 0.0f);
}

/// The mesh an entity is drawn with; null when it has none.
const Mesh* ownMeshOf(const Entity* entity)
{
    const auto* renderer = entity ? entity->getComponent<MeshRenderer>() : nullptr;
    return renderer ? renderer->getMesh().get() : nullptr;
}

/// The convex hull of the vertices; null, with the reason in the log, when
/// they have none.
JPH::RefConst<JPH::Shape> makeHull(const std::vector<glm::vec3>& vertices)
{
    if (vertices.size() < 4)
    {
        Logger::error("Convex hull requires at least 4 vertices, got "
                      + std::to_string(vertices.size()));
        return nullptr;
    }

    JPH::Array<JPH::Vec3> joltVerts;
    joltVerts.reserve(vertices.size());
    for (const auto& v : vertices)
    {
        joltVerts.push_back(JPH::Vec3(v.x, v.y, v.z));
    }

    JPH::ConvexHullShapeSettings settings(joltVerts, JPH::cDefaultConvexRadius);
    JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (result.HasError())
    {
        Logger::error("Convex hull creation failed: " + std::string(result.GetError().c_str()));
        return nullptr;
    }
    return result.Get();
}

/// The triangles by the first vertex at each place. Jolt looks for the edges two
/// triangles share by vertex number, and things sliding over a floor catch on
/// one it takes for an outer edge.
JPH::IndexedTriangleList weldTriangles(const std::vector<glm::vec3>& vertices,
                                       const std::vector<uint32_t>& indices)
{
    const std::vector<uint32_t> first = firstWithSameKey(vertices.size(), [&vertices](size_t v)
    {
        const glm::vec3 place = vertices[v] + 0.0f;
        return std::array<float, 3>{place.x, place.y, place.z};
    });
    // An index past the vertices stays, for Jolt to report.
    const auto weld = [&first](uint32_t index)
    {
        return index < first.size() ? first[index] : index;
    };
    JPH::IndexedTriangleList triangles;
    triangles.reserve(indices.size() / 3);
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        triangles.push_back(JPH::IndexedTriangle(weld(indices[i]), weld(indices[i + 1]),
                                                 weld(indices[i + 2])));
    }
    return triangles;
}

/// The triangles as a shape for a static body; null, with the reason in the
/// log, when they give none.
JPH::RefConst<JPH::Shape> makeTriangles(const std::vector<glm::vec3>& vertices,
                                        const std::vector<uint32_t>& indices)
{
    if (vertices.size() < 3 || indices.size() < 3)
    {
        Logger::error("Mesh shape requires at least 1 triangle");
        return nullptr;
    }

    JPH::VertexList joltVerts;
    joltVerts.reserve(vertices.size());
    for (const auto& v : vertices)
    {
        joltVerts.push_back(JPH::Float3(v.x, v.y, v.z));
    }

    JPH::MeshShapeSettings settings(std::move(joltVerts), weldTriangles(vertices, indices));
    JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (result.HasError())
    {
        Logger::error("Mesh shape creation failed: " + std::string(result.GetError().c_str()));
        return nullptr;
    }
    return result.Get();
}

/// The rotation part of a Transform with this @p scale, from worldRotationOf
/// its matrix: undoes the turn that a negative X or Y scale gave there.
glm::mat4 rotationBeforeScale(const glm::quat& bodyRotation, const glm::vec3& scale)
{
    glm::mat4 rotation = glm::mat4_cast(bodyRotation);
    if (scale.x < 0.0f)
    {
        rotation[0] = -rotation[0];
        rotation[2] = -rotation[2];
    }
    if (scale.y < 0.0f)
    {
        rotation[1] = -rotation[1];
        rotation[2] = -rotation[2];
    }
    return rotation;
}

} // namespace

RigidBody::~RigidBody()
{
    destroyBody();
}

/// Far above what a matrix loses in a frame, and too little to see.
constexpr float SCALE_ROUND_OFF = 1e-3f;

bool RigidBody::BodySource::operator==(const BodySource& other) const
{
    return motionType == other.motionType && shapeType == other.shapeType
        && shapeSize == other.shapeSize && mass == other.mass && sweeps == other.sweeps
        && collisionMeshRevision == other.collisionMeshRevision
        && collisionVertexCount == other.collisionVertexCount
        && collisionIndexCount == other.collisionIndexCount
        && ownMeshContent == other.ownMeshContent
        && glm::distance(ownMeshScale, other.ownMeshScale)
            <= SCALE_ROUND_OFF * glm::length(other.ownMeshScale);
}

RigidBody::BodySource RigidBody::currentSource() const
{
    BodySource source;
    source.motionType = motionType;
    source.shapeType = shapeType;
    source.shapeSize = shapeSize;
    source.mass = mass;
    source.sweeps = sweeps;
    source.collisionMeshRevision = m_collisionMeshRevision;
    source.collisionVertexCount = collisionVertices.size();
    source.collisionIndexCount = collisionIndices.size();
    const Mesh* mesh = usesOwnMesh() ? ownMeshOf(getOwner()) : nullptr;
    if (mesh)
    {
        source.ownMeshContent = mesh->getContentId();
        source.ownMeshScale = sizeOnBodyAxes(getOwner()->getWorldMatrix());
    }
    return source;
}

bool RigidBody::refreshBody(PhysicsWorld& world)
{
    const bool isWorthRetrying = m_isRefused && world.hasRoomForBody();
    if (m_isTried && !isWorthRetrying && currentSource() == m_madeFrom)
    {
        if (hasBody()
            && (friction != m_madeFriction || effectiveRestitution() != m_madeRestitution
                || surfaceOfBody() != m_madeSurface))
        {
            applySurface();
            world.wakeBodiesNear(m_bodyId);  // what rests on it may slide now
        }
        return false;
    }

    // The entity's matrix is a step behind a body that physics moves, so its
    // place is taken from the body itself. In Edit mode the entity is right.
    const bool isMoving = hasBody() && m_madeFrom.motionType == BodyMotionType::DYNAMIC
                          && !world.isPausedForEditing();
    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    JPH::Vec3 velocity = JPH::Vec3::sZero();
    JPH::Vec3 spin = JPH::Vec3::sZero();
    if (isMoving)
    {
        position = world.getBodyPosition(m_bodyId);
        rotation = world.getBodyRotation(m_bodyId);
        world.getBodyInterface().GetLinearAndAngularVelocity(m_bodyId, velocity, spin);
    }

    createBody(world);
    if (isMoving && hasBody() && motionType == BodyMotionType::DYNAMIC)
    {
        world.setBodyTransform(m_bodyId, position, rotation);
        world.getBodyInterface().SetLinearAndAngularVelocity(m_bodyId, velocity, spin);
    }
    return hasBody();
}

bool RigidBody::usesOwnMesh() const
{
    return (shapeType == CollisionShapeType::CONVEX_HULL && collisionVertices.empty())
        || (shapeType == CollisionShapeType::MESH
            && (collisionVertices.empty() || collisionIndices.empty()));
}

JPH::RefConst<JPH::Shape> RigidBody::makeOwnMeshShape()
{
    const Mesh* mesh = ownMeshOf(getOwner());
    if (!mesh || mesh->getContentId() == 0)
    {
        Logger::warning("RigidBody"
                        + (getOwner() ? " of '" + getOwner()->getName() + "'" : std::string())
                        + ": no body created; a hull or mesh shape needs a mesh on the object");
        return nullptr;
    }
    if (!m_ownMeshShape || m_ownMeshShapeContent != mesh->getContentId()
        || m_ownMeshShapeType != shapeType)
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        mesh->readGeometry(vertices, indices);
        std::vector<glm::vec3> positions;
        positions.reserve(vertices.size());
        for (const Vertex& vertex : vertices)
        {
            positions.push_back(vertex.position);
        }
        m_ownMeshShape = shapeType == CollisionShapeType::MESH ? makeTriangles(positions, indices)
                                                               : makeHull(positions);
        m_ownMeshShapeContent = mesh->getContentId();
        m_ownMeshShapeType = shapeType;
    }
    if (!m_ownMeshShape)
    {
        return nullptr;
    }
    const JPH::Vec3 scale = toJolt(sizeOnBodyAxes(getOwner()->getWorldMatrix()));
    if (!m_ownMeshShape->IsValidScale(scale))
    {
        Logger::warning("RigidBody of '" + getOwner()->getName()
                        + "': no body created; the object is scaled to nothing");
        return nullptr;
    }
    if (JPH::ScaleHelpers::IsNotScaled(scale))
    {
        return m_ownMeshShape;
    }
    return new JPH::ScaledShape(m_ownMeshShape, scale);
}

JPH::RefConst<JPH::Shape> RigidBody::makeShape()
{
    // Dimensions are checked per shape type, against the smallest that the
    // inspector and the scene loader let through. NaN is too small as well.
    static_assert(ComponentLimits::MIN_SHAPE_SIZE == 0.001f);
    static constexpr const char* TOO_SMALL_END = " must be at least 1 mm";
    const auto isTooSmall = [](float size) { return !(size >= ComponentLimits::MIN_SHAPE_SIZE); };
    switch (shapeType)
    {
    case CollisionShapeType::BOX:
        if (isTooSmall(shapeSize.x) || isTooSmall(shapeSize.y) || isTooSmall(shapeSize.z))
        {
            Logger::warning(std::string("RigidBody: no body created; each box half-extent")
                            + TOO_SMALL_END);
            return nullptr;
        }
        // BoxShape rounds a thin box's edges less, so it keeps its size.
        return new JPH::BoxShape(JPH::Vec3(shapeSize.x, shapeSize.y, shapeSize.z));
    case CollisionShapeType::SPHERE:
        if (isTooSmall(shapeSize.x))
        {
            Logger::warning(std::string("RigidBody: no body created; the sphere radius")
                            + TOO_SMALL_END);
            return nullptr;
        }
        return new JPH::SphereShape(shapeSize.x);
    case CollisionShapeType::CAPSULE:
        if (isTooSmall(shapeSize.x) || isTooSmall(shapeSize.y))  // radius, halfHeight
        {
            Logger::warning(std::string("RigidBody: no body created; the capsule radius and "
                                        "half-height") + TOO_SMALL_END);
            return nullptr;
        }
        return new JPH::CapsuleShape(shapeSize.y, shapeSize.x);
    case CollisionShapeType::CONVEX_HULL:
        return usesOwnMesh() ? makeOwnMeshShape() : makeHull(collisionVertices);
    case CollisionShapeType::MESH:
        return usesOwnMesh() ? makeOwnMeshShape()
                             : makeTriangles(collisionVertices, collisionIndices);
    default:
        return nullptr;
    }
}

void RigidBody::createBody(PhysicsWorld& world)
{
    destroyBody();
    m_world = &world;
    if (shapeType == CollisionShapeType::MESH && motionType != BodyMotionType::STATIC)
    {
        Logger::warning("Mesh collision shapes must be static — forcing STATIC motion type");
        motionType = BodyMotionType::STATIC;
    }
    m_isTried = true;
    m_madeFrom = currentSource();

    // Get initial transform from the owning entity
    Entity* owner = getOwner();
    glm::vec3 pos(0.0f);
    glm::quat rot(1.0f, 0.0f, 0.0f, 0.0f);
    if (owner)
    {
        m_placedAt = owner->getWorldMatrix();
        pos = glm::vec3(m_placedAt[3]);
        rot = worldRotationOf(m_placedAt);
    }

    const JPH::ShapeRefC shape = makeShape();
    if (!shape)
    {
        return;
    }

    // Create the body based on motion type
    switch (motionType)
    {
    case BodyMotionType::STATIC:
        m_bodyId = world.createStaticBody(shape, pos, rot);
        break;
    case BodyMotionType::DYNAMIC:
        m_bodyId = world.createDynamicBody(shape, pos, rot, mass, friction,
                                           effectiveRestitution(), sweeps);
        break;
    case BodyMotionType::KINEMATIC:
        m_bodyId = world.createKinematicBody(shape, pos, rot);
        break;
    }
    m_isRefused = !hasBody();
    if (hasBody())
    {
        applySurface();
    }
}

SurfaceMaterial RigidBody::surfaceOfBody() const
{
    if (surfaceMaterial == SurfaceMaterial::Default && motionType == BodyMotionType::STATIC
        && getOwner())
    {
        const auto* renderer = getOwner()->getComponent<MeshRenderer>();
        return renderer ? renderer->surfaceMaterial() : surfaceMaterial;
    }
    return surfaceMaterial;
}

void RigidBody::applySurface()
{
    m_madeFriction = friction;
    m_madeRestitution = effectiveRestitution();
    m_madeSurface = surfaceOfBody();
    m_world->setBodySurface(m_bodyId, friction, m_madeRestitution);
    // The owning entity's id and the surface material, so that the
    // collision-event bus and the impact sounds can recover both from a Jolt
    // contact without a side map. A body with no owner gets entity id 0.
    m_world->setBodyTags(m_bodyId, getOwner() ? getOwner()->getId() : 0, m_madeSurface);
}

void RigidBody::destroyBody()
{
    if (m_world && hasBody())
    {
        m_world->destroyBody(m_bodyId);
        m_bodyId = JPH::BodyID();
    }
    m_world = nullptr;
    m_isTried = false;
    m_isRefused = false;
}

void RigidBody::syncTransform(float deltaTime)
{
    if (!m_world || !hasBody())
    {
        return;
    }

    Entity* owner = getOwner();
    if (!owner)
    {
        return;
    }

    // Of the body that exists: a new motionType has not reached it yet.
    const BodyMotionType motion = m_madeFrom.motionType;
    if (motion == BodyMotionType::STATIC)
    {
        const glm::mat4 world = owner->getWorldMatrix();
        if (world == m_placedAt)
        {
            return;
        }
        m_placedAt = world;
        const bool isMoved =
            m_world->moveStaticBody(m_bodyId, glm::vec3(world[3]), worldRotationOf(world));
        m_editMoveCount += isMoved && m_world->isPausedForEditing() ? 1u : 0u;
    }
    else if (m_world->isPausedForEditing()
             || (motion == BodyMotionType::KINEMATIC && m_world->isPaused()))
    {
        // Edit mode (3D_E-1367): the author's transform wins, so a gizmo
        // move sticks, and the body starts Play at rest from there. The game's
        // own pause leaves a dynamic body alone, so it keeps its speed.
        const glm::mat4 world = owner->getWorldMatrix();
        const bool isMoved =
            m_world->holdBodyAt(m_bodyId, glm::vec3(world[3]), worldRotationOf(world));
        m_editMoveCount += isMoved && m_world->isPausedForEditing() ? 1u : 0u;
    }
    else if (motion == BodyMotionType::DYNAMIC)
    {
        // Physics -> entity. Phase 10.9 Ph9: write the quaternion-derived
        // local matrix directly into the Transform's matrix override
        // instead of round-tripping through Euler. Past ±90° pitch
        // `glm::eulerAngles` loses information (gimbal lock), so a
        // tumbling body's orientation drifts within a frame; the matrix
        // path bypasses that conversion entirely. The Euler `rotation`
        // field is still updated as a best-effort approximation so any
        // legacy reader (editor inspector display, scripting) sees a
        // sensible — if lossy at ±90° — value.
        const glm::vec3 pos = m_world->getBodyPosition(m_bodyId);
        const glm::quat rot = m_world->getBodyRotation(m_bodyId);

        // The body's pose is in WORLD space; the Transform is local to the
        // parent. With no parent the two are the same. With one, build the
        // world matrix the body wants, keeping the size the entity has in
        // the world now, and take it into the parent's space. A parent
        // with zero scale cannot be inverted: then the pose is written as
        // if there were no parent, as before.
        const glm::vec3 scale = owner->transform.scale;
        const bool mirrored = ((scale.x < 0.0f) != (scale.y < 0.0f)) != (scale.z < 0.0f);
        glm::mat4 local =
            glm::translate(glm::mat4(1.0f), pos) * glm::mat4_cast(rot)
            * glm::scale(glm::mat4(1.0f), scaleOnBodyAxes(glm::abs(scale), mirrored));
        glm::quat localRot = rot;
        const Entity* parent = owner->getParent();
        if (parent)
        {
            const glm::mat4 parentWorld = parent->getWorldMatrix();
            if (std::abs(glm::determinant(glm::mat3(parentWorld))) > 1e-12f)
            {
                const glm::vec3 worldScale = sizeOnBodyAxes(owner->getWorldMatrix());
                local = glm::inverse(parentWorld) * glm::translate(glm::mat4(1.0f), pos)
                        * glm::mat4_cast(rot) * glm::scale(glm::mat4(1.0f), worldScale);
                localRot = worldRotationOf(local);
            }
        }

        owner->transform.position = glm::vec3(local[3]);
        // Transform::rotation is Euler DEGREES applied X, then Y, then Z
        // (entity.h), so extract in that order and convert. glm::eulerAngles
        // gave radians in another order, so the inspector showed nonsense.
        glm::vec3 xyz(0.0f);
        glm::extractEulerAngleXYZ(rotationBeforeScale(localRot, scale), xyz.x, xyz.y, xyz.z);
        owner->transform.rotation = glm::degrees(xyz);
        owner->transform.setLocalMatrix(local);
    }
    else if (motion == BodyMotionType::KINEMATIC)
    {
        // Entity -> physics
        // Position and rotation both from the world matrix, so a parented
        // entity's body turns with its parent. Transform::rotation is Euler
        // degrees applied X, Y, Z; reading it as radians turned a kinematic
        // body about 57x too little.
        const glm::mat4 world = owner->getWorldMatrix();
        if (deltaTime > 0.0f)
        {
            // Moved, not teleported: the world moves the body here over this
            // frame's physics steps, with the velocity of the move, so it
            // carries and pushes the dynamic bodies it touches.
            m_world->setKinematicTarget(m_bodyId, glm::vec3(world[3]), worldRotationOf(world));
        }
        else
        {
            m_world->setBodyTransform(m_bodyId, glm::vec3(world[3]), worldRotationOf(world));
        }
    }
}

void RigidBody::addForce(const glm::vec3& force)
{
    if (m_world && hasBody() && motionType == BodyMotionType::DYNAMIC)
    {
        m_world->applyForce(m_bodyId, force);
    }
}

void RigidBody::addImpulse(const glm::vec3& impulse)
{
    if (m_world && hasBody() && motionType == BodyMotionType::DYNAMIC)
    {
        m_world->applyImpulse(m_bodyId, impulse);
    }
}

void RigidBody::setCollisionMesh(const glm::vec3* positions, size_t vertexCount,
                                  const uint32_t* indices, size_t indexCount)
{
    ++m_collisionMeshRevision;
    collisionVertices.assign(positions, positions + vertexCount);
    if (indices && indexCount > 0)
    {
        collisionIndices.assign(indices, indices + indexCount);
    }
    else
    {
        collisionIndices.clear();
    }
}

void RigidBody::update(float deltaTime)
{
    syncTransform(deltaTime);
}

std::unique_ptr<Component> RigidBody::clone() const
{
    auto copy = std::make_unique<RigidBody>();
    copy->motionType = motionType;
    copy->shapeType = shapeType;
    copy->shapeSize = shapeSize;
    copy->mass = mass;
    copy->friction = friction;
    copy->restitution = restitution;
    copy->surfaceMaterial = surfaceMaterial;
    copy->sweeps = sweeps;
    copy->collisionVertices = collisionVertices;
    copy->collisionIndices = collisionIndices;
    copy->m_ownMeshShape = m_ownMeshShape;
    copy->m_ownMeshShapeContent = m_ownMeshShapeContent;
    copy->m_ownMeshShapeType = m_ownMeshShapeType;
    copy->setEnabled(isEnabled());
    // Note: body is NOT cloned — must call createBody() on the clone
    return copy;
}

} // namespace Vestige
