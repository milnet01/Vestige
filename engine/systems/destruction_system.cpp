// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file destruction_system.cpp
/// @brief DestructionSystem implementation.
#include "systems/destruction_system.h"

#include "core/engine.h"
#include "core/logger.h"
#include "physics/breakable_component.h"
#include "physics/collision_event.h"
#include "physics/jolt_helpers.h"
#include "physics/rigid_body.h"
#include "physics/static_collider_bodies.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace Vestige
{

// One object always fits in a frame, and no piece is removed in the frame it
// is made to make room for another.
static_assert(DestructionSystem::MAX_PIECES_PER_FRAME >= BreakableComponent::MAX_PIECES);
static_assert(DestructionSystem::MAX_PIECES_PER_FRAME <= DestructionSystem::MAX_LIVE_PIECES);

namespace
{

bool isFinite(const glm::vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

/// Where an object was, and how it was moving, when it broke.
struct Motion
{
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 centerOfMass{0.0f};
    glm::vec3 linearVelocity{0.0f};
    glm::vec3 angularVelocity{0.0f};
};

Motion motionOf(const Entity& entity, const RigidBody& body, const PhysicsWorld& physics)
{
    Motion motion;
    if (body.motionType == BodyMotionType::STATIC)
    {
        // The editor or a script can move the object, and its static body
        // stays where it was made: break it where it is drawn.
        const glm::mat4 world = entity.getWorldMatrix();
        motion.position = glm::vec3(world[3]);
        motion.rotation = worldRotationOf(world);
        return motion;
    }
    const JPH::BodyID id = body.getBodyId();
    const JPH::BodyInterface& bodies = physics.getBodyInterface();
    motion.position = physics.getBodyPosition(id);
    motion.rotation = physics.getBodyRotation(id);
    motion.centerOfMass = toGlm(bodies.GetCenterOfMassPosition(id));
    motion.linearVelocity = toGlm(bodies.GetLinearVelocity(id));
    motion.angularVelocity = toGlm(bodies.GetAngularVelocity(id));
    return motion;
}

/// The share of a hit a piece centred at @p center gets, by its distance from
/// the @p point struck: all of it there, half at @p reach. Double, because a
/// script can name a point so far off that a float's square of it is infinite.
double hitShare(const glm::vec3& center, const glm::vec3& point, float reach)
{
    const double ratio = glm::distance(glm::dvec3(center), glm::dvec3(point))
                         / static_cast<double>(std::max(reach, 1e-3f));
    return 1.0 / (1.0 + ratio * ratio);
}

} // namespace

bool DestructionSystem::initialize(Engine& engine)
{
    m_scenes = &engine.getSceneManager();
    m_physics = &engine.getPhysicsWorld();
    m_staticBoxes = &engine.getStaticColliderBodies();
    m_jobs = &engine.getJobSystem();
    m_bus = &engine.getEventBus();
    // Pieces left when Play ends without a restore (its copy was dropped)
    // would otherwise hang in the edited scene.
    m_playbackGate.attach(*m_bus, [this](bool playing)
    {
        m_requests.clear();
        Scene* scene = m_scenes->getActiveScene();
        if (!playing && scene)
        {
            removeOldestPieces(*scene, m_livePieces.size());
        }
    });
    m_collisionSub = m_bus->subscribe<CollisionEvent>(
        [this](const CollisionEvent& event) { onCollision(event); });
    return true;
}

void DestructionSystem::shutdown()
{
    m_playbackGate.detach();
    if (m_bus != nullptr && m_collisionSub != 0)
    {
        m_bus->unsubscribe(m_collisionSub);
    }
    m_collisionSub = 0;
    m_bus = nullptr;
    m_scenes = nullptr;
    m_physics = nullptr;
    m_staticBoxes = nullptr;
    m_jobs = nullptr;
    m_requests.clear();
    m_livePieces.clear();
}

void DestructionSystem::onSceneUnload(Scene& /*scene*/)
{
    // The pieces go with the scene's entities.
    m_requests.clear();
    m_livePieces.clear();
}

void DestructionSystem::update(float deltaTime)
{
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    if (!scene)
    {
        return;
    }
    if (BreakableComponent::liveCount() > 0)
    {
        updatePieces(*scene);
    }
    if (!m_playbackGate.playing())
    {
        return;
    }
    // Before the new breaks, so a new piece keeps its whole lifetime.
    if (!m_livePieces.empty() && !m_physics->isPaused())
    {
        removeExpiredPieces(*scene, deltaTime);
    }
    if (!m_requests.empty())
    {
        applyBreaks(*scene);
    }
}

void DestructionSystem::breakEntity(std::uint32_t entityId, const glm::vec3& worldPoint,
                                    const glm::vec3& impulse)
{
    if (!m_playbackGate.playing())
    {
        return;
    }
    if (!isFinite(worldPoint) || !isFinite(impulse))
    {
        Logger::warning("Breaking entity " + std::to_string(entityId)
                        + " refused: the point or the impulse is not finite");
        return;
    }
    m_requests.push_back({entityId, worldPoint, impulse, 0.0f, false});
}

void DestructionSystem::onCollision(const CollisionEvent& event)
{
    if (!event.isEnter || BreakableComponent::liveCount() == 0 || !m_playbackGate.playing())
    {
        return;
    }
    Scene* scene = m_scenes->getActiveScene();
    if (!scene)
    {
        return;
    }
    // The normal points from body A to body B, so the hit pushes B along it.
    const std::pair<std::uint32_t, float> sides[] = {{event.entityA, -1.0f},
                                                     {event.entityB, 1.0f}};
    for (const auto& [entityId, direction] : sides)
    {
        const Entity* entity = entityId != 0 ? scene->findEntityById(entityId) : nullptr;
        const auto* breakable = entity ? entity->getComponent<BreakableComponent>() : nullptr;
        if (breakable && breakable->isEnabled() && !breakable->isFractured()
            && breakable->breaksUnder(event.impulse))
        {
            // Queued: this runs inside the event dispatch, and other
            // listeners may still want the entity whole.
            m_requests.push_back({entityId, event.point, direction * event.impulse * event.normal,
                                  event.approachSpeed, true});
        }
    }
}

void DestructionSystem::updatePieces(Scene& scene)
{
    // One object uses the GPU per frame, so a scene full of breakables does
    // not hold up its first frame.
    bool gpuFree = true;
    scene.forEachEntity([this, &gpuFree](Entity& entity)
    {
        auto* breakable = entity.getComponent<BreakableComponent>();
        if (breakable && breakable->updatePieces(*m_jobs, gpuFree))
        {
            gpuFree = false;
        }
    });
}

void DestructionSystem::applyBreaks(Scene& scene)
{
    std::size_t kept = 0;
    std::size_t made = 0;
    bool frameFull = false;
    for (std::size_t i = 0; i < m_requests.size(); ++i)
    {
        const BreakRequest request = m_requests[i];
        Entity* entity = scene.findEntityById(request.entityId);
        if (!entity)
        {
            continue;
        }
        auto* breakable = entity->getComponent<BreakableComponent>();
        if (breakable && breakable->isFractured())
        {
            continue;
        }
        if (breakable && breakable->isEnabled()
            && (breakable->getStatus() == FractureStatus::NotPrepared
                || breakable->getStatus() == FractureStatus::Preparing))
        {
            // Its pieces are not cut yet: an order waits for them, a hit is over.
            if (!request.fromHit)
            {
                m_requests[kept++] = request;
            }
            continue;
        }
        if (const char* problem = breakableProblem(*entity))
        {
            Logger::warning("Breakable '" + entity->getName() + "': " + problem);
            continue;
        }
        // Once one object has to wait, so do all behind it: they break in order.
        const std::size_t count = breakable->getPieces().size();
        frameFull = frameFull || made + count > MAX_PIECES_PER_FRAME;
        if (frameFull)
        {
            m_requests[kept++] = request;
            continue;
        }
        made += count;
        shatter(scene, *entity, *breakable, request);
    }
    m_requests.resize(kept);
}

void DestructionSystem::shatter(Scene& scene, Entity& entity, BreakableComponent& breakable,
                                const BreakRequest& request)
{
    auto& body = *entity.getComponent<RigidBody>();
    auto& renderer = *entity.getComponent<MeshRenderer>();
    Motion motion = motionOf(entity, body, *m_physics);
    const std::vector<BreakablePiece> pieces = breakable.shatter();

    float reach = 0.0f;
    float totalVolume = 0.0f;
    for (const BreakablePiece& piece : pieces)
    {
        reach = std::max(reach, glm::length(piece.centroid - pieces.front().centroid));
        totalVolume += piece.volume;
    }
    // A dynamic object's pieces share out its own mass, so that breaking it
    // changes no momentum. Any other object has no mass of its own.
    const float density = body.motionType == BodyMotionType::DYNAMIC
                              ? body.mass / totalVolume
                              : std::clamp(breakable.fragmentMassDensity,
                                           BreakableComponent::MIN_DENSITY,
                                           BreakableComponent::MAX_DENSITY);
    const float totalMass = density * totalVolume;

    glm::vec3 impulse = request.impulse;
    if (request.approachSpeed > 0.0f)
    {
        if (body.motionType == BodyMotionType::DYNAMIC)
        {
            // The physics step already gave the whole object this push, less
            // what the ground under it took. So the pieces only differ in
            // their shares: together they keep the object's motion.
            motion.linearVelocity -= impulse / totalMass;
        }
        else
        {
            // The hit was measured against an object that cannot move. The
            // pieces can, so they take only what a body of their weight would.
            const float strikerMass = glm::length(impulse) / request.approachSpeed;
            impulse *= totalMass / (totalMass + strikerMass);
        }
    }

    double sharedMass = 0.0;
    for (const BreakablePiece& piece : pieces)
    {
        const glm::vec3 center = motion.position + motion.rotation * piece.centroid;
        sharedMass += static_cast<double>(density * piece.volume)
                      * hitShare(center, request.point, reach);
    }

    // The object goes before its pieces arrive in its place. A fixed one also
    // has a box for its mesh, which the static boxes would keep a while longer.
    m_staticBoxes->removeBoxesOf(*m_physics, entity.getId());
    body.destroyBody();
    body.setEnabled(false);
    renderer.setEnabled(false);

    if (m_livePieces.size() + pieces.size() > MAX_LIVE_PIECES)
    {
        removeOldestPieces(scene, m_livePieces.size() + pieces.size() - MAX_LIVE_PIECES);
    }

    const float lifetime = std::clamp(breakable.fragmentLifetime,
                                      BreakableComponent::MIN_LIFETIME,
                                      BreakableComponent::MAX_LIFETIME);
    const auto addMesh = [&renderer](Entity& to, const std::shared_ptr<Mesh>& mesh,
                                     const std::shared_ptr<Material>& material)
    {
        auto* pieceRenderer = to.addComponent<MeshRenderer>(mesh, material);
        pieceRenderer->setCastsShadow(renderer.castsShadow());
        pieceRenderer->setSurfaceMaterial(renderer.surfaceMaterial());
        pieceRenderer->setBlocksMovement(false);
    };
    const std::string name = entity.getName() + " piece";
    for (const BreakablePiece& piece : pieces)
    {
        const glm::vec3 center = motion.position + motion.rotation * piece.centroid;
        Entity* fragment = scene.createEntity(name);
        fragment->setTransient(true);
        fragment->transform.setLocalMatrix(glm::translate(glm::mat4(1.0f), center)
                                           * glm::mat4_cast(motion.rotation));
        if (piece.outer)
        {
            addMesh(*fragment, piece.outer, renderer.getMaterial());
        }
        if (piece.inside)
        {
            Entity* cutFaces = fragment->addChild(std::make_unique<Entity>("Cut faces"));
            addMesh(*cutFaces, piece.inside, breakable.insideMaterial);
            scene.registerEntityRecursive(cutFaces);
        }

        auto* fragmentBody = fragment->addComponent<RigidBody>();
        fragmentBody->motionType = BodyMotionType::DYNAMIC;
        fragmentBody->shapeType = CollisionShapeType::CONVEX_HULL;
        fragmentBody->collisionVertices = piece.hull;
        fragmentBody->mass = density * piece.volume;
        fragmentBody->friction = body.friction;
        fragmentBody->restitution = body.restitution;
        fragmentBody->surfaceMaterial = body.surfaceMaterial;

        fragment->update(0.0f);  // the body and this frame's drawing read the world matrix
        fragmentBody->createBody(*m_physics);
        if (!fragmentBody->hasBody())
        {
            scene.removeEntity(fragment->getId());  // it would hang in the air
            continue;
        }
        // Double: a script's impulse can be as large as a float holds, and
        // Jolt's own limit turns an infinite speed into a standstill.
        JPH::BodyInterface& bodies = m_physics->getBodyInterface();
        glm::dvec3 velocity =
            glm::dvec3(motion.linearVelocity
                       + glm::cross(motion.angularVelocity, center - motion.centerOfMass))
            + glm::dvec3(impulse) * (hitShare(center, request.point, reach) / sharedMass);
        const double speed = glm::length(velocity);
        const double maxSpeed = bodies.GetMaxLinearVelocity(fragmentBody->getBodyId());
        if (speed > maxSpeed)
        {
            velocity *= maxSpeed / speed;
        }
        bodies.SetLinearAndAngularVelocity(fragmentBody->getBodyId(), toJolt(glm::vec3(velocity)),
                                           toJolt(motion.angularVelocity));
        m_livePieces.push_back({fragment->getId(), lifetime});
    }
}

void DestructionSystem::removeExpiredPieces(Scene& scene, float deltaTime)
{
    const auto expired = [&](LivePiece& piece)
    {
        piece.secondsLeft -= deltaTime;
        if (piece.secondsLeft > 0.0f && scene.findEntityById(piece.entityId))
        {
            return false;
        }
        scene.removeEntity(piece.entityId);
        return true;
    };
    m_livePieces.erase(std::remove_if(m_livePieces.begin(), m_livePieces.end(), expired),
                       m_livePieces.end());
}

void DestructionSystem::removeOldestPieces(Scene& scene, std::size_t count)
{
    count = std::min(count, m_livePieces.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        scene.removeEntity(m_livePieces[i].entityId);
    }
    m_livePieces.erase(m_livePieces.begin(),
                       m_livePieces.begin() + static_cast<std::ptrdiff_t>(count));
}

} // namespace Vestige
