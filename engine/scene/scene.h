// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene.h
/// @brief A complete 3D scene containing entities, lights, and a camera.
#pragma once

#include "physics/surface_material.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/light_component.h"
#include "scene/camera_component.h"
#include "scene/particle_emitter.h"
#include "scene/water_surface.h"
#include "animation/skeleton_animator.h"
#include "renderer/camera.h"
#include "renderer/light.h"

#include <glad/gl.h>

#include <functional>
#include <memory>
#include <string>

#include <unordered_map>
#include <utility>
#include <vector>

namespace Vestige
{

// Forward declarations for cloth rendering
class DynamicMesh;
class ClothComponent;
class EventBus;

/// @brief Collected render data from a scene — used by the renderer.
struct SceneRenderData
{
    struct RenderItem
    {
        const Mesh* mesh;
        const Material* material;
        glm::mat4 worldMatrix;
        AABB worldBounds;
        uint32_t entityId = 0;
        bool castsShadow = true;
        bool isLocked = false;
        const std::vector<glm::mat4>* boneMatrices = nullptr;  ///< Skeletal animation (nullptr for static)
        const std::vector<float>* morphWeights = nullptr;      ///< Morph target weights (nullptr if no morphs)
        const std::vector<glm::mat4>* prevBoneMatrices = nullptr; ///< Previous-frame bone palette for animated motion vectors (Slice R2)
        const std::vector<float>* prevMorphWeights = nullptr;     ///< Previous-frame morph weights (Slice R2)
        GLuint morphSSBO = 0;                                  ///< Morph target delta SSBO (0 if no morphs)
        int morphTargetCount = 0;                              ///< Number of active morph targets
        int morphVertexCount = 0;                              ///< Vertex count for SSBO indexing

        // Per-object previous-frame world matrix, used by the motion-vector pass so TAA can reproject
        // dynamic / animated objects correctly. The renderer owns a
        // cache keyed by entityId; this field is populated during the
        // motion vector pass (left as identity at construction — the
        // initialised-to-worldMatrix fallback lives in the renderer so
        // non-motion-path consumers don't pay the copy cost).
        glm::mat4 prevWorldMatrix = glm::mat4(1.0f);

        bool notInReflections = false;  ///< Left out of water reflections and light probes.
    };

    std::vector<RenderItem> renderItems;
    std::vector<RenderItem> transparentItems;
    DirectionalLight directionalLight;
    bool hasDirectionalLight = false;
    std::vector<PointLight> pointLights;
    std::vector<SpotLight> spotLights;

    /// @brief Particle emitters with their world matrices.
    std::vector<std::pair<const ParticleEmitterComponent*, glm::mat4>> particleEmitters;

    /// @brief Water surfaces with their world matrices.
    std::vector<std::pair<const WaterSurfaceComponent*, glm::mat4>> waterSurfaces;

    /// @brief Cloth items for dynamic mesh rendering.
    struct ClothRenderItem
    {
        const DynamicMesh* mesh;
        const Material* material;
        glm::mat4 worldMatrix;
        AABB worldBounds;
        uint32_t entityId = 0;
    };
    std::vector<ClothRenderItem> clothItems;

    /// @brief Empties the bundle for the next frame, keeping allocated memory.
    ///        A new collection above must be cleared here too, or it grows
    ///        every frame.
    void clear()
    {
        renderItems.clear();
        transparentItems.clear();
        hasDirectionalLight = false;
        pointLights.clear();
        spotLights.clear();
        particleEmitters.clear();
        waterSurfaces.clear();
        clothItems.clear();
    }
};

/// @brief A complete scene — owns a hierarchy of entities.
class Scene
{
public:
    /// @brief Creates a scene with the given name.
    explicit Scene(const std::string& name = "Untitled Scene");
    ~Scene();

    /// @brief Creates a new entity and adds it to the scene root.
    /// @param name Entity name.
    /// @return Pointer to the new entity (owned by the scene).
    Entity* createEntity(const std::string& name = "Entity");

    /// @brief Updates all entities in the scene.
    /// @param deltaTime Time elapsed since last frame.
    /// @param isEditing The editor is in Edit mode: see Component::updateInEditor().
    void update(float deltaTime, bool isEditing = false);

    /// @brief Collects all renderable data for the renderer.
    /// @return Render data containing meshes, materials, transforms, and lights.
    /// @param photosensitiveEnabled Forwarded to particle emitters that
    ///        produce flickering coupled lights so safe mode can clamp
    ///        the flicker frequency. Defaults to `false` (no clamp).
    /// @param limits Photosensitive caps when `photosensitiveEnabled`.
    SceneRenderData collectRenderData(
        bool photosensitiveEnabled = false,
        const PhotosensitiveLimits& limits = {}) const;

    /// @brief Fills existing render data (clears and reuses allocated memory).
    /// @param data Output render data — vectors are cleared but capacity is preserved.
    void collectRenderData(
        SceneRenderData& data,
        bool photosensitiveEnabled = false,
        const PhotosensitiveLimits& limits = {}) const;

    /// @brief Collects all world-space AABBs for collision detection. A
    ///        character lying limp has none: its box stands upright.
    /// @return List of world-space bounding boxes.
    std::vector<AABB> collectColliders() const;

    /// @brief Fills existing collider list (clears and reuses allocated memory).
    /// @param colliders Output vector — cleared but capacity is preserved.
    /// @param leftOutEntityId Entity to leave out, with its children. 0, which
    ///        is no entity's id, leaves out nothing.
    void collectColliders(std::vector<AABB>& colliders, uint32_t leftOutEntityId = 0) const;

    /// @brief The boxes collectColliders() gathers for @p entity and its children.
    /// @param colliders Output vector — cleared but capacity is preserved.
    void collectEntityColliders(const Entity& entity, std::vector<AABB>& colliders) const;

    /// @brief The boxes the physics world needs. An entity whose RigidBody is
    ///        enabled and has its physics body is left out: that body is its
    ///        collider, and a box would close the opening of an arch. If the
    ///        body moves, its children are left out too: a static box would
    ///        stand inside that body and push it out. One whose body could not
    ///        be made (a shape too small) keeps its box, or nothing would stop
    ///        at it. A character whose
    ///        limbs have ragdoll bodies, or that motion matching walks about,
    ///        is left out in the same way.
    ///        @p tags gets each collider's entity and surface material, index
    ///        for index. Both lists are cleared first.
    void collectColliders(std::vector<AABB>& colliders, std::vector<BodyTag>& tags) const;

    /// @brief Finds an entity by name (searches entire hierarchy).
    Entity* findEntity(const std::string& name);

    /// @brief Finds an entity by unique ID (searches entire hierarchy).
    /// @return Pointer to the entity, or nullptr if not found.
    Entity* findEntityById(uint32_t id);

    /// @brief Gets the root entity.
    Entity* getRoot();

    /// @brief Gets the scene name.
    const std::string& getName() const;

    /// @brief Sets the scene name.
    void setName(const std::string& name);

    /// @brief On-disk path this scene was last loaded from (set by
    ///        `SceneSerializer::loadScene`). Empty for scenes built in memory.
    ///        `ReverbSystem` derives the `<stem>_acoustics/` sidecar directory
    ///        from it to load baked acoustic-probe IRs (AX3 B4).
    const std::string& getSourcePath() const { return m_sourcePath; }

    /// @brief Records the path a scene was loaded from. @see getSourcePath.
    void setSourcePath(const std::string& path) { m_sourcePath = path; }

    /// @brief Sets the active camera component for rendering.
    /// @param camera Pointer to a CameraComponent in this scene (nullptr to clear).
    void setActiveCamera(CameraComponent* camera);

    /// @brief Gets the active camera component (nullptr if none set, or if its
    ///        entity or component has been removed).
    CameraComponent* getActiveCamera() const;

    /// @brief Empties the scene on construction and announces the new
    ///        contents on destruction. The only way to empty a scene
    ///        (3D_E-0730).
    ///
    /// The outermost replacement on a scene publishes `SceneUnloadedEvent`
    /// before it clears, while the old entities still exist, and
    /// `SceneLoadedEvent` when it is destroyed, once the caller has filled the
    /// scene. Hold it until the scene is filled. A replacement opened while
    /// another is open on the same scene clears again and publishes nothing.
    /// Neither publishes unless the scene has an event bus attached.
    class Replacement
    {
    public:
        /// NewContents: another scene's contents (Open, New, a template).
        /// Restore: the same scene's own contents put back on leaving Play
        /// (3D_E-1367), announced with `SceneUnloadedEvent::restoring`. Only
        /// the outermost replacement announces, so a nested one's kind is unused.
        enum class Kind
        {
            NewContents,
            Restore
        };

        explicit Replacement(Scene& scene, Kind kind = Kind::NewContents);
        ~Replacement();
        Replacement(const Replacement&) = delete;
        Replacement& operator=(const Replacement&) = delete;

    private:
        Scene& m_scene;
    };

    /// @brief Sets the bus scene-change events are published on.
    ///        SceneManager sets it for the active scene; null for any other.
    void attachEventBus(EventBus* bus) { m_eventBus = bus; }

    /// @brief Removes an entity by ID (and all its descendants). An
    ///        EntityDestroyedEvent for each goes out first.
    /// @return True if the entity was found and is removed: at once, or when
    ///         the running update ends. False for an unknown id or the root.
    bool removeEntity(uint32_t id);

    /// @brief Duplicates an entity and all its descendants.
    /// The clone is placed as a sibling (same parent) with new IDs.
    /// @param entityId ID of the entity to duplicate.
    /// @return Pointer to the clone, or nullptr if the entity was not found.
    Entity* duplicateEntity(uint32_t entityId);

    /// @brief Moves an entity to a new parent.
    /// @param entityId Entity to move.
    /// @param newParentId New parent (0 = scene root).
    /// @return True if reparenting succeeded.
    bool reparentEntity(uint32_t entityId, uint32_t newParentId);

    /// @brief Calls a function for every entity in the scene (depth-first traversal).
    /// @param fn Callback invoked with each entity reference.
    void forEachEntity(const std::function<void(Entity&)>& fn);

    /// @brief Calls a function for every entity in the scene (const version).
    void forEachEntity(const std::function<void(const Entity&)>& fn) const;

    /// @brief Rebuilds the entity ID lookup index from the current hierarchy.
    /// Call after bulk operations (e.g., deserialization) that bypass Scene methods.
    void rebuildEntityIndex();

    /// @brief Registers an entity (and all descendants) in the lookup index.
    void registerEntityRecursive(Entity* entity);

    /// @brief Unregisters an entity (and all descendants) from the lookup
    ///        index, as the first step of taking it out of the scene. Their
    ///        components are told (Component::onLeaveScene).
    void unregisterEntityRecursive(Entity* entity);

    /// @brief Tells every component that this scene stops being the active
    ///        one, so that nothing of it stays in the shared physics world.
    void leaveActive();

    // ------------------------------------------------------------------
    // Phase 10.9 Slice 3 S2 — mid-update mutation contract.
    //
    // An `OnUpdate` script node that calls `SpawnEntity` or
    // `DestroyEntity` runs inside the per-frame walk. Without the
    // machinery below, `createEntity` / `removeEntity` mutate the
    // walked hierarchy under the iterator's feet (iterator
    // invalidation on `std::vector::erase`, rehash on
    // `std::unordered_map::insert`). The contract:
    //
    //   * `beginUpdate()` / `endUpdate()` maintain a nesting counter.
    //     `forEachEntity` and `Scene::update` auto-wrap their
    //     traversals in `ScopedUpdate`, so the typical script-graph
    //     call path is already covered.
    //   * While `isUpdating()` is true, `createEntity` / `removeEntity`
    //     / `duplicateEntity` do not touch the tree — they enqueue a
    //     pending mutation and return the still-live pointer. Lookups
    //     via `findEntityById` continue to resolve so a spawn-then-
    //     wire-output sequence works within one frame.
    //   * When the outermost `ScopedUpdate` releases (depth → 0), the
    //     queued mutations apply in order: pending adds first, then
    //     pending removals. Duplicate remove-ids are coalesced so two
    //     handlers destroying the same target don't double-destroy.
    //
    // The contract preserves direct / editor-time mutation (called
    // outside any update pass): those go down the immediate path
    // exactly as before.
    // ------------------------------------------------------------------

    /// @brief Increments the update-depth counter.
    ///
    /// While depth > 0, `createEntity` / `removeEntity` /
    /// `duplicateEntity` queue their work. Callers who spin their own
    /// custom iteration over the entity hierarchy should wrap it in
    /// `ScopedUpdate` so script-triggered mutations during that walk
    /// don't invalidate their iterators.
    void beginUpdate();

    /// @brief Decrements the update-depth counter. When the counter
    ///        returns to 0, drains any mutations queued during the
    ///        window.
    void endUpdate();

    /// @brief Returns true iff an update / traversal is currently
    ///        active and mutations are being queued.
    bool isUpdating() const { return m_updateDepth > 0; }

    /// @brief RAII helper around `beginUpdate` / `endUpdate`.
    ///
    /// The `Scene::update` and `forEachEntity` paths wrap their
    /// traversal in a `ScopedUpdate` so any nested `createEntity` /
    /// `removeEntity` call is automatically deferred. Callers who
    /// walk the tree with their own iteration should do the same.
    class ScopedUpdate
    {
    public:
        explicit ScopedUpdate(Scene& scene) : m_scene(scene) { m_scene.beginUpdate(); }
        ~ScopedUpdate() { m_scene.endUpdate(); }
        ScopedUpdate(const ScopedUpdate&) = delete;
        ScopedUpdate& operator=(const ScopedUpdate&) = delete;

    private:
        Scene& m_scene;
    };

private:
    /// @brief Removes all entities from the scene (keeps the root node).
    ///        Private: call sites open a `Replacement` instead.
    void clearEntities();

    /// @brief Applies every queued add / remove in FIFO order. Called
    ///        from `endUpdate` when the depth counter hits zero.
    void drainPendingMutations();

    /// @brief Announces the entity's end and takes it out of the tree at once.
    /// @return False for an unknown id, the root, or an entity with no parent.
    bool removeEntityNow(uint32_t id);

    /// @brief Publishes EntityDestroyedEvent for the entity, then its descendants.
    void announceDestroyed(const Entity& entity);
    void collectRenderDataRecursive(
        const Entity& entity,
        SceneRenderData& data,
        const SkeletonAnimator* ancestorAnimator,
        bool photosensitiveEnabled,
        const PhotosensitiveLimits& limits) const;
    void collectCollidersRecursive(const Entity& entity, std::vector<AABB>& colliders,
                                   std::vector<BodyTag>* tags, uint32_t leftOutEntityId = 0) const;

    std::string m_name;
    std::string m_sourcePath;  ///< Path last loaded from; empty if in-memory (AX3 B4).
    std::unique_ptr<Entity> m_root;
    std::unordered_map<uint32_t, Entity*> m_entityIndex;
    uint32_t m_activeCameraEntityId = 0;  ///< Owner of the active camera; 0 = none (3D_E-0852).

    /// @brief Bus for scene-change events; null unless this is the active scene.
    EventBus* m_eventBus = nullptr;

    /// @brief Open `Replacement`s on this scene; only the outermost publishes.
    int m_replacementDepth = 0;

    /// @brief Nesting counter. Greater than zero means mutations are queued.
    int m_updateDepth = 0;

    /// @brief Queued entity additions (owner + target parent). Drained on depth → 0.
    std::vector<std::pair<std::unique_ptr<Entity>, Entity*>> m_pendingAdds;

    /// @brief Queued entity removals by id. Drained on depth → 0; duplicates coalesce.
    std::vector<uint32_t> m_pendingRemovals;
};

} // namespace Vestige
