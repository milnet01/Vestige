// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll.cpp
/// @brief Ragdoll system implementation.

#include "physics/ragdoll.h"
#include "physics/jolt_helpers.h"
#include "physics/physics_layers.h"
#include "animation/humanoid_rig.h"
#include "core/logger.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>


namespace Vestige
{

namespace
{

/// The turn from (side, bone, front) to the joint's space. A capsule lies along
/// Jolt's Y, so this lays it along the bone.
glm::quat shapeFrame(const RagdollJointDef& def)
{
    const glm::vec3 bone = glm::normalize(def.boneAxis);
    const glm::vec3 side = glm::normalize(glm::cross(bone, def.frontAxis));
    return glm::normalize(glm::quat_cast(glm::mat3(side, bone, glm::cross(side, bone))));
}

/// False when a preset's axes give no frame: one is zero, or both run together.
bool hasUsableAxes(const RagdollJointDef& def)
{
    return glm::length(glm::cross(def.boneAxis, def.frontAxis))
        > 1e-3f * glm::length(def.boneAxis) * glm::length(def.frontAxis);
}

/// A bone world matrix as a rotation and translation only, without any scale
/// or shear: the transform a rigid body can take. The preset's axes are made
/// with the same jointRotation(), so the two agree for a mirrored joint too.
JPH::Mat44 rigidBoneTransform(const glm::mat4& boneWorld)
{
    return JPH::Mat44::sRotationTranslation(toJolt(jointRotation(boneWorld)),
                                            toJolt(glm::vec3(boneWorld[3])));
}

} // namespace

uint32_t Ragdoll::s_nextGroupId = 1;

Ragdoll::~Ragdoll()
{
    destroy();
}

bool Ragdoll::create(PhysicsWorld& world, const Skeleton& skeleton,
                     const RagdollPreset& preset,
                     const std::vector<glm::mat4>& boneWorldMatrices)
{
    if (m_joltRagdoll)
    {
        Logger::warning("Ragdoll already created — destroy first");
        return false;
    }

    if (!world.isInitialized() || !world.getSystem())
    {
        Logger::error("PhysicsWorld not initialized");
        return false;
    }

    m_world = &world;
    m_skeleton = &skeleton;
    // The ragdoll's bodies live in the world's physics system, so the world
    // asks it to let go before that system goes.
    m_world->addShutdownListener(this, [this]() { destroy(); });

    int jointCount = skeleton.getJointCount();

    // Build joint-to-part mapping. Jolt needs every part's parent listed
    // before the part, so parts go in order of depth in the skeleton: a
    // part's ragdoll parent is one of its skeleton ancestors, all shallower.
    // A preset or a glTF skin may list children first.
    std::vector<std::pair<int, int>> depthAndJoint;
    for (const auto& jointDef : preset.joints)
    {
        if (!hasUsableAxes(jointDef))
        {
            Logger::error("Ragdoll preset '" + preset.name + "': the bone and front axes of '"
                          + jointDef.boneName + "' are zero or parallel");
            return false;
        }
        int idx = skeleton.findJoint(jointDef.boneName);
        if (idx < 0)
        {
            Logger::warning("Ragdoll preset bone '" + jointDef.boneName + "' not found in skeleton");
            continue;
        }
        if (std::any_of(depthAndJoint.begin(), depthAndJoint.end(),
                        [idx](const auto& entry) { return entry.second == idx; }))
        {
            Logger::error("Ragdoll preset '" + preset.name + "' lists the bone '"
                          + jointDef.boneName + "' twice");
            return false;
        }
        depthAndJoint.emplace_back(jointDepth(skeleton, idx), idx);
    }
    std::stable_sort(depthAndJoint.begin(), depthAndJoint.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    m_jointToPartIndex.assign(static_cast<size_t>(jointCount), -1);
    m_partToJointIndex.clear();
    for (const auto& entry : depthAndJoint)
    {
        m_jointToPartIndex[static_cast<size_t>(entry.second)] =
            static_cast<int>(m_partToJointIndex.size());
        m_partToJointIndex.push_back(entry.second);
    }

    if (m_partToJointIndex.empty())
    {
        Logger::error("No matching bones found between preset and skeleton");
        return false;
    }

    // Build Jolt skeleton (only for bones in the preset)
    m_joltSkeleton = new JPH::Skeleton();
    for (size_t i = 0; i < m_partToJointIndex.size(); ++i)
    {
        int vestigeIdx = m_partToJointIndex[i];
        const auto& joint = skeleton.m_joints[static_cast<size_t>(vestigeIdx)];

        // Find parent in the ragdoll part list: the nearest ancestor with a
        // part, which the depth order has already added.
        int parentPartIdx = -1;
        int parentJoint = joint.parentIndex;
        // A parent cycle in a malformed skeleton ends after jointCount steps;
        // the index check keeps even a cycle from naming a later part.
        for (int step = 0; parentJoint >= 0 && step < jointCount; ++step)
        {
            int partIdx = m_jointToPartIndex[static_cast<size_t>(parentJoint)];
            if (partIdx >= 0 && partIdx < static_cast<int>(i))
            {
                parentPartIdx = partIdx;
                break;
            }
            parentJoint = skeleton.m_joints[static_cast<size_t>(parentJoint)].parentIndex;
        }

        m_joltSkeleton->AddJoint(JPH::String(joint.name), parentPartIdx);
    }

    // Build settings
    m_settings = buildSettings(m_joltSkeleton.GetPtr(), skeleton, preset, boneWorldMatrices);
    if (!m_settings)
    {
        Logger::error("Failed to build ragdoll settings");
        return false;
    }

    // Stabilize mass distribution
    if (!m_settings->Stabilize())
    {
        Logger::warning("Ragdoll stabilization failed — may have jitter");
    }

    // Create pose matrices for collision disabling
    auto partCount = static_cast<int>(m_partToJointIndex.size());
    std::vector<JPH::Mat44> jointMatrices(static_cast<size_t>(partCount));
    for (int i = 0; i < partCount; ++i)
    {
        int vestigeIdx = m_partToJointIndex[static_cast<size_t>(i)];
        if (vestigeIdx >= 0 &&
            static_cast<size_t>(vestigeIdx) < boneWorldMatrices.size())
        {
            jointMatrices[static_cast<size_t>(i)] =
                rigidBoneTransform(boneWorldMatrices[static_cast<size_t>(vestigeIdx)]);
        }
        else
        {
            jointMatrices[static_cast<size_t>(i)] = JPH::Mat44::sIdentity();
        }
    }

    m_settings->DisableParentChildCollisions(jointMatrices.data(), 0.05f);

    // Create the runtime ragdoll
    uint32_t groupId = s_nextGroupId++;
    m_joltRagdoll = m_settings->CreateRagdoll(
        groupId, 0, m_world->getSystem());

    if (!m_joltRagdoll)
    {
        Logger::error("Failed to create Jolt ragdoll (body pool exhausted?)");
        m_settings = nullptr;
        return false;
    }

    m_pose.SetSkeleton(m_joltSkeleton.GetPtr());
    m_partMatrices.resize(static_cast<size_t>(partCount));
    attachJoints(boneWorldMatrices);

    m_state = RagdollState::INACTIVE;
    Logger::info("Ragdoll created with " + std::to_string(partCount) + " parts");
    return true;
}

void Ragdoll::destroy()
{
    if (m_joltRagdoll)
    {
        if (m_state != RagdollState::INACTIVE)
        {
            removeBodies();
        }
        m_joltRagdoll = nullptr;  // Release ref — Jolt ref-counting handles deletion
    }

    m_settings = nullptr;
    m_joltSkeleton = nullptr;
    m_jointToPartIndex.clear();
    m_partToJointIndex.clear();
    m_carriers.clear();
    if (m_world)
    {
        m_world->removeShutdownListener(this);
    }
    m_world = nullptr;
    m_skeleton = nullptr;
    m_state = RagdollState::INACTIVE;
}

void Ragdoll::removeBodies()
{
    // Jolt wakes nobody, so what lies on the ragdoll would hang in the air.
    const auto bodyCount = static_cast<int>(m_joltRagdoll->GetBodyCount());
    for (int i = 0; i < bodyCount; ++i)
    {
        m_world->wakeBodiesNear(m_joltRagdoll->GetBodyID(i));
    }
    m_joltRagdoll->RemoveFromPhysicsSystem();
}

void Ragdoll::activate()
{
    if (!m_joltRagdoll || m_state != RagdollState::INACTIVE)
        return;

    m_joltRagdoll->AddToPhysicsSystem(JPH::EActivation::Activate);
    m_state = RagdollState::ACTIVE;
}

void Ragdoll::deactivate()
{
    if (!m_joltRagdoll || m_state == RagdollState::INACTIVE)
        return;

    // Leave it limp for a later activate(): motors off, and every body
    // dynamic, whether kinematic mode or setPartMotionType made it kinematic.
    auto constraintCount = static_cast<int>(m_joltRagdoll->GetConstraintCount());
    for (int i = 0; i < constraintCount; ++i)
    {
        auto* constraint = m_joltRagdoll->GetConstraint(i);
        if (constraint && constraint->GetSubType() == JPH::EConstraintSubType::SwingTwist)
        {
            auto* swingTwist = static_cast<JPH::SwingTwistConstraint*>(constraint);
            swingTwist->SetSwingMotorState(JPH::EMotorState::Off);
            swingTwist->SetTwistMotorState(JPH::EMotorState::Off);
        }
    }
    auto& bi = m_world->getBodyInterface();
    auto bodyCount = static_cast<int>(m_joltRagdoll->GetBodyCount());
    for (int i = 0; i < bodyCount; ++i)
    {
        bi.SetMotionType(m_joltRagdoll->GetBodyID(i), JPH::EMotionType::Dynamic,
                         JPH::EActivation::DontActivate);
    }
    removeBodies();
    m_state = RagdollState::INACTIVE;
}

void Ragdoll::driveToPose(const std::vector<glm::mat4>& targetWorldMatrices, float deltaTime)
{
    if (!m_joltRagdoll || !m_skeleton || m_state == RagdollState::INACTIVE)
        return;

    if (targetWorldMatrices.size() < static_cast<size_t>(m_skeleton->getJointCount()))
        return;

    fillPose(targetWorldMatrices);

    if (m_state == RagdollState::KINEMATIC)
    {
        m_joltRagdoll->DriveToPoseUsingKinematics(m_pose, deltaTime);
    }
    else
    {
        // Use motors for powered mode
        m_joltRagdoll->DriveToPoseUsingMotors(m_pose);
        m_state = RagdollState::POWERED;
    }
}

void Ragdoll::setKinematic(bool kinematic)
{
    if (!m_joltRagdoll || !m_world || m_state == RagdollState::INACTIVE)
        return;

    // Turning it off only undoes kinematic mode; motors stay as they are.
    if (!kinematic && m_state != RagdollState::KINEMATIC)
        return;

    const JPH::EMotionType type =
        kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic;
    auto& bi = m_world->getBodyInterface();
    auto bodyCount = static_cast<int>(m_joltRagdoll->GetBodyCount());
    for (int i = 0; i < bodyCount; ++i)
    {
        bi.SetMotionType(m_joltRagdoll->GetBodyID(i), type, JPH::EActivation::Activate);
    }
    m_state = kinematic ? RagdollState::KINEMATIC : RagdollState::ACTIVE;
}

void Ragdoll::setMotorStrength(float strength)
{
    m_motorStrength = glm::clamp(strength, 0.0f, 1.0f);

    if (!m_joltRagdoll)
        return;

    // Adjust motor settings on all constraints
    auto constraintCount = static_cast<int>(m_joltRagdoll->GetConstraintCount());
    for (int i = 0; i < constraintCount; ++i)
    {
        auto* constraint = m_joltRagdoll->GetConstraint(i);
        if (!constraint)
            continue;

        if (constraint->GetSubType() != JPH::EConstraintSubType::SwingTwist)
            continue;

        auto* swingTwist = static_cast<JPH::SwingTwistConstraint*>(constraint);
        if (swingTwist)
        {
            // Scale max torque by motor strength
            float baseTorque = 50.0f;
            float torque = baseTorque * m_motorStrength;
            swingTwist->GetSwingMotorSettings().mMaxTorqueLimit = torque;
            swingTwist->GetSwingMotorSettings().mMinTorqueLimit = -torque;
            swingTwist->GetTwistMotorSettings().mMaxTorqueLimit = torque;
            swingTwist->GetTwistMotorSettings().mMinTorqueLimit = -torque;

            if (m_motorStrength > 0.001f)
            {
                swingTwist->SetSwingMotorState(JPH::EMotorState::Position);
                swingTwist->SetTwistMotorState(JPH::EMotorState::Position);
            }
            else
            {
                swingTwist->SetSwingMotorState(JPH::EMotorState::Off);
                swingTwist->SetTwistMotorState(JPH::EMotorState::Off);
            }
        }
    }
}

void Ragdoll::setPartMotionType(int jointIndex, bool dynamic)
{
    if (!m_joltRagdoll || !m_world)
        return;

    if (jointIndex < 0 || static_cast<size_t>(jointIndex) >= m_jointToPartIndex.size())
        return;

    int partIdx = m_jointToPartIndex[static_cast<size_t>(jointIndex)];
    if (partIdx < 0)
        return;

    JPH::BodyID bodyId = m_joltRagdoll->GetBodyID(partIdx);
    auto& bi = m_world->getBodyInterface();

    if (dynamic)
    {
        bi.SetMotionType(bodyId, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
    }
    else
    {
        bi.SetMotionType(bodyId, JPH::EMotionType::Kinematic, JPH::EActivation::Activate);
    }
}

void Ragdoll::setPose(const std::vector<glm::mat4>& worldMatrices)
{
    if (!m_joltRagdoll || worldMatrices.size() < m_carriers.size())
        return;

    fillPose(worldMatrices);
    m_joltRagdoll->SetPose(m_pose);
    attachJoints(worldMatrices);
}

void Ragdoll::setBodyTags(EntityId entityId, SurfaceMaterial material)
{
    const int bodyCount = getBodyCount();
    for (int i = 0; i < bodyCount; ++i)
    {
        m_world->setBodyTags(m_joltRagdoll->GetBodyID(i), entityId, material);
    }
}

void Ragdoll::attachJoints(const std::vector<glm::mat4>& boneWorldMatrices)
{
    const int jointCount = m_skeleton->getJointCount();
    m_carriers.resize(static_cast<size_t>(jointCount));
    for (int i = 0; i < jointCount; ++i)
    {
        const auto joint = static_cast<size_t>(i);
        // The nearest body at or above the joint; a joint above the root body
        // moves with that one. A parent cycle ends after jointCount steps.
        int part = -1;
        int above = i;
        for (int step = 0; part < 0 && above >= 0 && above < jointCount && step < jointCount; ++step)
        {
            part = m_jointToPartIndex[static_cast<size_t>(above)];
            above = m_skeleton->m_joints[static_cast<size_t>(above)].parentIndex;
        }
        JointCarrier& carrier = m_carriers[joint];
        carrier.part = std::max(part, 0);
        const auto body = static_cast<size_t>(m_partToJointIndex[static_cast<size_t>(carrier.part)]);
        carrier.fromBody = joint < boneWorldMatrices.size() && body < boneWorldMatrices.size()
            ? glm::inverse(toGlm(rigidBoneTransform(boneWorldMatrices[body])))
                * boneWorldMatrices[joint]
            : glm::mat4(1.0f);
    }
}

void Ragdoll::getJointWorldMatrices(std::vector<glm::mat4>& outMatrices) const
{
    if (!m_joltRagdoll || !m_skeleton)
        return;

    // Jolt gives the root body's position in rootOffset and every body
    // matrix's translation relative to it.
    JPH::RVec3 rootOffset;
    m_joltRagdoll->GetPose(rootOffset, m_partMatrices.data());
    const glm::vec4 rootTranslation(static_cast<float>(rootOffset.GetX()),
                                    static_cast<float>(rootOffset.GetY()),
                                    static_cast<float>(rootOffset.GetZ()), 0.0f);
    outMatrices.resize(m_carriers.size());
    for (size_t i = 0; i < m_carriers.size(); ++i)
    {
        glm::mat4 body = toGlm(m_partMatrices[static_cast<size_t>(m_carriers[i].part)]);
        body[3] += rootTranslation;
        outMatrices[i] = body * m_carriers[i].fromBody;
    }
}

void Ragdoll::getBoneMatrices(std::vector<glm::mat4>& outMatrices) const
{
    if (!m_joltRagdoll || !m_skeleton)
        return;

    // Skinning matrix: world transform times inverse bind matrix.
    getJointWorldMatrices(outMatrices);
    for (size_t i = 0; i < outMatrices.size(); ++i)
    {
        outMatrices[i] = outMatrices[i] * m_skeleton->m_joints[i].inverseBindMatrix;
    }
}

glm::vec3 Ragdoll::getRootPosition() const
{
    if (!m_joltRagdoll || m_partToJointIndex.empty())
        return glm::vec3(0.0f);

    JPH::RVec3 pos;
    JPH::Quat rot;
    m_joltRagdoll->GetRootTransform(pos, rot);
    return glm::vec3(static_cast<float>(pos.GetX()),
                     static_cast<float>(pos.GetY()),
                     static_cast<float>(pos.GetZ()));
}

glm::quat Ragdoll::getRootRotation() const
{
    if (!m_joltRagdoll || m_partToJointIndex.empty())
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

    JPH::RVec3 pos;
    JPH::Quat rot;
    m_joltRagdoll->GetRootTransform(pos, rot);
    return toGlm(rot);
}

bool Ragdoll::isPhysicsActive() const
{
    if (!m_joltRagdoll)
        return false;
    return m_joltRagdoll->IsActive();
}

int Ragdoll::getBodyCount() const
{
    if (!m_joltRagdoll)
        return 0;
    return static_cast<int>(m_joltRagdoll->GetBodyCount());
}

JPH::BodyID Ragdoll::getBodyIdForJoint(int jointIndex) const
{
    if (!m_joltRagdoll)
        return JPH::BodyID();

    if (jointIndex < 0 || static_cast<size_t>(jointIndex) >= m_jointToPartIndex.size())
        return JPH::BodyID();

    int partIdx = m_jointToPartIndex[static_cast<size_t>(jointIndex)];
    if (partIdx < 0)
        return JPH::BodyID();

    return m_joltRagdoll->GetBodyID(partIdx);
}

int Ragdoll::getJointOfBody(int bodyIndex) const
{
    return bodyIndex >= 0 && static_cast<size_t>(bodyIndex) < m_partToJointIndex.size()
        ? m_partToJointIndex[static_cast<size_t>(bodyIndex)] : -1;
}

void Ragdoll::applyBlow(const glm::vec3& worldPoint, const glm::vec3& impulse, float strikerSpeed)
{
    // In double: the square of a huge but finite impulse overflows a float.
    const glm::dvec3 push(impulse);
    const double strength = glm::length(push);
    if (!m_joltRagdoll || !(strength > 0.0) || !std::isfinite(strength))
        return;

    JPH::BodyInterface& bodies = m_world->getBodyInterface();
    const int bodyCount = getBodyCount();
    JPH::BodyID struck;
    double struckMass = 0.0;
    double totalMass = 0.0;
    float nearest = std::numeric_limits<float>::max();
    for (int i = 0; i < bodyCount; ++i)
    {
        const JPH::BodyID id = m_joltRagdoll->GetBodyID(i);
        const double mass = static_cast<double>(
            m_settings->mParts[static_cast<size_t>(i)].mMassPropertiesOverride.mMass);
        const float distance =
            glm::distance(toGlm(JPH::Vec3(bodies.GetCenterOfMassPosition(id))), worldPoint);
        totalMass += mass;
        if (distance < nearest)
        {
            nearest = distance;
            struck = id;
            struckMass = mass;
        }
    }

    const glm::vec3 direction(push / strength);
    const double struckSpeed =
        std::min(strength / struckMass, static_cast<double>(std::max(strikerSpeed, 0.0f)));
    const double sharedSpeed = (strength - struckSpeed * struckMass) / totalMass;
    for (int i = 0; i < bodyCount; ++i)
    {
        const JPH::BodyID id = m_joltRagdoll->GetBodyID(i);
        // Jolt holds a body to this speed itself, but it squares the speed to
        // compare them, and that overflows too.
        const double speed = std::min(sharedSpeed + (id == struck ? struckSpeed : 0.0),
                                      static_cast<double>(bodies.GetMaxLinearVelocity(id)));
        bodies.AddLinearVelocity(id, toJolt(direction * static_cast<float>(speed)));
    }
}

void Ragdoll::applyImpulseToJoint(int jointIndex, const glm::vec3& impulse,
                                   const glm::vec3& worldPoint)
{
    if (!m_world)
        return;

    JPH::BodyID bodyId = getBodyIdForJoint(jointIndex);
    if (bodyId.IsInvalid())
        return;

    m_world->applyImpulseAtPoint(bodyId, impulse, worldPoint);
}

void Ragdoll::setInitialVelocities(const std::vector<glm::vec3>& boneVelocities)
{
    if (!m_joltRagdoll || !m_world)
        return;

    auto& bi = m_world->getBodyInterface();

    for (size_t i = 0; i < m_partToJointIndex.size(); ++i)
    {
        int vestigeIdx = m_partToJointIndex[i];
        if (vestigeIdx >= 0 && static_cast<size_t>(vestigeIdx) < boneVelocities.size())
        {
            JPH::BodyID bodyId = m_joltRagdoll->GetBodyID(static_cast<int>(i));
            bi.SetLinearVelocity(bodyId, toJolt(boneVelocities[static_cast<size_t>(vestigeIdx)]));
        }
    }
}

// --- Private helpers ---

JPH::Ref<JPH::RagdollSettings> Ragdoll::buildSettings(
    const JPH::Skeleton* jphSkeleton,
    const Skeleton& skeleton,
    const RagdollPreset& preset,
    const std::vector<glm::mat4>& boneWorldMatrices) const
{
    JPH::Ref<JPH::RagdollSettings> settings = new JPH::RagdollSettings();
    settings->mSkeleton = const_cast<JPH::Skeleton*>(jphSkeleton);

    auto partCount = static_cast<int>(m_partToJointIndex.size());
    settings->mParts.resize(static_cast<size_t>(partCount));

    for (int pi = 0; pi < partCount; ++pi)
    {
        int vestigeIdx = m_partToJointIndex[static_cast<size_t>(pi)];
        auto& part = settings->mParts[static_cast<size_t>(pi)];

        // Find the matching preset joint def
        const RagdollJointDef* def = nullptr;
        for (const auto& j : preset.joints)
        {
            if (j.boneName == skeleton.m_joints[static_cast<size_t>(vestigeIdx)].name)
            {
                def = &j;
                break;
            }
        }

        if (!def)
            continue;

        // Shape
        JPH::Ref<JPH::Shape> shape = createShape(*def);
        if (!shape)
            continue;

        // Lay the shape along the bone, unless it already is.
        const glm::quat frame = shapeFrame(*def);
        if (glm::length(def->shapeOffset) > 0.001f || std::abs(frame.w) < 0.99999f)
        {
            shape = new JPH::RotatedTranslatedShape(
                toJolt(frame * def->shapeOffset), toJolt(frame), shape);
        }

        part.SetShape(shape);

        // Position and rotation from bone world matrix
        if (static_cast<size_t>(vestigeIdx) < boneWorldMatrices.size())
        {
            JPH::Mat44 bone =
                rigidBoneTransform(boneWorldMatrices[static_cast<size_t>(vestigeIdx)]);
            part.mPosition = JPH::RVec3(bone.GetTranslation());
            part.mRotation = bone.GetQuaternion();
        }

        part.mMotionType = JPH::EMotionType::Dynamic;
        part.mObjectLayer = static_cast<JPH::ObjectLayer>(ObjectLayers::DYNAMIC);
        part.mMassPropertiesOverride.mMass = def->mass;
        part.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;

        // Constraint to parent (SwingTwist)
        int jphParent = jphSkeleton->GetJoint(pi).mParentJointIndex;
        if (jphParent >= 0)
        {
            auto* constraint = new JPH::SwingTwistConstraintSettings();
            constraint->mSpace = JPH::EConstraintSpace::WorldSpace;

            // Constraint position at the bone's world position (the joint)
            constraint->mPosition1 = part.mPosition;
            constraint->mPosition2 = part.mPosition;

            // Twist about the bone, the axis its capsule lies along. Jolt's
            // normal axis is plane x twist, the bone's side axis reversed, so
            // a hinge-like part (normal cone 0) bends about its side axis.
            const JPH::Quat boneFrame = (part.mRotation * toJolt(frame)).Normalized();
            const JPH::Vec3 twistAxis = boneFrame * JPH::Vec3::sAxisY();
            const JPH::Vec3 planeAxis = boneFrame * JPH::Vec3::sAxisZ();

            // Jolt's swing cone is symmetric about body 1's frame. Turning
            // that frame by the offsets centres the swing ranges there, so a
            // knee can bend one way only.
            const JPH::Quat coneTurn =
                JPH::Quat::sRotation(planeAxis, def->normalConeOffset)
                * JPH::Quat::sRotation(boneFrame * JPH::Vec3::sAxisX(), def->planeConeOffset);
            constraint->mTwistAxis1 = coneTurn * twistAxis;
            constraint->mTwistAxis2 = twistAxis;
            constraint->mPlaneAxis1 = coneTurn * planeAxis;
            constraint->mPlaneAxis2 = planeAxis;

            constraint->mNormalHalfConeAngle = def->normalHalfCone;
            constraint->mPlaneHalfConeAngle = def->planeHalfCone;
            constraint->mTwistMinAngle = def->twistMin;
            constraint->mTwistMaxAngle = def->twistMax;
            constraint->mMaxFrictionTorque = def->maxFrictionTorque;

            // Motor settings for powered ragdoll
            constraint->mSwingMotorSettings.mSpringSettings.mFrequency = 2.0f;
            constraint->mSwingMotorSettings.mSpringSettings.mDamping = 1.0f;
            constraint->mSwingMotorSettings.mMinTorqueLimit = -50.0f;
            constraint->mSwingMotorSettings.mMaxTorqueLimit = 50.0f;

            constraint->mTwistMotorSettings.mSpringSettings.mFrequency = 2.0f;
            constraint->mTwistMotorSettings.mSpringSettings.mDamping = 1.0f;
            constraint->mTwistMotorSettings.mMinTorqueLimit = -50.0f;
            constraint->mTwistMotorSettings.mMaxTorqueLimit = 50.0f;

            part.mToParent = constraint;
        }
    }

    settings->CalculateBodyIndexToConstraintIndex();
    settings->CalculateConstraintIndexToBodyIdxPair();

    return settings;
}

JPH::Ref<JPH::Shape> Ragdoll::createShape(const RagdollJointDef& def) const
{
    switch (def.shapeType)
    {
        case RagdollShapeType::CAPSULE:
        {
            float radius = def.shapeSize.x;
            float halfHeight = def.shapeSize.y;
            radius = std::max(radius, 0.01f);
            halfHeight = std::max(halfHeight, 0.01f);
            return new JPH::CapsuleShape(halfHeight, radius);
        }

        case RagdollShapeType::SPHERE:
        {
            float radius = std::max(def.shapeSize.x, 0.01f);
            return new JPH::SphereShape(radius);
        }

        case RagdollShapeType::BOX:
        {
            // Jolt rounds a box's edges by its convex radius, which must fit.
            const glm::vec3 halfExtents = glm::max(def.shapeSize, glm::vec3(0.01f));
            const float thinnest = std::min({halfExtents.x, halfExtents.y, halfExtents.z});
            return new JPH::BoxShape(toJolt(halfExtents),
                                     std::min(JPH::cDefaultConvexRadius, thinnest * 0.5f));
        }
    }

    return nullptr;
}

void Ragdoll::fillPose(const std::vector<glm::mat4>& boneWorldMatrices)
{
    // Jolt wants world matrices relative to the root offset (kinematic
    // drive reads them) and joint states relative to the parent part
    // (motor drive reads those), so fill the matrices and derive the states.
    auto partCount = static_cast<int>(m_partToJointIndex.size());
    auto& matrices = m_pose.GetJointMatrices();
    JPH::Vec3 rootPosition = JPH::Vec3::sZero();

    for (int i = 0; i < partCount; ++i)
    {
        auto vestigeIdx = static_cast<size_t>(m_partToJointIndex[static_cast<size_t>(i)]);
        JPH::Mat44 bone = rigidBoneTransform(boneWorldMatrices[vestigeIdx]);
        if (i == 0)
        {
            rootPosition = bone.GetTranslation();
        }
        bone.SetTranslation(bone.GetTranslation() - rootPosition);
        matrices[static_cast<size_t>(i)] = bone;
    }

    m_pose.SetRootOffset(JPH::RVec3(rootPosition));
    m_pose.CalculateJointStates();
}

} // namespace Vestige
