// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberable_component.h
/// @brief Component that lets an animated character lose its limbs.
#pragma once

#include "physics/dismemberment_zones.h"
#include "physics/severed_limb.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Vestige
{

class Entity;
class JobSystem;
class Material;
class SkeletonAnimator;

/// @brief An order to cut a limb off, and the push the limb gets.
struct SeverOrder
{
    int joint = -1;
    glm::vec3 impulse{0.0f};
    /// How fast the striker came in (m/s), or 0: the limb leaves no faster.
    float strikerSpeed = 0.0f;
};

/// @brief Lets an animated character lose its arms, legs and head.
///
/// Add it to the entity that has the SkeletonAnimator, the root of an animated
/// model. DismembermentSystem drives it, only while the scene plays: hits wear
/// down the limb they land on until it comes off. A humanoid's limbs are found
/// from its skeleton; on any other, only DismembermentSystem::severLimb cuts,
/// by joint.
///
/// A mesh that is cut loses its blend shapes.
class DismemberableComponent : public Component
{
public:
    DismemberableComponent();
    ~DismemberableComponent() override;

    /// @brief Copies the settings, and what is already damaged or cut off.
    std::unique_ptr<Component> clone() const override;

    static constexpr float MIN_TOUGHNESS = 0.01f;
    static constexpr float MAX_TOUGHNESS = 1.0e4f;
    static constexpr float MAX_IMPULSE = 1.0e6f;
    static constexpr float MIN_LIFETIME = 0.1f;
    static constexpr float MAX_LIFETIME = 600.0f;

    /// @brief How much more than usual the limbs take. At 1 they come off after
    ///        hits that add up to 40 N*s (a hand) to 120 N*s (the head).
    float toughness = 1.0f;

    /// @brief The weakest hit that does any harm (N*s: mass times speed).
    float minimumImpulse = 15.0f;

    /// @brief Seconds before a severed limb is removed.
    float limbLifetime = 20.0f;

    /// @brief Material of the cut faces; null uses the mesh's own.
    std::shared_ptr<Material> insideMaterial;

    /// @brief The limbs and their damage; empty before play and for a skeleton
    ///        that is not a humanoid's.
    const DismembermentZones& getZones() const { return m_zones; }

    /// @brief True once this joint, or one it hangs from, has been cut off.
    bool isSevered(int joint) const;

    /// @brief Why nothing can be cut off, in words for the Inspector, or null.
    ///        Only what can be seen without reading the meshes.
    const char* problem() const;

    /// @brief Takes a hit.
    /// @return The limb it cuts off; no joint when it cuts none.
    SeverOrder takeHit(const glm::vec3& worldPoint, const glm::vec3& impulse, float strikerSpeed);

    /// @brief Orders a limb off. It comes off within a few frames.
    /// @return False, with nothing ordered, for a joint that is not there, is
    ///         cut off already, or is the root, which holds the rest.
    bool sever(const SeverOrder& order);

    /// @brief A cut that has just been made.
    struct Finished
    {
        SeverOrder order;
        SeveredLimb limb;
        std::vector<std::uint32_t> meshEntities;  ///< The entity of each limb.meshes entry.
    };

    /// @brief One frame of play: finds the limbs, keeps a copy of the meshes in
    ///        main memory, and starts the next cut. Call on the GL thread.
    /// @param gpuUsed A mesh is read back from the GPU only while this is false,
    ///        and sets it: the caller shares it out, one mesh a frame.
    /// @return The cut that finished, if one has.
    std::optional<Finished> step(JobSystem& jobs, bool& gpuUsed);

    /// @brief Gives the next cut a mesh's geometry, so that it need not be read
    ///        back from the GPU.
    void noteMesh(const Entity& entity, std::shared_ptr<const MeshGeometry> geometry);

    /// @brief Where a joint is now: a rotation and a position, without scale.
    ///        Nothing without a skeleton or a mesh.
    std::optional<glm::mat4> jointPlace(int joint) const;

    /// @brief How many of these components exist, in any scene.
    static int liveCount() { return s_liveCount.load(std::memory_order_relaxed); }

private:
    /// A mesh the skeleton moves, and its copy in main memory.
    struct SkinnedMesh
    {
        std::uint32_t entityId = 0;
        std::uint64_t contentId = 0;
        std::shared_ptr<const MeshGeometry> geometry;
    };

    /// A cut on a worker. The worker shares it, so this component may go
    /// away first.
    struct Cut
    {
        std::atomic<bool> done{false};
        LimbCut source;
        Finished result;
    };

    bool prepare();
    bool readMeshes(const Entity& entity, bool& gpuUsed);
    void addMeshes(const Entity& entity, const glm::mat4& toLimb, Cut& cut) const;
    void startCut(JobSystem& jobs);
    int zoneAt(const glm::vec3& worldPoint) const;

    DismembermentZones m_zones;
    std::vector<glm::mat4> m_bindPose;  ///< In mesh space.
    const void* m_preparedFor = nullptr;  ///< The skeleton the two above are of.
    std::vector<int> m_severedJoints;
    std::vector<SkinnedMesh> m_meshes;
    std::vector<SeverOrder> m_orders;
    std::shared_ptr<Cut> m_cut;  ///< Null when none is running.

    static std::atomic<int> s_liveCount;
};

} // namespace Vestige
