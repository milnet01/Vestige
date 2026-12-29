// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dismemberable_component.cpp
/// @brief DismemberableComponent implementation.
#include "physics/dismemberable_component.h"

#include "animation/humanoid_rig.h"
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "core/job_system.h"
#include "core/logger.h"
#include "scene/entity.h"
#include "scene/joint_space.h"
#include "scene/mesh_renderer.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <exception>
#include <limits>
#include <utility>

namespace Vestige
{

std::atomic<int> DismemberableComponent::s_liveCount{0};

namespace
{

/// The mesh an entity draws, or null.
const std::shared_ptr<Mesh>* drawnMesh(const Entity& entity)
{
    const auto* renderer = entity.getComponent<MeshRenderer>();
    return renderer && renderer->isEnabled() && renderer->getMesh() ? &renderer->getMesh()
                                                                    : nullptr;
}

const Entity* firstMeshEntity(const Entity& root)
{
    if (drawnMesh(root))
    {
        return &root;
    }
    for (const auto& child : root.getChildren())
    {
        if (const Entity* found = firstMeshEntity(*child))
        {
            return found;
        }
    }
    return nullptr;
}

float distanceToSegment(const glm::vec3& point, const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 along = b - a;
    const float lengthSquared = glm::dot(along, along);
    const float t = lengthSquared > 0.0f
        ? glm::clamp(glm::dot(point - a, along) / lengthSquared, 0.0f, 1.0f) : 0.0f;
    return glm::distance(point, a + along * t);
}

} // namespace

DismemberableComponent::DismemberableComponent()
{
    s_liveCount.fetch_add(1, std::memory_order_relaxed);
}

DismemberableComponent::~DismemberableComponent()
{
    s_liveCount.fetch_sub(1, std::memory_order_relaxed);
}

std::unique_ptr<Component> DismemberableComponent::clone() const
{
    auto copy = std::make_unique<DismemberableComponent>();
    copy->toughness = toughness;
    copy->minimumImpulse = minimumImpulse;
    copy->limbLifetime = limbLifetime;
    copy->insideMaterial = insideMaterial;
    // The copy's meshes are the cut ones.
    copy->m_zones = m_zones;
    copy->m_bindPose = m_bindPose;
    copy->m_preparedFor = m_preparedFor;
    copy->m_severedJoints = m_severedJoints;
    // A cut still to come is not in the meshes yet: the copy makes its own.
    if (m_cut)
    {
        copy->m_orders.push_back(m_cut->result.order);
    }
    copy->m_orders.insert(copy->m_orders.end(), m_orders.begin(), m_orders.end());
    copy->setEnabled(isEnabled());
    return copy;
}

bool DismemberableComponent::isSevered(int joint) const
{
    const Entity* owner = getOwner();
    const auto* animator = owner ? owner->getComponent<SkeletonAnimator>() : nullptr;
    if (!animator || !animator->getSkeleton())
    {
        return false;
    }
    return std::any_of(m_severedJoints.begin(), m_severedJoints.end(), [&](int severed)
    {
        return isJointInBranch(*animator->getSkeleton(), joint, severed);
    });
}

const char* DismemberableComponent::problem() const
{
    const Entity* owner = getOwner();
    const auto* animator = owner ? owner->getComponent<SkeletonAnimator>() : nullptr;
    if (!animator || !animator->getSkeleton()
        || animator->getSkeleton()->getJointCount() == 0)
    {
        return "Loses no limbs: there is no skeleton here. Add Dismemberable to the top object of "
               "an animated character.";
    }
    if (!firstMeshEntity(*owner))
    {
        return "Loses no limbs: the character has no mesh.";
    }
    return nullptr;
}

bool DismemberableComponent::prepare()
{
    const auto* animator = getOwner() ? getOwner()->getComponent<SkeletonAnimator>() : nullptr;
    const Skeleton* skeleton = animator ? animator->getSkeleton().get() : nullptr;
    if (!skeleton || !animator->hasBones())
    {
        return false;
    }
    if (skeleton != m_preparedFor)
    {
        bindPoseInMeshSpace(*skeleton, m_bindPose);
        m_zones = DismembermentZones::createHumanoid(*skeleton, m_bindPose);
        m_preparedFor = skeleton;
    }
    return true;
}

std::optional<glm::mat4> DismemberableComponent::jointPlace(int joint) const
{
    const Entity* owner = getOwner();
    const auto* animator = owner ? owner->getComponent<SkeletonAnimator>() : nullptr;
    // Nothing is left of a character that draws no mesh.
    const Entity* mesh = owner && firstMeshEntity(*owner) ? findPosedMesh(*owner) : nullptr;
    if (!animator || !mesh || joint < 0
        || static_cast<std::size_t>(joint) >= animator->getJointGlobalTransforms().size())
    {
        return std::nullopt;
    }
    const glm::mat4 world = mesh->getWorldMatrix()
        * animator->getJointGlobalTransforms()[static_cast<std::size_t>(joint)];
    return glm::translate(glm::mat4(1.0f), glm::vec3(world[3]))
        * glm::mat4_cast(jointRotation(world));
}

int DismemberableComponent::zoneAt(const glm::vec3& worldPoint) const
{
    const Entity* mesh = firstMeshEntity(*getOwner()) ? findPosedMesh(*getOwner()) : nullptr;
    const auto* animator = getOwner()->getComponent<SkeletonAnimator>();
    if (!mesh || !animator || !animator->getSkeleton())
    {
        return -1;
    }
    const Skeleton& skeleton = *animator->getSkeleton();
    const std::vector<glm::mat4>& joints = animator->getJointGlobalTransforms();
    const int count = std::min(skeleton.getJointCount(), static_cast<int>(joints.size()));
    const auto parentOf = [&skeleton](int joint)
    {
        return skeleton.m_joints[static_cast<std::size_t>(joint)].parentIndex;
    };
    // Compare in the world: the character may be scaled.
    const glm::mat4 meshWorld = mesh->getWorldMatrix();
    const auto at = [&](int joint)
    {
        return glm::vec3(meshWorld * joints[static_cast<std::size_t>(joint)][3]);
    };

    // The nearest bone still there. Each runs from a joint to one below it, so
    // the stump of an upper arm still runs to where the elbow was; a last
    // joint's carries on half as far again.
    int struck = -1;
    float nearest = std::numeric_limits<float>::max();
    for (int joint = 0; joint < count; ++joint)
    {
        const int parent = parentOf(joint);
        if (parent < 0 || parent >= count || isSevered(parent))
        {
            continue;
        }
        const float toParentBone = distanceToSegment(worldPoint, at(parent), at(joint));
        if (toParentBone < nearest)
        {
            nearest = toParentBone;
            struck = parent;
        }
        const bool isLast = !isSevered(joint)
            && std::none_of(skeleton.m_joints.begin(), skeleton.m_joints.end(),
                            [joint](const Joint& j) { return j.parentIndex == joint; });
        const float toLastBone = isLast
            ? distanceToSegment(worldPoint, at(joint), at(joint) + (at(joint) - at(parent)) * 0.5f)
            : nearest;
        // At the joint itself both are as near: it belongs to the last bone.
        if (isLast && toLastBone <= nearest)
        {
            nearest = toLastBone;
            struck = joint;
        }
    }

    // A bone with no zone of its own (a finger) belongs to the first above it.
    for (int step = 0; struck >= 0 && struck < count && step < count; ++step)
    {
        const int zone = m_zones.findZoneForBone(struck);
        if (zone >= 0)
        {
            return zone;
        }
        struck = parentOf(struck);
    }
    return -1;
}

SeverOrder DismemberableComponent::takeHit(const glm::vec3& worldPoint, const glm::vec3& impulse,
                                           float strikerSpeed)
{
    SeverOrder order;
    const float strength = glm::length(impulse);
    if (!isEnabled() || !(strength >= minimumImpulse) || !prepare())
    {
        return order;
    }
    const int zone = zoneAt(worldPoint);
    if (m_zones.applyDamage(zone, strength / std::clamp(toughness, MIN_TOUGHNESS, MAX_TOUGHNESS)))
    {
        order = {m_zones.getZones()[static_cast<std::size_t>(zone)].boneIndex, impulse,
                 strikerSpeed};
    }
    return order;
}

bool DismemberableComponent::sever(const SeverOrder& order)
{
    if (!isEnabled() || problem() || !prepare() || isSevered(order.joint))
    {
        return false;
    }
    const Skeleton& skeleton = *getOwner()->getComponent<SkeletonAnimator>()->getSkeleton();
    if (order.joint < 0 || order.joint >= skeleton.getJointCount()
        || skeleton.m_joints[static_cast<std::size_t>(order.joint)].parentIndex < 0)
    {
        return false;
    }
    m_zones.applyDamage(m_zones.findZoneForBone(order.joint),
                        std::numeric_limits<float>::infinity());
    m_severedJoints.push_back(order.joint);
    m_orders.push_back(order);
    return true;
}

bool DismemberableComponent::readMeshes(const Entity& entity, bool& gpuUsed)
{
    bool allRead = true;
    if (const std::shared_ptr<Mesh>* mesh = drawnMesh(entity))
    {
        const auto known = std::find_if(m_meshes.begin(), m_meshes.end(),
                                        [&entity](const SkinnedMesh& skinned)
        {
            return skinned.entityId == entity.getId();
        });
        if (known == m_meshes.end() || known->contentId != (*mesh)->getContentId())
        {
            if (!gpuUsed)
            {
                auto geometry = std::make_shared<MeshGeometry>();
                (*mesh)->readGeometry(geometry->vertices, geometry->indices);
                noteMesh(entity, std::move(geometry));
                gpuUsed = true;
            }
            else
            {
                allRead = false;
            }
        }
    }
    for (const auto& child : entity.getChildren())
    {
        allRead = readMeshes(*child, gpuUsed) && allRead;
    }
    return allRead;
}

void DismemberableComponent::noteMesh(const Entity& entity,
                                      std::shared_ptr<const MeshGeometry> geometry)
{
    const std::shared_ptr<Mesh>* mesh = drawnMesh(entity);
    m_meshes.erase(std::remove_if(m_meshes.begin(), m_meshes.end(),
                                  [&entity](const SkinnedMesh& known)
    {
        return known.entityId == entity.getId();
    }), m_meshes.end());
    if (mesh)
    {
        m_meshes.push_back({entity.getId(), (*mesh)->getContentId(), std::move(geometry)});
    }
}

std::optional<DismemberableComponent::Finished> DismemberableComponent::step(
    JobSystem& jobs, bool& gpuUsed)
{
    if (!isEnabled() || !prepare())
    {
        return std::nullopt;
    }
    if (m_cut)
    {
        if (!m_cut->done.load(std::memory_order_acquire))
        {
            return std::nullopt;
        }
        // The caller swaps the meshes; the next cut waits for that.
        std::optional<Finished> finished = std::move(m_cut->result);
        m_cut.reset();
        return finished;
    }
    // Read ahead, so that a hit does not have to wait for it.
    const bool allRead = readMeshes(*getOwner(), gpuUsed);
    if (allRead && !m_orders.empty())
    {
        startCut(jobs);
    }
    return std::nullopt;
}

void DismemberableComponent::addMeshes(const Entity& entity, const glm::mat4& toLimb,
                                       Cut& cut) const
{
    const auto known = std::find_if(m_meshes.begin(), m_meshes.end(),
                                    [&entity](const SkinnedMesh& skinned)
    {
        return skinned.entityId == entity.getId();
    });
    if (drawnMesh(entity) && known != m_meshes.end())
    {
        cut.source.meshes.push_back({known->geometry, toLimb * entity.getWorldMatrix()});
        cut.result.meshEntities.push_back(entity.getId());
    }
    for (const auto& child : entity.getChildren())
    {
        addMeshes(*child, toLimb, cut);
    }
}

void DismemberableComponent::startCut(JobSystem& jobs)
{
    const SeverOrder order = m_orders.front();
    m_orders.erase(m_orders.begin());
    const std::optional<glm::mat4> place = jointPlace(order.joint);
    if (!place)
    {
        return;
    }
    const auto& animator = *getOwner()->getComponent<SkeletonAnimator>();
    auto cut = std::make_shared<Cut>();
    cut->result.order = order;
    cut->source.skeleton = animator.getSkeleton();
    const int zone = m_zones.findZoneForBone(order.joint);
    cut->source.zone = zone >= 0
        ? m_zones.getZones()[static_cast<std::size_t>(zone)]
        : DismembermentZones::cutAtJoint(*animator.getSkeleton(), m_bindPose, order.joint);
    cut->source.bindPose = m_bindPose;
    cut->source.skinMatrices = animator.getBoneMatrices();
    addMeshes(*getOwner(), glm::inverse(*place), *cut);

    m_cut = cut;
    jobs.submitBackground([cut]()
    {
        try
        {
            cut->result.limb = cutLimb(cut->source);
        }
        catch (const std::exception& e)
        {
            Logger::error(std::string("Dismemberable: cutting a limb failed: ") + e.what());
            cut->result.limb = SeveredLimb{};
        }
        cut->done.store(true, std::memory_order_release);
    });
}

} // namespace Vestige
