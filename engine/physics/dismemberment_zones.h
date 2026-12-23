// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberment_zones.h
/// @brief Dismemberment zone definitions and damage tracking.
#pragma once

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Vestige
{

class Skeleton;

/// @brief Defines a severable body region mapped to a skeleton bone.
struct DismembermentZone
{
    int boneIndex = -1;                ///< Skeleton bone this zone maps to
    glm::vec3 cutPlaneNormal{0.0f};    ///< Cut plane normal in joint space: along the bone, pointing into the severed limb
    float cutPlaneOffset = 0.0f;       ///< Distance of the cut from the joint along cutPlaneNormal
    float health = 100.0f;            ///< Current hit points
    float maxHealth = 100.0f;         ///< Starting health; severed at 0
    float damageVisualScale = 0.0f;   ///< 0 = pristine, 1 = fully damaged
    int capMeshIndex = -1;            ///< Index into pre-modeled wound cap meshes
    int stumpMeshIndex = -1;          ///< Index into body-side stump meshes
    std::vector<int> childZones;      ///< Severing parent auto-severs children
    bool severed = false;             ///< Whether this zone has been severed
    std::string zoneName;             ///< Human-readable name (e.g., "LeftArm")
};

/// @brief Manages a set of dismemberment zones for a skinned character.
///
/// Tracks damage per zone, cascades severance to child zones,
/// and provides factory methods for standard humanoid configurations.
class DismembermentZones
{
public:
    DismembermentZones() = default;

    /// @brief Adds a dismemberment zone.
    /// @return Index of the added zone.
    int addZone(const DismembermentZone& zone);

    /// @brief Applies damage to a zone.
    /// @param zoneIndex Zone to damage.
    /// @param damage Damage amount to apply (NaN or negative damage is ignored; +infinity severs).
    /// @return True if the zone was severed by this damage.
    bool applyDamage(int zoneIndex, float damage);

    /// @brief Returns true if the zone has been severed.
    bool isZoneSevered(int zoneIndex) const;

    /// @brief Finds the zone mapped to a specific bone.
    /// @return Zone index, or -1 if no zone for this bone.
    int findZoneForBone(int boneIndex) const;

    /// @brief Gets the number of zones.
    int getZoneCount() const { return static_cast<int>(m_zones.size()); }

    /// @brief Access a zone by index.
    const DismembermentZone& getZone(int index) const;
    DismembermentZone& getZone(int index);

    /// @brief Gets all zones.
    const std::vector<DismembermentZone>& getZones() const { return m_zones; }

    /// @brief Resets all zones to full health and unsevered state.
    void reset();

    /// @brief Creates default humanoid dismemberment zones: both arms and legs
    ///        at each of their joints, and the head. Each cut runs square
    ///        across the bone, a little way along it, whichever way the rig's
    ///        joints are turned.
    /// @param skeleton The skeleton to create zones for.
    /// @param jointTransforms Global transform per joint in the bind pose.
    /// @return No zones for a skeleton findHumanoidRig() does not recognise.
    static DismembermentZones createHumanoid(const Skeleton& skeleton,
                                             const std::vector<glm::mat4>& jointTransforms);

    /// @brief A cut square across a joint's bone, a little way along it. The
    ///        bone runs to @a boneEnd, given in the space of @a jointTransform.
    static DismembermentZone cutAcrossBone(int boneIndex, const glm::mat4& jointTransform,
                                           const glm::vec3& boneEnd);

    /// @brief The same for any joint of any skeleton: its bone runs to its
    ///        furthest child, or on from its parent's when it has none.
    static DismembermentZone cutAtJoint(const Skeleton& skeleton,
                                        const std::vector<glm::mat4>& jointTransforms, int joint);

private:
    /// @brief Recursively severs child zones.
    void severChildren(int zoneIndex);

    std::vector<DismembermentZone> m_zones;
    DismembermentZone m_dummyZone;  ///< Per-instance dummy for out-of-bounds access
};

} // namespace Vestige
