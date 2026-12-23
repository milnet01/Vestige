// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberment_zones.cpp
/// @brief Dismemberment zone management implementation.

#include "physics/dismemberment_zones.h"
#include "animation/humanoid_rig.h"
#include "animation/skeleton.h"
#include "core/logger.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Vestige
{

int DismembermentZones::addZone(const DismembermentZone& zone)
{
    int index = static_cast<int>(m_zones.size());
    m_zones.push_back(zone);
    return index;
}

bool DismembermentZones::applyDamage(int zoneIndex, float damage)
{
    if (zoneIndex < 0 || static_cast<size_t>(zoneIndex) >= m_zones.size())
        return false;

    // NaN would leave health NaN (never <= 0, so never severed) and negative
    // damage (-inf too) would heal past maxHealth: ignore both. +inf kills.
    if (std::isnan(damage) || damage < 0.0f)
        return false;

    auto& zone = m_zones[static_cast<size_t>(zoneIndex)];
    if (zone.severed)
        return false;

    zone.health -= damage;
    // A zone with no health budget has nothing to divide by: show it as fully damaged.
    zone.damageVisualScale = (zone.maxHealth > 0.0f)
        ? 1.0f - std::clamp(zone.health / zone.maxHealth, 0.0f, 1.0f)
        : 1.0f;

    if (zone.health <= 0.0f)
    {
        zone.severed = true;
        zone.health = 0.0f;
        zone.damageVisualScale = 1.0f;

        // Cascade to children
        severChildren(zoneIndex);

        Logger::info("Zone '" + zone.zoneName + "' severed (bone " + std::to_string(zone.boneIndex) + ")");
        return true;
    }

    return false;
}

bool DismembermentZones::isZoneSevered(int zoneIndex) const
{
    if (zoneIndex < 0 || static_cast<size_t>(zoneIndex) >= m_zones.size())
        return false;
    return m_zones[static_cast<size_t>(zoneIndex)].severed;
}

int DismembermentZones::findZoneForBone(int boneIndex) const
{
    for (size_t i = 0; i < m_zones.size(); ++i)
    {
        if (m_zones[i].boneIndex == boneIndex)
            return static_cast<int>(i);
    }
    return -1;
}

const DismembermentZone& DismembermentZones::getZone(int index) const
{
    static const DismembermentZone s_invalidZone{};
    if (index < 0 || static_cast<size_t>(index) >= m_zones.size())
        return s_invalidZone;
    return m_zones[static_cast<size_t>(index)];
}

DismembermentZone& DismembermentZones::getZone(int index)
{
    // Return a per-instance dummy zone instead of a shared mutable static,
    // so callers that accidentally modify the return value don't corrupt
    // future "invalid zone" queries across different instances.
    m_dummyZone = DismembermentZone{};
    if (index < 0 || static_cast<size_t>(index) >= m_zones.size())
        return m_dummyZone;
    return m_zones[static_cast<size_t>(index)];
}

void DismembermentZones::reset()
{
    for (auto& zone : m_zones)
    {
        zone.health = zone.maxHealth;
        zone.damageVisualScale = 0.0f;
        zone.severed = false;
    }
}

DismembermentZone DismembermentZones::cutAcrossBone(int boneIndex, const glm::mat4& jointTransform,
                                                    const glm::vec3& boneEnd)
{
    // Clear of the joint, where the skin folds and the parent's bone ends.
    constexpr float kCutAlongBone = 0.1f;
    DismembermentZone zone;
    zone.boneIndex = boneIndex;
    // In the joint's own units, so an offset in the same units needs no scale.
    const glm::vec3 bone = glm::vec3(glm::inverse(jointTransform) * glm::vec4(boneEnd, 1.0f));
    const float length = glm::length(bone);
    zone.cutPlaneNormal = length > 0.0f ? bone / length : glm::vec3(0.0f, 1.0f, 0.0f);
    zone.cutPlaneOffset = length * kCutAlongBone;
    return zone;
}

DismembermentZone DismembermentZones::cutAtJoint(const Skeleton& skeleton,
                                                 const std::vector<glm::mat4>& jointTransforms,
                                                 int joint)
{
    const auto at = [&jointTransforms](int index)
    {
        return glm::vec3(jointTransforms[static_cast<size_t>(index)][3]);
    };
    const int parent = skeleton.m_joints[static_cast<size_t>(joint)].parentIndex;
    // A last joint's bone carries on from its parent's.
    glm::vec3 along = parent >= 0 ? at(joint) - at(parent) : glm::vec3(0.0f);
    float longest = 0.0f;
    for (int child = 0; child < skeleton.getJointCount(); ++child)
    {
        const glm::vec3 toChild = at(child) - at(joint);
        if (skeleton.m_joints[static_cast<size_t>(child)].parentIndex == joint
            && glm::length(toChild) > longest)
        {
            along = toChild;
            longest = glm::length(toChild);
        }
    }
    return cutAcrossBone(joint, jointTransforms[static_cast<size_t>(joint)], at(joint) + along);
}

DismembermentZones DismembermentZones::createHumanoid(const Skeleton& skeleton,
                                                      const std::vector<glm::mat4>& jointTransforms)
{
    DismembermentZones zones;
    HumanoidRig rig;
    if (!findHumanoidRig(skeleton, jointTransforms, rig))
    {
        return zones;
    }

    // Each limb from the body outwards, so a zone's children follow it.
    struct Severable
    {
        HumanoidPart part;
        const char* name;
        float health;
        int jointsInLimb;  // from this one outwards
    };
    constexpr Severable kSeverable[] = {
        {HumanoidPart::LEFT_UPPER_ARM, "LeftUpperArm", 80.0f, 3},
        {HumanoidPart::LEFT_LOWER_ARM, "LeftLowerArm", 60.0f, 2},
        {HumanoidPart::LEFT_HAND, "LeftHand", 40.0f, 1},
        {HumanoidPart::RIGHT_UPPER_ARM, "RightUpperArm", 80.0f, 3},
        {HumanoidPart::RIGHT_LOWER_ARM, "RightLowerArm", 60.0f, 2},
        {HumanoidPart::RIGHT_HAND, "RightHand", 40.0f, 1},
        {HumanoidPart::LEFT_UPPER_LEG, "LeftUpperLeg", 100.0f, 3},
        {HumanoidPart::LEFT_LOWER_LEG, "LeftLowerLeg", 80.0f, 2},
        {HumanoidPart::LEFT_FOOT, "LeftFoot", 50.0f, 1},
        {HumanoidPart::RIGHT_UPPER_LEG, "RightUpperLeg", 100.0f, 3},
        {HumanoidPart::RIGHT_LOWER_LEG, "RightLowerLeg", 80.0f, 2},
        {HumanoidPart::RIGHT_FOOT, "RightFoot", 50.0f, 1},
        {HumanoidPart::HEAD, "Head", 120.0f, 1},
    };
    for (const Severable& severable : kSeverable)
    {
        const int joint = rig.joint(severable.part);
        if (joint < 0)
        {
            continue;
        }
        glm::vec3 end = rig.boneEnd(severable.part);
        if (severable.part == HumanoidPart::LEFT_FOOT || severable.part == HumanoidPart::RIGHT_FOOT)
        {
            // A foot runs forward, but comes off across the shin.
            const auto shin = static_cast<std::size_t>(severable.part) - 1;
            const glm::vec3 ankle = rig.boneEnds[shin];
            const glm::vec3 knee(jointTransforms[static_cast<size_t>(rig.joints[shin])][3]);
            end = ankle + glm::normalize(ankle - knee) * glm::distance(end, ankle);
        }
        DismembermentZone zone =
            cutAcrossBone(joint, jointTransforms[static_cast<size_t>(joint)], end);
        zone.zoneName = severable.name;
        zone.health = severable.health;
        zone.maxHealth = severable.health;
        const int index = zones.addZone(zone);
        for (int below = 1; below < severable.jointsInLimb; ++below)
        {
            const auto child = static_cast<std::size_t>(severable.part)
                + static_cast<std::size_t>(below);
            if (rig.joints[child] >= 0)
            {
                zones.m_zones.back().childZones.push_back(index + below);
            }
        }
    }
    return zones;
}

void DismembermentZones::severChildren(int zoneIndex)
{
    const auto& zone = m_zones[static_cast<size_t>(zoneIndex)];
    for (int childIdx : zone.childZones)
    {
        if (childIdx >= 0 && static_cast<size_t>(childIdx) < m_zones.size())
        {
            auto& child = m_zones[static_cast<size_t>(childIdx)];
            if (!child.severed)
            {
                child.severed = true;
                child.health = 0.0f;
                child.damageVisualScale = 1.0f;
                severChildren(childIdx);
            }
        }
    }
}

} // namespace Vestige
