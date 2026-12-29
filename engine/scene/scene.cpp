// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene.cpp
/// @brief Scene implementation.
#include "scene/scene.h"
#include "animation/motion_matching_component.h"
#include "physics/cloth_component.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "scene/camera_component.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "utils/entity_references.h"

#include <algorithm>
#include <cassert>
#include <unordered_set>
#include <utility>

namespace Vestige
{

Scene::Scene(const std::string& name)
    : m_name(name)
    , m_root(std::make_unique<Entity>("Root"))
{
    m_entityIndex[m_root->getId()] = m_root.get();
}

Scene::~Scene() = default;

Entity* Scene::createEntity(const std::string& name)
{
    auto entity = std::make_unique<Entity>(name);
    Entity* ptr = entity.get();

    // S2: index the spawn eagerly so a subsequent `findEntityById` (e.g.
    // a SpawnEntity node writing the new id onto its "entity" output
    // pin, then another node reading it back in the same frame) resolves
    // while the attach-to-tree step is still queued.
    m_entityIndex[ptr->getId()] = ptr;

    if (m_updateDepth > 0)
    {
        m_pendingAdds.emplace_back(std::move(entity), m_root.get());
    }
    else
    {
        m_root->addChild(std::move(entity));
    }
    return ptr;
}

void Scene::update(float deltaTime, bool isEditing)
{
    // S2: wrap the traversal so a component's update (typically a script
    // node) that calls `createEntity` / `removeEntity` gets deferred-
    // until-drain semantics instead of invalidating the walk.
    ScopedUpdate guard(*this);
    m_root->update(deltaTime, glm::mat4(1.0f), isEditing);
}

void Scene::beginUpdate()
{
    ++m_updateDepth;
}

void Scene::endUpdate()
{
    assert(m_updateDepth > 0 && "endUpdate without matching beginUpdate");
    --m_updateDepth;
    // Most updates change nothing, and the drain allocates even then.
    if (m_updateDepth == 0 && !(m_pendingAdds.empty() && m_pendingRemovals.empty()))
    {
        drainPendingMutations();
    }
}

void Scene::drainPendingMutations()
{
    // Adds first: a spawned-then-removed entity in the same frame must
    // be materialised into the tree so the subsequent removal pass can
    // use the normal `removeEntityNow` path
    // (which also handles the S1 active-camera null-out and recurses
    // into descendants).
    //
    // We move out of `m_pendingAdds` into a local and clear the member
    // up-front: `addChild` re-entering the scene (e.g. via a
    // component's onAttach that spawns another entity) would otherwise
    // mutate the vector we're iterating.
    auto adds = std::move(m_pendingAdds);
    m_pendingAdds.clear();
    for (auto& pa : adds)
    {
        if (pa.first && pa.second)
        {
            pa.second->addChild(std::move(pa.first));
        }
    }

    // Removals: dedupe ids so two handlers destroying the same target
    // don't double-destroy (second lookup would return nullptr anyway,
    // but the set makes the intent explicit).
    auto removals = std::move(m_pendingRemovals);
    m_pendingRemovals.clear();
    std::unordered_set<uint32_t> seen;
    seen.reserve(removals.size());
    for (uint32_t id : removals)
    {
        if (!seen.insert(id).second)
        {
            continue;
        }
        removeEntityNow(id);
    }
}

bool Scene::removeEntityNow(uint32_t id)
{
    Entity* entity = findEntityById(id);
    if (!entity || !entity->getParent())
    {
        return false;
    }
    if (m_eventBus)
    {
        // A listener may destroy this entity again, or another one that the
        // caller still holds. Counting as an update puts such changes in the
        // queue; not draining it here leaves them for the next update to end.
        ++m_updateDepth;
        announceDestroyed(*entity);
        --m_updateDepth;
        entity = findEntityById(id);  // a listener may have replaced the scene
        if (!entity)
        {
            return true;
        }
    }
    Entity* parent = entity->getParent();
    unregisterEntityRecursive(entity);
    parent->removeChild(entity);
    return true;
}

void Scene::announceDestroyed(const Entity& entity)
{
    m_eventBus->publish(EntityDestroyedEvent(entity.getId()));
    for (const auto& child : entity.getChildren())
    {
        announceDestroyed(*child);
    }
}

SceneRenderData Scene::collectRenderData(
    bool photosensitiveEnabled,
    const PhotosensitiveLimits& limits) const
{
    SceneRenderData data;
    collectRenderDataRecursive(*m_root, data, nullptr, photosensitiveEnabled, limits);
    return data;
}

void Scene::collectRenderData(
    SceneRenderData& data,
    bool photosensitiveEnabled,
    const PhotosensitiveLimits& limits) const
{
    // Preserve previous capacity hints for first-frame pre-allocation.
    // After the first frame, clear() preserves capacity so no reallocation occurs.
    size_t prevRenderCount = std::max(data.renderItems.capacity(), size_t(64));
    size_t prevTransparentCount = std::max(data.transparentItems.capacity(), size_t(16));

    data.clear();

    data.renderItems.reserve(prevRenderCount);
    data.transparentItems.reserve(prevTransparentCount);

    collectRenderDataRecursive(*m_root, data, nullptr, photosensitiveEnabled, limits);
}

std::vector<AABB> Scene::collectColliders() const
{
    std::vector<AABB> colliders;
    collectCollidersRecursive(*m_root, colliders, nullptr);
    return colliders;
}

void Scene::collectColliders(std::vector<AABB>& colliders, uint32_t leftOutEntityId) const
{
    colliders.clear();
    collectCollidersRecursive(*m_root, colliders, nullptr, leftOutEntityId);
}

void Scene::collectEntityColliders(const Entity& entity, std::vector<AABB>& colliders) const
{
    colliders.clear();
    collectCollidersRecursive(entity, colliders, nullptr);
}

void Scene::collectColliders(std::vector<AABB>& colliders, std::vector<BodyTag>& tags) const
{
    colliders.clear();
    tags.clear();
    collectCollidersRecursive(*m_root, colliders, &tags);
}

Entity* Scene::findEntity(const std::string& name)
{
    if (m_root->getName() == name)
    {
        return m_root.get();
    }
    return m_root->findDescendant(name);
}

Entity* Scene::findEntityById(uint32_t id)
{
    auto it = m_entityIndex.find(id);
    return (it != m_entityIndex.end()) ? it->second : nullptr;
}

Entity* Scene::getRoot()
{
    return m_root.get();
}

const std::string& Scene::getName() const
{
    return m_name;
}

void Scene::setName(const std::string& name)
{
    m_name = name;
}

void Scene::setActiveCamera(CameraComponent* camera)
{
    // Store the owner's id, not the pointer: the component can be removed
    // from its entity without the scene hearing about it (3D_E-0852).
    const Entity* owner = camera ? camera->getOwner() : nullptr;
    m_activeCameraEntityId = owner ? owner->getId() : 0;
}

CameraComponent* Scene::getActiveCamera() const
{
    // Looked up on every call, so a removed entity or component gives
    // nullptr instead of a dangling pointer. Cost: one hash lookup and one
    // component-map lookup.
    if (m_activeCameraEntityId == 0)
    {
        return nullptr;
    }
    auto it = m_entityIndex.find(m_activeCameraEntityId);
    return (it != m_entityIndex.end()) ? it->second->getComponent<CameraComponent>() : nullptr;
}

Scene::Replacement::Replacement(Scene& scene, Kind kind)
    : m_scene(scene)
{
    // Unload is announced before the clear, so handlers still find the old
    // entities (INV-1).
    if (m_scene.m_replacementDepth++ == 0 && m_scene.m_eventBus)
    {
        m_scene.m_eventBus->publish(SceneUnloadedEvent(&m_scene, kind == Kind::Restore));
    }
    m_scene.clearEntities();
    // Other contents are not the old file's: a bake would write into its
    // folder (3D_E-1461). A load or save records the new path afterwards.
    if (kind == Kind::NewContents)
    {
        m_scene.m_sourcePath.clear();
    }
}

Scene::Replacement::~Replacement()
{
    if (--m_scene.m_replacementDepth == 0 && m_scene.m_eventBus)
    {
        m_scene.m_eventBus->publish(SceneLoadedEvent(&m_scene));
    }
}

void Scene::clearEntities()
{
    m_activeCameraEntityId = 0;
    // Mutations queued during an update walk belong to the old scene: their
    // parents die with the old root, so draining them would write into freed
    // memory. Drop them with it.
    m_pendingAdds.clear();
    m_pendingRemovals.clear();
    m_root = std::make_unique<Entity>("Root");
    m_entityIndex.clear();
    m_entityIndex[m_root->getId()] = m_root.get();
}

bool Scene::removeEntity(uint32_t id)
{
    Entity* entity = findEntityById(id);
    if (!entity || entity == m_root.get())
    {
        return false;
    }

    if (m_updateDepth > 0)
    {
        // S2: defer. The entity stays alive and reachable (in
        // m_entityIndex) until the outermost `ScopedUpdate` releases.
        // The walk in flight above us still sees this entity — removal
        // semantics are "apply after the current traversal", not "skip
        // during it". An entity spawned in this same update has no parent
        // yet; the drain attaches it before it removes it.
        m_pendingRemovals.push_back(id);
        return true;
    }

    return removeEntityNow(id);
}

Entity* Scene::duplicateEntity(uint32_t entityId)
{
    Entity* original = findEntityById(entityId);
    if (!original || original == m_root.get())
    {
        return nullptr;
    }

    auto clone = original->clone();
    EntityReferences::retargetCopy(*original, *clone);

    // Place as sibling (same parent as original)
    Entity* parent = original->getParent();
    if (!parent)
    {
        parent = m_root.get();
    }

    Entity* result = clone.get();

    // Index the clone eagerly so findEntityById resolves from the
    // instant duplicateEntity returns, whether we attach now or defer.
    registerEntityRecursive(result);

    if (m_updateDepth > 0)
    {
        // S2: defer attachment (iterator invalidation hazard on the
        // parent's m_children otherwise) — owner stays alive in the
        // pending-adds list until drain.
        m_pendingAdds.emplace_back(std::move(clone), parent);
    }
    else
    {
        parent->addChild(std::move(clone));
    }
    return result;
}

bool Scene::reparentEntity(uint32_t entityId, uint32_t newParentId)
{
    Entity* entity = findEntityById(entityId);
    if (!entity || entity == m_root.get())
    {
        return false;
    }

    // newParentId 0 means reparent to root
    Entity* newParent = (newParentId == 0) ? m_root.get() : findEntityById(newParentId);
    if (!newParent)
    {
        return false;
    }

    if (entity == newParent)
    {
        return false;
    }

    Entity* oldParent = entity->getParent();
    if (!oldParent)
    {
        // A spawn made during an update is indexed but not yet attached.
        return false;
    }
    if (oldParent == newParent)
    {
        return false;
    }

    // Check for cycle: newParent must not be a descendant of entity
    Entity* check = newParent;
    while (check)
    {
        if (check == entity)
        {
            return false;
        }
        check = check->getParent();
    }

    auto detached = oldParent->removeChild(entity);
    if (!detached)
    {
        return false;
    }

    newParent->addChild(std::move(detached));
    return true;
}

void Scene::collectRenderDataRecursive(
    const Entity& entity,
    SceneRenderData& data,
    const SkeletonAnimator* ancestorAnimator,
    bool photosensitiveEnabled,
    const PhotosensitiveLimits& limits) const
{
    if (!entity.isActive())
    {
        return;
    }

    // Invisible entities (and their children) are skipped for rendering
    if (!entity.isVisible())
    {
        return;
    }

    // The animator that poses this entity's mesh: its own, or else the nearest
    // ancestor's.
    const auto* animator = entity.getComponent<SkeletonAnimator>();
    if (!animator)
    {
        animator = ancestorAnimator;
    }

    // Check for MeshRenderer
    auto* meshRenderer = entity.getComponent<MeshRenderer>();
    if (meshRenderer && meshRenderer->isEnabled() && meshRenderer->getMesh() && meshRenderer->getMaterial())
    {
        SceneRenderData::RenderItem item;
        item.mesh = meshRenderer->getMesh().get();
        item.material = meshRenderer->getMaterial().get();
        item.worldMatrix = entity.getWorldMatrix();
        item.worldBounds = meshRenderer->getCullingBounds().transformed(item.worldMatrix);
        item.entityId = entity.getId();
        item.castsShadow = meshRenderer->castsShadow();
        item.isLocked = entity.isLocked();

        if (animator && animator->isEnabled() && animator->hasBones())
        {
            item.boneMatrices = &animator->getBoneMatrices();
            item.prevBoneMatrices = &animator->getPrevBoneMatrices();  // animated motion vectors (R2)
        }
        auto mesh = meshRenderer->getMesh();
        const auto morphSet = mesh->getMorphSet();
        if (animator && animator->isEnabled() && !animator->getMorphWeights(morphSet).empty())
        {
            item.morphWeights = &animator->getMorphWeights(morphSet);
            item.prevMorphWeights = &animator->getPrevMorphWeights(morphSet);  // animated motion vectors (R2)
        }

        // With nothing animating the shapes, the file's own default weights show.
        if (mesh && !item.morphWeights && !mesh->getMorphDefaultWeights().empty())
        {
            item.morphWeights = &mesh->getMorphDefaultWeights();
        }
        // Morph target SSBO from mesh
        if (mesh && mesh->getMorphSSBO() != 0)
        {
            item.morphSSBO = mesh->getMorphSSBO();
            item.morphTargetCount = mesh->getMorphTargetCount();
            item.morphVertexCount = mesh->getMorphVertexCount();
        }

        // BLEND materials go to the transparent list; OPAQUE and MASK go to opaque
        if (item.material->getAlphaMode() == AlphaMode::BLEND)
        {
            data.transparentItems.push_back(item);
        }
        else
        {
            data.renderItems.push_back(item);
        }
    }

    // Check for light components
    auto* dirLight = entity.getComponent<DirectionalLightComponent>();
    if (dirLight && dirLight->isEnabled())
    {
        data.directionalLight = dirLight->light;
        data.hasDirectionalLight = true;
    }

    auto* pointLight = entity.getComponent<PointLightComponent>();
    if (pointLight && pointLight->isEnabled())
    {
        PointLight pl = pointLight->light;
        pl.position = entity.getWorldPosition();
        data.pointLights.push_back(pl);
    }

    auto* spotLight = entity.getComponent<SpotLightComponent>();
    if (spotLight && spotLight->isEnabled())
    {
        SpotLight sl = spotLight->light;
        sl.position = entity.getWorldPosition();
        // The component's direction is in the entity's space: turn it by the
        // world matrix so rotating the entity (or a parent) turns the beam.
        // Scale is divided out by the normalize; a degenerate (zero-scale)
        // matrix keeps the authored direction rather than a NaN one.
        const glm::vec3 worldDir =
            glm::mat3(entity.getWorldMatrix()) * spotLight->light.direction;
        if (glm::dot(worldDir, worldDir) > 1e-12f)
        {
            sl.direction = glm::normalize(worldDir);
        }
        data.spotLights.push_back(sl);
    }

    // Emissive light auto-generation: create a synthetic point light from emissive material.
    // A disabled renderer is not drawn, so its glow lights nothing either.
    auto* emissiveLight = entity.getComponent<EmissiveLightComponent>();
    if (emissiveLight && emissiveLight->isEnabled() && meshRenderer && meshRenderer->isEnabled())
    {
        auto mat = meshRenderer->getMaterial();
        if (mat)
        {
            glm::vec3 emColor = emissiveLight->overrideColor;
            if (emColor == glm::vec3(0.0f))
            {
                emColor = mat->getEmissive() * mat->getEmissiveStrength();
            }

            if (emColor != glm::vec3(0.0f))
            {
                PointLight pl;
                pl.position = entity.getWorldPosition();
                pl.ambient = emColor * 0.05f * emissiveLight->lightIntensity;
                pl.diffuse = emColor * emissiveLight->lightIntensity;
                pl.specular = emColor * emissiveLight->lightIntensity;

                // Attenuation based on radius
                float r = emissiveLight->lightRadius;
                pl.constant = 1.0f;
                pl.linear = 2.0f / r;
                pl.quadratic = 1.0f / (r * r);
                pl.castsShadow = false;

                data.pointLights.push_back(pl);
            }
        }
    }

    // Check for particle emitter
    auto* particleEmitter = entity.getComponent<ParticleEmitterComponent>();
    if (particleEmitter && particleEmitter->isEnabled())
    {
        data.particleEmitters.emplace_back(particleEmitter, entity.getWorldMatrix());

        // Collect coupled light from fire emitters. Phase 10.7 slice
        // C2 threads photosensitive state here so the flicker-speed
        // clamp takes effect at every render-data collection — camera
        // reflection / refraction / id passes all see the same
        // clamped value as the primary view.
        glm::vec3 emitterPos = glm::vec3(entity.getWorldMatrix()[3]);
        auto coupledLight = particleEmitter->getCoupledLight(
            emitterPos, photosensitiveEnabled, limits);
        if (coupledLight.has_value())
        {
            data.pointLights.push_back(coupledLight.value());
        }
    }

    // Check for water surface
    auto* waterSurface = entity.getComponent<WaterSurfaceComponent>();
    if (waterSurface && waterSurface->isEnabled())
    {
        data.waterSurfaces.emplace_back(waterSurface, entity.getWorldMatrix());
    }

    // Check for cloth component
    auto* cloth = entity.getComponent<ClothComponent>();
    if (cloth && cloth->isEnabled() && cloth->isReady())
    {
        SceneRenderData::ClothRenderItem item;
        item.mesh = &cloth->getMesh();
        item.material = cloth->getMaterial().get();
        item.worldMatrix = entity.getWorldMatrix();
        item.worldBounds = cloth->getMesh().getLocalBounds().transformed(item.worldMatrix);
        item.entityId = entity.getId();
        data.clothItems.push_back(item);
    }

    // Recurse into children
    for (const auto& child : entity.getChildren())
    {
        collectRenderDataRecursive(*child, data, animator,
                                   photosensitiveEnabled, limits);
    }
}

void Scene::forEachEntity(const std::function<void(Entity&)>& fn)
{
    if (!m_root) return;
    // S2: wrap the traversal so `fn` can safely call `createEntity` /
    // `removeEntity` — those mutations are queued and drained when the
    // guard releases. The `visit` recursion still uses a bare range-for
    // because the underlying `m_children` vectors do not shrink during
    // the walk (all removes are deferred).
    ScopedUpdate guard(*this);
    std::function<void(Entity&)> visit = [&](Entity& entity)
    {
        fn(entity);
        for (auto& child : entity.getChildren())
        {
            visit(*child);
        }
    };
    for (auto& child : m_root->getChildren())
    {
        visit(*child);
    }
}

void Scene::forEachEntity(const std::function<void(const Entity&)>& fn) const
{
    if (!m_root) return;
    std::function<void(const Entity&)> visit = [&](const Entity& entity)
    {
        fn(entity);
        for (const auto& child : entity.getChildren())
        {
            visit(*child);
        }
    };
    for (const auto& child : m_root->getChildren())
    {
        visit(*child);
    }
}

void Scene::rebuildEntityIndex()
{
    m_entityIndex.clear();
    registerEntityRecursive(m_root.get());
}

void Scene::registerEntityRecursive(Entity* entity)
{
    if (!entity) return;
    m_entityIndex[entity->getId()] = entity;
    for (const auto& child : entity->getChildren())
    {
        registerEntityRecursive(child.get());
    }
}

void Scene::unregisterEntityRecursive(Entity* entity)
{
    if (!entity) return;

    // Forget the active camera if this entity owns it, so the id cannot
    // match again.
    if (entity->getId() == m_activeCameraEntityId)
    {
        m_activeCameraEntityId = 0;
    }

    entity->leaveScene();
    m_entityIndex.erase(entity->getId());
    for (const auto& child : entity->getChildren())
    {
        unregisterEntityRecursive(child.get());
    }
}

void Scene::leaveActive()
{
    forEachEntity([](Entity& entity) { entity.leaveScene(); });
}

void Scene::collectCollidersRecursive(const Entity& entity, std::vector<AABB>& colliders,
                                      std::vector<BodyTag>* tags, uint32_t leftOutEntityId) const
{
    if (!entity.isActive() || entity.getId() == leftOutEntityId)
    {
        return;
    }

    // Physics boxes only (tags are asked for): see the header.
    const RigidBody* body = tags ? entity.getComponent<RigidBody>() : nullptr;
    const bool hasOwnBody = body && body->isEnabled() && body->hasBody();
    if (hasOwnBody && body->motionType != BodyMotionType::STATIC)
    {
        return;
    }
    if (RagdollComponent::liveCount() > 0)
    {
        const auto* ragdoll = entity.getComponent<RagdollComponent>();
        if (ragdoll && (ragdoll->isLimp() || (tags && ragdoll->hasBodies())))
        {
            return;
        }
    }
    if (tags && MotionMatchingComponent::liveCount() > 0)
    {
        const auto* walker = entity.getComponent<MotionMatchingComponent>();
        if (walker && walker->isMatching())
        {
            return;  // a fixed box would stand where it walked away from
        }
    }

    auto* meshRenderer = entity.getComponent<MeshRenderer>();
    if (!hasOwnBody && meshRenderer && meshRenderer->isEnabled()
        && meshRenderer->blocksMovement())
    {
        AABB bounds = meshRenderer->getBounds();
        // Only add if bounds are non-zero (has collision)
        if (bounds.getSize() != glm::vec3(0.0f))
        {
            colliders.push_back(bounds.transformed(entity.getWorldMatrix()));
            if (tags)
            {
                tags->push_back({entity.getId(), meshRenderer->surfaceMaterial()});
            }
        }
    }

    for (const auto& child : entity.getChildren())
    {
        collectCollidersRecursive(*child, colliders, tags, leftOutEntityId);
    }
}

} // namespace Vestige
