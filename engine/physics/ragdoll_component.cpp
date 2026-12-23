// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll_component.cpp
/// @brief RagdollComponent implementation.
#include "physics/ragdoll_component.h"

#include "animation/humanoid_rig.h"
#include "animation/skeleton_animator.h"
#include "animation/skeleton_pose.h"
#include "core/logger.h"
#include "physics/jolt_helpers.h"
#include "physics/physics_scene_sync.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace Vestige
{

std::atomic<int> RagdollComponent::s_liveCount{0};

namespace
{

/// Slower than this (m/s) counts as lying still.
constexpr float STILL_SPEED = 0.2f;

/// How far below the hips the ground is looked for (m).
constexpr float GROUND_REACH = 4.0f;

/// The first entity at or below @a root that draws a mesh.
Entity* findMeshEntity(Entity& root)
{
    const auto* renderer = root.getComponent<MeshRenderer>();
    if (renderer && renderer->getMesh())
    {
        return &root;
    }
    for (const auto& child : root.getChildren())
    {
        if (Entity* found = findMeshEntity(*child))
        {
            return found;
        }
    }
    return nullptr;
}

/// Finds everything but the bodies of one or two entities.
class OtherEntities final : public JPH::BodyFilter
{
public:
    OtherEntities(EntityId self, EntityId original) : m_self(self), m_original(original) {}

    bool ShouldCollideLocked(const JPH::Body& body) const override
    {
        const EntityId entity = unpackEntity(body.GetUserData());
        return !body.IsSensor() && entity != m_self && (m_original == 0 || entity != m_original);
    }

private:
    EntityId m_self;
    EntityId m_original;
};

/// The height of the ground under a point; nothing when there is none within
/// reach.
std::optional<float> groundHeight(const PhysicsWorld& physics, const glm::vec3& point,
                                  EntityId self, EntityId original = 0)
{
    const JPH::RRayCast ray(JPH::RVec3(toJolt(point)), JPH::Vec3(0.0f, -GROUND_REACH, 0.0f));
    JPH::RayCastResult hit;
    const bool found = physics.getSystem()->GetNarrowPhaseQuery().CastRay(
        ray, hit, JPH::BroadPhaseLayerFilter{}, JPH::ObjectLayerFilter{}, OtherEntities(self, original));
    return found ? std::optional(point.y - GROUND_REACH * hit.mFraction) : std::nullopt;
}

/// The lowest point of the meshes at and below an entity in their bind pose.
float lowestMeshPoint(const Entity& entity)
{
    const auto* renderer = entity.getComponent<MeshRenderer>();
    float lowest = renderer && renderer->getMesh()
        ? renderer->getBounds().transformed(entity.getWorldMatrix()).min.y
        : std::numeric_limits<float>::max();
    for (const auto& child : entity.getChildren())
    {
        lowest = std::min(lowest, lowestMeshPoint(*child));
    }
    return lowest;
}

float lowestJoint(const std::vector<glm::mat4>& pose)
{
    float lowest = pose.front()[3].y;
    for (const glm::mat4& joint : pose)
    {
        lowest = std::min(lowest, joint[3].y);
    }
    return lowest;
}

/// Where an entity is in the world, also before its first update.
glm::mat4 worldFromTransforms(const Entity& entity)
{
    const glm::mat4 local = entity.transform.getLocalMatrix();
    return entity.getParent() ? worldFromTransforms(*entity.getParent()) * local : local;
}

/// Moves an entity to a place in the world. Its rotation and scale stay.
void placeInWorld(Entity& entity, const glm::mat4& parentWorld, const glm::mat4& world)
{
    if (std::abs(glm::determinant(glm::mat3(parentWorld))) < 1e-12f)
    {
        return;
    }
    const glm::mat4 local = glm::inverse(parentWorld) * world;
    entity.transform.position = glm::vec3(local[3]);
    if (entity.transform.hasMatrixOverride())
    {
        entity.transform.setLocalMatrix(local);
    }
}

/// Gives the meshes at and below an entity a fall's culling box, or without one
/// their own back.
/// @param meshAbove The mesh the entity hangs from. A cut face, which a cut
///        adds below the mesh it closes, moves with that whole limb and needs
///        the whole mesh's box: its own is as thin as the cut.
void setCullingBoundsBelow(Entity& entity, const AABB* fallBounds,
                           const MeshRenderer* meshAbove = nullptr)
{
    auto* renderer = entity.getComponent<MeshRenderer>();
    if (renderer)
    {
        const MeshRenderer& own = entity.isTransient() && meshAbove ? *meshAbove : *renderer;
        renderer->setCullingBounds(fallBounds ? *fallBounds : own.getBounds());
    }
    for (const auto& child : entity.getChildren())
    {
        setCullingBoundsBelow(*child, fallBounds, renderer ? renderer : meshAbove);
    }
}

} // namespace

RagdollComponent::RagdollComponent()
{
    s_liveCount.fetch_add(1, std::memory_order_relaxed);
}

RagdollComponent::~RagdollComponent()
{
    s_liveCount.fetch_sub(1, std::memory_order_relaxed);
}

std::unique_ptr<Component> RagdollComponent::clone() const
{
    auto copy = std::make_unique<RagdollComponent>();
    copy->knockdownImpulse = knockdownImpulse;
    copy->bodyMass = bodyMass;
    copy->stiffness = stiffness;
    copy->getsUp = getsUp;
    copy->getUpDelay = getUpDelay;
    copy->getUpTime = getUpTime;
    copy->m_severedJoints = m_severedJoints;
    // The copied RigidBody is switched off with it; step() switches it on.
    copy->m_ownBodyOff = m_ownBodyOff;
    copy->m_heightAboveGround = m_heightAboveGround;
    copy->m_copiedFrom = m_copiedFrom;
    copy->m_hipsAboveOrigin = m_hipsAboveOrigin;
    if (isLimp())
    {
        copy->m_copiedFrom = getOwner()->getId();
        copy->m_hipsAboveOrigin =
            m_ragdoll.getRootPosition().y - getOwner()->getWorldMatrix()[3].y;
    }
    copy->setEnabled(isEnabled());
    return copy;
}

RagdollComponent::Character RagdollComponent::findCharacter() const
{
    Character character;
    Entity* owner = getOwner();
    if (owner)
    {
        character.animator = owner->getComponent<SkeletonAnimator>();
        character.mesh = findMeshEntity(*owner);
    }
    return character;
}

const char* RagdollComponent::problem() const
{
    const Character character = findCharacter();
    if (!character.animator || !character.animator->getSkeleton()
        || character.animator->getSkeleton()->getJointCount() == 0)
    {
        return "Will not fall: there is no skeleton here. Add Ragdoll to the top object of an "
               "animated character.";
    }
    if (!character.mesh)
    {
        return "Will not fall: the character has no mesh.";
    }
    return nullptr;
}

bool RagdollComponent::build(PhysicsWorld& physics, const Character& character)
{
    const Skeleton& skeleton = *character.animator->getSkeleton();
    m_builtFor = &skeleton;
    const glm::mat4 meshWorld = character.mesh->getWorldMatrix();

    std::vector<glm::mat4> bind;
    bindPoseInModelSpace(skeleton, bind);
    for (glm::mat4& joint : bind)
    {
        joint = meshWorld * joint;
    }
    RagdollPreset preset =
        RagdollPreset::fitToSkeleton(skeleton, bind, std::clamp(bodyMass, MIN_MASS, MAX_MASS));
    const auto isGone = [&](const RagdollJointDef& def)
    {
        const int joint = skeleton.findJoint(def.boneName);
        return std::any_of(m_severedJoints.begin(), m_severedJoints.end(), [&](int severed)
        {
            return isJointInBranch(skeleton, joint, severed);
        });
    };
    preset.joints.erase(std::remove_if(preset.joints.begin(), preset.joints.end(), isGone),
                        preset.joints.end());
    if (preset.joints.empty() || !m_ragdoll.create(physics, skeleton, preset, bind))
    {
        m_ragdoll.destroy();
        Logger::warning("Ragdoll '" + getOwner()->getName()
                        + "' will not fall: no bodies could be made for its skeleton");
        return false;
    }
    m_ragdoll.setBodyTags(getOwner()->getId(), SurfaceMaterial::Default);
    return true;
}

void RagdollComponent::noteAnimatedPose(const SkeletonAnimator& animator)
{
    if (animator.getPoseGeneration() != m_poseGeneration || m_animatedPose.empty())
    {
        m_poseGeneration = animator.getPoseGeneration();
        m_animatedPose = animator.getJointGlobalTransforms();
    }
}

void RagdollComponent::step(PhysicsWorld& physics, StaticColliderBodies& staticBoxes,
                            float deltaTime)
{
    if (m_copiedFrom != 0 && physics.isInitialized())
    {
        // Its own body and its limbs' wait until its matrices are up to date.
        standUpCopy(physics);
        m_copiedFrom = 0;
        return;
    }
    const Character character = findCharacter();
    const Skeleton* skeleton =
        character.animator ? character.animator->getSkeleton().get() : nullptr;
    if (!isEnabled() || !skeleton || !character.mesh || !character.animator->hasBones()
        || !physics.isInitialized())
    {
        leave(physics);
        switchOwnBody(true);
        return;
    }
    if (skeleton != m_builtFor)
    {
        release();
        m_animatedPose.clear();
        build(physics, character);
    }
    if (!m_ragdoll.isCreated())
    {
        return;
    }

    noteAnimatedPose(*character.animator);
    if (m_phase == RagdollPhase::LIMP)
    {
        stepLimp(physics, character, deltaTime);
        return;
    }
    if (m_phase == RagdollPhase::GETTING_UP)
    {
        stepGettingUp(character, deltaTime);
    }
    else
    {
        const glm::mat4 meshWorld = character.mesh->getWorldMatrix();
        m_worldPose.resize(m_animatedPose.size());
        for (std::size_t i = 0; i < m_animatedPose.size(); ++i)
        {
            m_worldPose[i] = meshWorld * m_animatedPose[i];
        }
    }

    // The character's own body stands in for the limbs until it falls.
    const auto* ownBody = getOwner()->getComponent<RigidBody>();
    if (ownBody && ownBody->isEnabled())
    {
        m_ragdoll.deactivate();
        return;
    }
    if (!hasBodies())
    {
        m_ragdoll.setPose(m_worldPose);
        m_ragdoll.activate();
        m_ragdoll.setKinematic(true);
        // Its meshes had boxes, as any fixed object does.
        PhysicsSceneSync::removeStaticBoxes(*getOwner(), physics, staticBoxes);
    }
    followAnimation(physics, deltaTime);
}

void RagdollComponent::followAnimation(PhysicsWorld& physics, float deltaTime)
{
    // Arrive as the next frame's physics steps end, however many it runs.
    const float step = physics.getFixedTimestep();
    m_ragdoll.driveToPose(m_worldPose, std::max(1.0f, std::round(deltaTime / step)) * step);
}

bool RagdollComponent::goLimp(PhysicsWorld& physics, const glm::vec3& worldPoint,
                              const glm::vec3& impulse, float strikerSpeed)
{
    const Character character = findCharacter();
    if (!m_ragdoll.isCreated() || !character.mesh || m_worldPose.empty())
    {
        return false;
    }

    glm::vec3 push = impulse;
    if (strikerSpeed > 0.0f)
    {
        // The hit was measured against limbs that cannot give way. Limp, they do.
        const float strikerMass = glm::length(impulse) / strikerSpeed;
        push *= bodyMass / (bodyMass + strikerMass);
    }

    if (m_phase != RagdollPhase::LIMP)
    {
        auto* ownBody = getOwner()->getComponent<RigidBody>();
        glm::vec3 ownVelocity(0.0f);
        if (ownBody && ownBody->isEnabled() && ownBody->hasBody())
        {
            ownVelocity = toGlm(physics.getBodyInterface().GetLinearVelocity(ownBody->getBodyId()));
        }
        const bool wasFollowing = hasBodies();
        m_ragdoll.setPose(m_worldPose);
        m_ragdoll.activate();
        m_ragdoll.setKinematic(false);
        if (!wasFollowing)
        {
            const std::vector<glm::vec3> velocities(m_worldPose.size(), ownVelocity);
            m_ragdoll.setInitialVelocities(velocities);
        }
        switchOwnBody(false);

        const float hold = std::clamp(stiffness, 0.0f, 1.0f);
        if (hold > 0.0f)
        {
            m_ragdoll.driveToPose(m_worldPose, physics.getFixedTimestep());
        }
        m_ragdoll.setMotorStrength(hold);

        m_heightAboveGround = standingHeight(physics, character);
        setCullingForFall(character, true);
        m_phase = RagdollPhase::LIMP;
    }
    m_secondsStill = 0.0f;
    m_ragdoll.applyBlow(worldPoint, push, strikerSpeed);
    return true;
}

float RagdollComponent::standingHeight(const PhysicsWorld& physics, const Character& character) const
{
    const Entity& owner = *getOwner();
    const float origin = owner.getWorldMatrix()[3].y;

    // From its soles, for one that is hit in the air. Its meshes give them in
    // the bind pose; an animation can hold the feet lower than that, and
    // drawn-up legs do not count.
    std::vector<glm::mat4> bind;
    bindPoseInModelSpace(*character.animator->getSkeleton(), bind);
    for (glm::mat4& joint : bind)
    {
        joint = character.mesh->getWorldMatrix() * joint;
    }
    const float soles = lowestMeshPoint(owner)
        + std::min(lowestJoint(m_worldPose) - lowestJoint(bind), 0.0f);

    const std::optional<float> ground =
        groundHeight(physics, m_ragdoll.getRootPosition(), owner.getId());
    return ground ? std::min(origin - *ground, origin - soles) : origin - soles;
}

void RagdollComponent::stepLimp(PhysicsWorld& physics, const Character& character, float deltaTime)
{
    m_ragdoll.getJointWorldMatrices(m_worldPose);
    showWorldPose(character);
    // The entity goes along, so that culling, sounds and scripts find it.
    placeEntity(character, lowestJoint(m_worldPose));

    const JPH::BodyID root = m_ragdoll.getBodyIdForJoint(m_ragdoll.getJointOfBody(0));
    const bool still =
        glm::length(toGlm(physics.getBodyInterface().GetLinearVelocity(root))) < STILL_SPEED;
    m_secondsStill = still ? m_secondsStill + deltaTime : 0.0f;
    if (getsUp && m_secondsStill >= std::clamp(getUpDelay, 0.0f, MAX_SECONDS))
    {
        getUp(physics);
    }
}

void RagdollComponent::getUp(PhysicsWorld& physics)
{
    const Character character = findCharacter();
    if (m_phase != RagdollPhase::LIMP || !character.mesh)
    {
        return;
    }
    m_ragdoll.getJointWorldMatrices(m_worldPose);
    m_fallenPose = m_worldPose;
    const glm::vec3 hips = m_ragdoll.getRootPosition();
    placeEntity(character, m_heightAboveGround
                + groundHeight(physics, hips, getOwner()->getId())
                      .value_or(lowestJoint(m_worldPose)));
    m_ragdoll.setKinematic(true);
    m_secondsGettingUp = 0.0f;
    m_phase = RagdollPhase::GETTING_UP;
}

void RagdollComponent::stepGettingUp(const Character& character, float deltaTime)
{
    m_secondsGettingUp += deltaTime;
    const float duration = std::clamp(getUpTime, 0.0f, MAX_SECONDS);
    const float amount = duration > 0.0f ? std::min(m_secondsGettingUp / duration, 1.0f) : 1.0f;

    const glm::mat4 meshWorld = character.mesh->getWorldMatrix();
    const glm::mat4 toMesh = glm::inverse(meshWorld);
    m_fromPose.resize(m_fallenPose.size());
    for (std::size_t i = 0; i < m_fallenPose.size(); ++i)
    {
        m_fromPose[i] = toMesh * m_fallenPose[i];
    }
    // Starts and ends gently.
    blendPoses(*m_builtFor, m_fromPose, m_animatedPose, amount * amount * (3.0f - 2.0f * amount),
               m_shownPose);
    character.animator->setJointGlobalTransforms(m_shownPose);
    for (std::size_t i = 0; i < m_shownPose.size(); ++i)
    {
        m_worldPose[i] = meshWorld * m_shownPose[i];
    }
    if (amount >= 1.0f)
    {
        m_phase = RagdollPhase::ANIMATED;
        setCullingForFall(character, false);
        switchOwnBody(true);
    }
}

void RagdollComponent::showWorldPose(const Character& character)
{
    const glm::mat4 toMesh = glm::inverse(character.mesh->getWorldMatrix());
    m_shownPose.resize(m_worldPose.size());
    for (std::size_t i = 0; i < m_worldPose.size(); ++i)
    {
        m_shownPose[i] = toMesh * m_worldPose[i];
    }
    character.animator->setJointGlobalTransforms(m_shownPose);
}

void RagdollComponent::placeEntity(const Character& character, float worldHeight)
{
    // Under its hips, as the animation has them.
    Entity& owner = *getOwner();
    const auto root = static_cast<std::size_t>(m_ragdoll.getJointOfBody(0));
    const glm::vec3 animatedHips(character.mesh->getWorldMatrix() * m_animatedPose[root][3]);
    glm::vec3 step = m_ragdoll.getRootPosition() - animatedHips;
    step.y = worldHeight - owner.getWorldMatrix()[3].y;
    const Entity* parent = owner.getParent();
    placeInWorld(owner, parent ? parent->getWorldMatrix() : glm::mat4(1.0f),
                 glm::translate(glm::mat4(1.0f), step) * owner.getWorldMatrix());
}

void RagdollComponent::standUpCopy(const PhysicsWorld& physics)
{
    Entity& owner = *getOwner();
    const glm::mat4 parentWorld =
        owner.getParent() ? worldFromTransforms(*owner.getParent()) : glm::mat4(1.0f);
    const glm::mat4 world = parentWorld * owner.transform.getLocalMatrix();
    const glm::vec3 origin(world[3]);
    const float ground = groundHeight(physics, origin + glm::vec3(0.0f, m_hipsAboveOrigin, 0.0f),
                                      owner.getId(), m_copiedFrom)
                             .value_or(origin.y);
    const float up = ground + m_heightAboveGround - origin.y;
    placeInWorld(owner, parentWorld,
                 glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, up, 0.0f)) * world);
}

void RagdollComponent::severJoint(PhysicsWorld& physics, int joint)
{
    m_severedJoints.push_back(joint);
    const Character character = findCharacter();
    if (!m_ragdoll.isCreated() || !character.mesh || m_worldPose.empty())
    {
        return;
    }

    struct Motion
    {
        int joint;
        JPH::Vec3 linear;
        JPH::Vec3 angular;
    };
    JPH::BodyInterface& bodies = physics.getBodyInterface();
    std::vector<Motion> motions;
    for (int i = 0; i < m_ragdoll.getBodyCount(); ++i)
    {
        const int part = m_ragdoll.getJointOfBody(i);
        const JPH::BodyID id = m_ragdoll.getBodyIdForJoint(part);
        motions.push_back({part, bodies.GetLinearVelocity(id), bodies.GetAngularVelocity(id)});
    }
    if (isLimp())
    {
        m_ragdoll.getJointWorldMatrices(m_worldPose);
    }
    const RagdollState state = m_ragdoll.getState();
    m_ragdoll.destroy();
    if (!build(physics, character))
    {
        m_phase = RagdollPhase::ANIMATED;
        setCullingForFall(character, false);
        switchOwnBody(true);
        return;
    }
    m_ragdoll.setPose(m_worldPose);
    if (state == RagdollState::INACTIVE)
    {
        return;
    }
    m_ragdoll.activate();
    if (state == RagdollState::KINEMATIC)
    {
        m_ragdoll.setKinematic(true);
        return;
    }
    if (state == RagdollState::POWERED)
    {
        m_ragdoll.driveToPose(m_worldPose, physics.getFixedTimestep());
        m_ragdoll.setMotorStrength(std::clamp(stiffness, 0.0f, 1.0f));
    }
    for (const Motion& motion : motions)
    {
        const JPH::BodyID id = m_ragdoll.getBodyIdForJoint(motion.joint);
        if (!id.IsInvalid())
        {
            bodies.SetLinearAndAngularVelocity(id, motion.linear, motion.angular);
        }
    }
}

void RagdollComponent::release()
{
    letGo();
    switchOwnBody(true);
}

void RagdollComponent::letGo()
{
    if (m_phase != RagdollPhase::ANIMATED)
    {
        const Character character = findCharacter();
        if (character.animator && !m_animatedPose.empty())
        {
            character.animator->setJointGlobalTransforms(m_animatedPose);
        }
        setCullingForFall(character, false);
        m_phase = RagdollPhase::ANIMATED;
    }
    m_ragdoll.destroy();
    m_builtFor = nullptr;
}

void RagdollComponent::leave(PhysicsWorld& physics)
{
    if (hasBodies())
    {
        getUp(physics);
    }
    if (m_builtFor)
    {
        letGo();
    }
}

void RagdollComponent::setCullingForFall(const Character& character, bool falling)
{
    if (!character.mesh)
    {
        return;
    }
    // A mesh is culled by the box of its bind pose. A fallen character reaches
    // out of that, but never further from its hips than its limbs are long.
    const auto root = static_cast<std::size_t>(std::max(m_ragdoll.getJointOfBody(0), 0));
    AABB bounds;
    if (root < m_animatedPose.size())
    {
        const glm::vec3 hips(m_animatedPose[root][3]);
        float reach = 0.0f;
        for (const glm::mat4& joint : m_animatedPose)
        {
            reach = std::max(reach, glm::distance(glm::vec3(joint[3]), hips));
        }
        constexpr float kPastTheLastJoint = 1.5f;
        bounds = AABB::fromCenterSize(hips, glm::vec3(2.0f * kPastTheLastJoint * reach));
    }
    setCullingBoundsBelow(*getOwner(), falling ? &bounds : nullptr);
}

void RagdollComponent::switchOwnBody(bool on)
{
    auto* ownBody = getOwner() ? getOwner()->getComponent<RigidBody>() : nullptr;
    if (!ownBody || on != m_ownBodyOff || (!on && !ownBody->isEnabled()))
    {
        return;
    }
    if (!on)
    {
        ownBody->destroyBody();
    }
    // Switched on again, it gets a new body before the next physics step.
    ownBody->setEnabled(on);
    m_ownBodyOff = !on;
}

} // namespace Vestige
