// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll.cpp
/// @brief Ragdoll system implementation.

#include "experimental/physics/ragdoll.h"
#include "physics/jolt_helpers.h"
#include "physics/physics_layers.h"
#include "core/logger.h"

#include <algorithm>
#include <string>
#include <utility>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>


namespace Vestige
{

namespace
{

/// A bone runs along its local +Y axis: Blender's convention, kept by its
/// glTF exporter (glTF itself defines no bone axis). Jolt
/// capsules lie along their local Y too, so a part's capsule and its twist
/// axis both follow the bone.
const JPH::Vec3 kBoneAxis = JPH::Vec3::sAxisY();

/// A bone world matrix as a rotation and translation only, without any scale
/// or shear: the transform a rigid body can take.
JPH::Mat44 rigidBoneTransform(const glm::mat4& boneWorld)
{
    // Default-init the out params so the compiler can reason about them even
    // though glm::decompose always overwrites; silences -Wmaybe-uninitialized.
    glm::vec3 scale(0.0f), translation(0.0f), skew(0.0f);
    glm::vec4 perspective(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::decompose(boneWorld, scale, rotation, translation, skew, perspective);
    return JPH::Mat44::sRotationTranslation(toJolt(glm::normalize(rotation)), toJolt(translation));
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
        int idx = skeleton.findJoint(jointDef.boneName);
        if (idx < 0)
        {
            Logger::warning("Ragdoll preset bone '" + jointDef.boneName + "' not found in skeleton");
            continue;
        }
        int depth = 0;
        int parent = skeleton.m_joints[static_cast<size_t>(idx)].parentIndex;
        // A parent cycle in a malformed skeleton ends after jointCount steps.
        while (parent >= 0 && parent < jointCount && depth < jointCount)
        {
            ++depth;
            parent = skeleton.m_joints[static_cast<size_t>(parent)].parentIndex;
        }
        depthAndJoint.emplace_back(depth, idx);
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

    // Bodies carry no scale. Keep what each part's bind matrix holds beyond
    // rotation and position (an armature scaled to 0.01, say), to put back
    // when skinning.
    m_partBindResidual.clear();
    for (int joint : m_partToJointIndex)
    {
        glm::mat4 residual(1.0f);
        if (static_cast<size_t>(joint) < boneWorldMatrices.size())
        {
            const glm::mat4& bind = boneWorldMatrices[static_cast<size_t>(joint)];
            residual = glm::inverse(toGlm(rigidBoneTransform(bind))) * bind;
        }
        m_partBindResidual.push_back(residual);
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
            m_joltRagdoll->RemoveFromPhysicsSystem();
        }
        m_joltRagdoll = nullptr;  // Release ref — Jolt ref-counting handles deletion
    }

    m_settings = nullptr;
    m_joltSkeleton = nullptr;
    m_jointToPartIndex.clear();
    m_partToJointIndex.clear();
    m_partBindResidual.clear();
    if (m_world)
    {
        m_world->removeShutdownListener(this);
    }
    m_world = nullptr;
    m_skeleton = nullptr;
    m_state = RagdollState::INACTIVE;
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
    m_joltRagdoll->RemoveFromPhysicsSystem();
    m_state = RagdollState::INACTIVE;
}

void Ragdoll::driveToPose(const std::vector<glm::mat4>& targetWorldMatrices, float deltaTime)
{
    if (!m_joltRagdoll || !m_skeleton || m_state == RagdollState::INACTIVE)
        return;

    if (targetWorldMatrices.size() < static_cast<size_t>(m_skeleton->getJointCount()))
        return;

    // Build Jolt skeleton pose from target matrices
    JPH::SkeletonPose pose;
    toJoltPose(targetWorldMatrices, pose);

    if (m_state == RagdollState::KINEMATIC)
    {
        m_joltRagdoll->DriveToPoseUsingKinematics(pose, deltaTime);
    }
    else
    {
        // Use motors for powered mode
        m_joltRagdoll->DriveToPoseUsingMotors(pose);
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

void Ragdoll::getBoneMatrices(std::vector<glm::mat4>& outMatrices) const
{
    if (!m_joltRagdoll || !m_skeleton)
        return;

    int jointCount = m_skeleton->getJointCount();
    outMatrices.assign(static_cast<size_t>(jointCount), glm::mat4(1.0f));

    // Get ragdoll pose. Jolt gives the root body's position in rootOffset
    // and every body matrix's translation relative to it.
    auto partCount = static_cast<int>(m_partToJointIndex.size());
    JPH::RVec3 rootOffset;
    std::vector<JPH::Mat44> joltMatrices(static_cast<size_t>(partCount));
    m_joltRagdoll->GetPose(rootOffset, joltMatrices.data());
    const glm::vec4 rootTranslation(static_cast<float>(rootOffset.GetX()),
                                    static_cast<float>(rootOffset.GetY()),
                                    static_cast<float>(rootOffset.GetZ()), 0.0f);

    // World transform per joint. A joint with a body takes the body's
    // transform. A joint without one is its nearest computed ancestor's
    // world transform times the local bind transforms down to it, however
    // many joints without bodies lie between; a root without a body keeps
    // its bind pose.
    enum : uint8_t { PENDING, VISITING, DONE };
    std::vector<glm::mat4> world(static_cast<size_t>(jointCount), glm::mat4(1.0f));
    std::vector<uint8_t> state(static_cast<size_t>(jointCount), PENDING);
    for (int p = 0; p < partCount; ++p)
    {
        auto joint = static_cast<size_t>(m_partToJointIndex[static_cast<size_t>(p)]);
        world[joint] = toGlm(joltMatrices[static_cast<size_t>(p)]);
        world[joint][3] += rootTranslation;
        world[joint] = world[joint] * m_partBindResidual[static_cast<size_t>(p)];
        state[joint] = DONE;
    }

    std::vector<int> chain;
    for (int i = 0; i < jointCount; ++i)
    {
        // Climb from i to the first ancestor already known.
        chain.clear();
        int j = i;
        while (j >= 0 && j < jointCount && state[static_cast<size_t>(j)] == PENDING)
        {
            state[static_cast<size_t>(j)] = VISITING;
            chain.push_back(j);
            j = m_skeleton->m_joints[static_cast<size_t>(j)].parentIndex;
        }

        // A parent cycle in a malformed skeleton stops on a joint still
        // VISITING; the chain then starts from the origin like a root.
        bool knownAncestor = j >= 0 && j < jointCount && state[static_cast<size_t>(j)] == DONE;
        glm::mat4 base = knownAncestor ? world[static_cast<size_t>(j)] : glm::mat4(1.0f);
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        {
            auto joint = static_cast<size_t>(*it);
            base = base * m_skeleton->m_joints[joint].localBindTransform;
            world[joint] = base;
            state[joint] = DONE;
        }
    }

    // Skinning matrix: world transform times inverse bind matrix.
    for (int i = 0; i < jointCount; ++i)
    {
        auto joint = static_cast<size_t>(i);
        outMatrices[joint] = world[joint] * m_skeleton->m_joints[joint].inverseBindMatrix;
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

        // If there's a shape offset, wrap in RotatedTranslatedShape
        if (glm::length(def->shapeOffset) > 0.001f)
        {
            shape = new JPH::RotatedTranslatedShape(
                toJolt(def->shapeOffset), JPH::Quat::sIdentity(), shape);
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
            // normal axis is plane x twist, the bone's local -X here, so a
            // hinge-like part (normal cone 0) bends about the bone's local X.
            JPH::Vec3 twistAxis = part.mRotation * kBoneAxis;
            JPH::Vec3 planeAxis = part.mRotation * JPH::Vec3::sAxisZ();

            // Jolt's swing cone is symmetric about body 1's frame. Turning
            // that frame by planeConeOffset about the bone's local X centres
            // the plane swing range there, so a knee can bend one way only.
            JPH::Quat coneTurn = JPH::Quat::sRotation(part.mRotation * JPH::Vec3::sAxisX(),
                                                      def->planeConeOffset);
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
            // Jolt capsules lie along local Y: kBoneAxis.
            return new JPH::CapsuleShape(halfHeight, radius);
        }

        case RagdollShapeType::SPHERE:
        {
            float radius = std::max(def.shapeSize.x, 0.01f);
            return new JPH::SphereShape(radius);
        }

        case RagdollShapeType::BOX:
        {
            glm::vec3 halfExtents = glm::max(def.shapeSize, glm::vec3(0.05f));
            return new JPH::BoxShape(toJolt(halfExtents));
        }
    }

    return nullptr;
}

void Ragdoll::toJoltPose(const std::vector<glm::mat4>& boneWorldMatrices,
                          JPH::SkeletonPose& outPose) const
{
    // Jolt wants world matrices relative to the root offset (kinematic
    // drive reads them) and joint states relative to the parent part
    // (motor drive reads those), so fill the matrices and derive the states.
    outPose.SetSkeleton(m_joltSkeleton.GetPtr());

    auto partCount = static_cast<int>(m_partToJointIndex.size());
    auto& matrices = outPose.GetJointMatrices();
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

    outPose.SetRootOffset(JPH::RVec3(rootPosition));
    outPose.CalculateJointStates();
}

} // namespace Vestige
