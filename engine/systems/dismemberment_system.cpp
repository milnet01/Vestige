// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberment_system.cpp
/// @brief DismembermentSystem implementation.
#include "systems/dismemberment_system.h"

#include "animation/skeleton_animator.h"
#include "core/engine.h"
#include "core/logger.h"
#include "physics/jolt_helpers.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/ragdoll_system.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

namespace Vestige
{

namespace
{

/// Flesh weighs about what water does (kg per cubic metre).
constexpr float LIMB_DENSITY = 1000.0f;
constexpr float MIN_LIMB_MASS = 0.1f;
constexpr float MAX_LIMB_MASS = 1000.0f;

bool isFinite(const glm::vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

std::shared_ptr<Mesh> upload(const MeshGeometry& geometry)
{
    auto mesh = std::make_shared<Mesh>();
    mesh->upload(geometry.vertices, geometry.indices);
    return mesh;
}

/// The character an entity is or belongs to: the static box of a mesh reports
/// the mesh's own entity, which the model keeps below the character's.
const Entity* findDismemberable(const Entity* entity)
{
    while (entity && !entity->getComponent<DismemberableComponent>())
    {
        entity = entity->getParent();
    }
    return entity;
}

/// Adds a child that draws a mesh the way @a like draws its own, as transient
/// as @a parent or more: neither is saved.
Entity& addMeshChild(Scene& scene, Entity& parent, const std::string& name,
                     const MeshGeometry& geometry, const std::shared_ptr<Material>& material,
                     const MeshRenderer& like)
{
    Entity* child = parent.addChild(std::make_unique<Entity>(name));
    child->setTransient(true);
    auto* renderer = child->addComponent<MeshRenderer>(upload(geometry), material);
    renderer->setCastsShadow(like.castsShadow());
    renderer->setSurfaceMaterial(like.surfaceMaterial());
    renderer->setBlocksMovement(false);
    scene.registerEntityRecursive(child);
    return *child;
}

} // namespace

bool DismembermentSystem::initialize(Engine& engine)
{
    m_scenes = &engine.getSceneManager();
    m_physics = &engine.getPhysicsWorld();
    m_jobs = &engine.getJobSystem();
    m_bus = &engine.getEventBus();
    m_ragdolls = engine.getSystemRegistry().getSystem<RagdollSystem>();
    // Limbs left when Play ends without a restore (its copy was dropped) would
    // otherwise hang in the edited scene.
    m_playbackGate.attach(*m_bus, [this](bool playing)
    {
        m_hits.clear();
        m_orders.clear();
        Scene* scene = m_scenes->getActiveScene();
        if (!playing && scene)
        {
            m_limbs.trimTo(*scene, 0);
        }
    });
    m_collisionSub = m_bus->subscribe<CollisionEvent>(
        [this](const CollisionEvent& event) { onCollision(event); });
    return true;
}

void DismembermentSystem::shutdown()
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
    m_jobs = nullptr;
    m_ragdolls = nullptr;
    m_hits.clear();
    m_orders.clear();
    m_limbs.forget();
}

void DismembermentSystem::onSceneUnload(Scene& /*scene*/)
{
    // The limbs go with the scene's entities.
    m_hits.clear();
    m_orders.clear();
    m_limbs.forget();
}

void DismembermentSystem::update(float deltaTime)
{
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    if (!scene || !m_playbackGate.playing() || m_physics->isPaused())
    {
        return;
    }
    // Before the new limbs, so that each keeps its whole lifetime.
    if (!m_limbs.empty())
    {
        m_limbs.update(*scene, deltaTime);
    }
    if (DismemberableComponent::liveCount() > 0)
    {
        // One pointer is all a std::function holds without allocating.
        struct Step
        {
            DismembermentSystem& system;
            bool gpuUsed;
        };
        Step step{*this, false};
        scene->forEachEntity([&step](Entity& entity)
        {
            auto* dismemberable = entity.getComponent<DismemberableComponent>();
            if (!dismemberable || !entity.isActive())
            {
                return;
            }
            if (auto cut = dismemberable->step(*step.system.m_jobs, step.gpuUsed))
            {
                step.system.m_finished.push_back({entity.getId(), std::move(*cut)});
            }
        });
    }
    for (const FinishedCut& finished : m_finished)
    {
        finishCut(*scene, finished);
    }
    m_finished.clear();
    applyHits(*scene);
    applyOrders(*scene);
}

void DismembermentSystem::severLimb(std::uint32_t entityId, const std::string& limb,
                                    const glm::vec3& impulse)
{
    if (!m_playbackGate.playing())
    {
        return;
    }
    if (!isFinite(impulse))
    {
        Logger::warning("Severing a limb of entity " + std::to_string(entityId)
                        + " refused: the impulse is not finite");
        return;
    }
    m_orders.push_back({entityId, limb, impulse});
}

void DismembermentSystem::onCollision(const CollisionEvent& event)
{
    if (!event.isEnter || DismemberableComponent::liveCount() == 0 || !m_playbackGate.playing())
    {
        return;
    }
    Scene* scene = m_scenes->getActiveScene();
    if (!scene)
    {
        return;
    }
    const auto find = [scene](std::uint32_t entityId) -> const Entity*
    {
        return entityId != 0 ? scene->findEntityById(entityId) : nullptr;
    };
    for (Strike strike : strikesOf(event))
    {
        const Entity* entity = findDismemberable(find(strike.struckId));
        const Entity* striker = find(strike.strikerId);
        const auto* body = striker ? striker->getComponent<RigidBody>() : nullptr;
        // Falling on the floor breaks no limb off; something moving can. A limp
        // limb landing on one, its own or another's, is no hit: a limp character's
        // RigidBody is switched off. A severed limb starts out touching the
        // character it came off.
        if (entity && strike.strikerSpeed > 0.0f && striker != entity && body
            && (body->isEnabled() || body->hasBody()) && !m_limbs.contains(strike.strikerId))
        {
            strike.struckId = entity->getId();
            addStrike(m_hits, strike);
        }
    }
}

void DismembermentSystem::applyHits(Scene& scene)
{
    for (const Strike& hit : m_hits)
    {
        Entity* entity = scene.findEntityById(hit.struckId);
        auto* dismemberable = entity ? entity->getComponent<DismemberableComponent>() : nullptr;
        if (!dismemberable)
        {
            continue;
        }
        const SeverOrder order =
            dismemberable->takeHit(hit.point, hit.impulse, hit.strikerSpeed);
        if (order.joint >= 0)
        {
            dismemberable->sever(order);
        }
    }
    m_hits.clear();
}

void DismembermentSystem::applyOrders(Scene& scene)
{
    for (const NamedOrder& named : m_orders)
    {
        Entity* entity = scene.findEntityById(named.entityId);
        auto* dismemberable = entity ? entity->getComponent<DismemberableComponent>() : nullptr;
        const auto* animator = entity ? entity->getComponent<SkeletonAnimator>() : nullptr;
        SeverOrder order;
        order.impulse = named.impulse;
        if (dismemberable && animator && animator->getSkeleton())
        {
            order.joint = animator->getSkeleton()->findJoint(named.limb);
            for (const DismembermentZone& zone : dismemberable->getZones().getZones())
            {
                if (order.joint < 0 && zone.zoneName == named.limb)
                {
                    order.joint = zone.boneIndex;
                }
            }
        }
        if (!dismemberable || !dismemberable->sever(order))
        {
            const char* problem = dismemberable ? dismemberable->problem()
                                                : "it has no Dismemberable component";
            Logger::warning("Entity " + std::to_string(named.entityId) + " cannot lose '"
                            + named.limb + "': "
                            + (problem ? problem
                                       : "it has no such limb, has lost it, or hangs from it"));
        }
    }
    m_orders.clear();
}

void DismembermentSystem::finishCut(Scene& scene, const FinishedCut& finished)
{
    Entity* entity = scene.findEntityById(finished.entityId);
    auto* dismemberable = entity ? entity->getComponent<DismemberableComponent>() : nullptr;
    const SeverOrder& order = finished.cut.order;
    const std::optional<glm::mat4> place =
        dismemberable ? dismemberable->jointPlace(order.joint) : std::nullopt;
    if (!place)
    {
        return;
    }
    if (finished.cut.limb.hull.empty())
    {
        Logger::warning("'" + entity->getName() + "': no mesh follows the severed joint, so "
                        "nothing came off");
        return;
    }

    // The limb leaves as its body moved, so read that before it goes.
    JPH::BodyInterface& bodies = m_physics->getBodyInterface();
    glm::vec3 velocity(0.0f);
    glm::vec3 spin(0.0f);
    const auto* ragdoll = entity->getComponent<RagdollComponent>();
    if (ragdoll && ragdoll->hasBodies())
    {
        const JPH::BodyID body = ragdoll->getRagdoll().getBodyIdForJoint(order.joint);
        if (!body.IsInvalid())
        {
            velocity = toGlm(bodies.GetLinearVelocity(body));
            spin = toGlm(bodies.GetAngularVelocity(body));
        }
    }
    const bool hitIsInVelocity = order.strikerSpeed > 0.0f && ragdoll && ragdoll->isLimp();
    if (m_ragdolls)
    {
        m_ragdolls->severJoint(finished.entityId, order.joint);
    }

    m_limbs.trimTo(scene, MAX_LIVE_LIMBS - 1);
    Entity* limb = scene.createEntity(entity->getName() + " limb");
    limb->setTransient(true);
    limb->transform.setLocalMatrix(*place);
    removeLimbFromMeshes(scene, *dismemberable, finished.cut, *limb);

    auto* body = limb->addComponent<RigidBody>();
    body->motionType = BodyMotionType::DYNAMIC;
    body->sweeps = false;
    body->shapeType = CollisionShapeType::CONVEX_HULL;
    body->collisionVertices = finished.cut.limb.hull;
    body->mass =
        std::clamp(finished.cut.limb.volume * LIMB_DENSITY, MIN_LIMB_MASS, MAX_LIMB_MASS);
    body->friction = 0.6f;
    body->restitution = 0.1f;
    limb->update(0.0f);  // the body and this frame's drawing read the world matrix
    body->createBody(*m_physics);
    if (!body->hasBody())
    {
        scene.removeEntity(limb->getId());  // it would hang in the air
        return;
    }

    const float strength = glm::length(order.impulse);
    if (strength > 0.0f && !hitIsInVelocity)
    {
        float speed = std::min(strength / body->mass,
                               bodies.GetMaxLinearVelocity(body->getBodyId()));
        if (order.strikerSpeed > 0.0f)
        {
            speed = std::min(speed, order.strikerSpeed);
        }
        velocity += order.impulse / strength * speed;
    }
    bodies.SetLinearAndAngularVelocity(body->getBodyId(), toJolt(velocity), toJolt(spin));
    m_limbs.add(limb->getId(), std::clamp(dismemberable->limbLifetime,
                                          DismemberableComponent::MIN_LIFETIME,
                                          DismemberableComponent::MAX_LIFETIME));
}

void DismembermentSystem::removeLimbFromMeshes(Scene& scene, DismemberableComponent& dismemberable,
                                               const DismemberableComponent::Finished& cut,
                                               Entity& limb)
{
    for (std::size_t i = 0; i < cut.limb.meshes.size(); ++i)
    {
        const CutMesh& halves = cut.limb.meshes[i];
        Entity* meshEntity = halves.cut ? scene.findEntityById(cut.meshEntities[i]) : nullptr;
        auto* renderer = meshEntity ? meshEntity->getComponent<MeshRenderer>() : nullptr;
        if (!renderer)
        {
            continue;
        }
        const std::shared_ptr<Material> outside = renderer->getMaterial();
        const std::shared_ptr<Material> inside =
            dismemberable.insideMaterial ? dismemberable.insideMaterial : outside;

        addMeshChild(scene, limb, "Skin", halves.limb, outside, *renderer);
        if (!halves.limbCap.empty())
        {
            addMeshChild(scene, limb, "Cut face", halves.limbCap, inside, *renderer);
        }
        if (halves.body.empty())
        {
            renderer->setEnabled(false);
        }
        else
        {
            renderer->setMesh(upload(halves.body));
        }
        dismemberable.noteMesh(*meshEntity, std::make_shared<MeshGeometry>(halves.body));
        if (!halves.bodyCap.empty())
        {
            // Skinned like the rest, so a later cut higher up takes it along.
            Entity& stump = addMeshChild(scene, *meshEntity, "Cut face", halves.bodyCap, inside,
                                         *renderer);
            stump.getComponent<MeshRenderer>()->setCullingBounds(renderer->getCullingBounds());
            dismemberable.noteMesh(stump, std::make_shared<MeshGeometry>(halves.bodyCap));
        }
    }
}

} // namespace Vestige
