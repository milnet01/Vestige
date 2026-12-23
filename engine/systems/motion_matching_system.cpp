// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matching_system.cpp
/// @brief MotionMatchingSystem implementation.
#include "systems/motion_matching_system.h"

#include "animation/motion_matching_component.h"
#include "core/engine.h"
#include "physics/ground_probe.h"
#include "physics/physics_scene_sync.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "physics/static_collider_bodies.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

/// The highest step a character walks up (m), and how far down it looks for the
/// ground. TODO: revisit via Formula Workbench
constexpr float STEP_UP = 0.4f;
constexpr float STEP_DOWN = 1.5f;

/// How fast it goes up or down a step (m/s), so that a kerb is not a jolt.
constexpr float CLIMB_SPEED = 4.0f;

/// True when neither the entity nor one above it is switched off.
bool isActiveInScene(const Entity& entity)
{
    const Entity* at = &entity;
    while (at && at->isActive())
    {
        at = at->getParent();
    }
    return at == nullptr;
}

float yawOf(const glm::mat4& world)
{
    return std::atan2(world[2].x, world[2].z);  // where +Z points
}

/// The turn about its own up axis that makes a child of @a parent face @a yaw in
/// the world, also under one that leans or is stretched.
float localYawFor(const glm::mat4& parent, float yaw, bool isFlipped)
{
    // Seen from above, the parent takes a direction (x, z) to M * (x, z).
    const glm::mat2 seenFromAbove(parent[0].x, parent[0].z, parent[2].x, parent[2].z);
    float localYaw = yaw - yawOf(parent);
    const float size = glm::length(seenFromAbove[0]) * glm::length(seenFromAbove[1]);
    if (std::abs(glm::determinant(seenFromAbove)) > 1.0e-4f * size)
    {
        const glm::vec2 local = glm::inverse(seenFromAbove) * glm::vec2(std::sin(yaw), std::cos(yaw));
        localYaw = std::atan2(local.x, local.y);
    }
    return isFlipped ? localYaw + glm::pi<float>() : localYaw;
}

/// Stands an entity at a place in the world, upright on its parent and facing
/// @a yaw. Its scale stays. Does nothing under a parent squashed flat, which
/// has no place for it.
void standAt(Entity& entity, const glm::vec3& position, float yaw)
{
    const glm::mat4 parent =
        entity.getParent() ? entity.getParent()->getWorldMatrix() : glm::mat4(1.0f);
    if (std::abs(glm::determinant(glm::mat3(parent))) < 1.0e-12f)
    {
        return;
    }
    Transform& transform = entity.transform;
    const float localYaw =
        localYawFor(parent, yaw, !transform.hasMatrixOverride() && transform.scale.z < 0.0f);
    const glm::vec3 place = glm::vec3(glm::inverse(parent) * glm::vec4(position, 1.0f));
    if (transform.hasMatrixOverride())
    {
        const glm::mat4 before = transform.getLocalMatrix();
        glm::vec3 scale(glm::length(glm::vec3(before[0])), glm::length(glm::vec3(before[1])),
                        glm::length(glm::vec3(before[2])));
        if (glm::determinant(glm::mat3(before)) < 0.0f)
        {
            scale.x = -scale.x;  // it is a mirror image, and stays one
        }
        const glm::mat4 turned = glm::rotate(glm::translate(glm::mat4(1.0f), place), localYaw,
                                             glm::vec3(0.0f, 1.0f, 0.0f));
        transform.setLocalMatrix(glm::scale(turned, scale));
    }
    transform.position = place;
    transform.rotation = glm::vec3(0.0f, glm::degrees(localYaw), 0.0f);
}

/// True when physics moves the entity itself, so nothing else may.
bool isMovedByPhysics(const Entity& entity)
{
    const auto* body = entity.getComponent<RigidBody>();
    return body && body->isEnabled() && body->motionType == BodyMotionType::DYNAMIC;
}

} // namespace

bool MotionMatchingSystem::initialize(Engine& engine)
{
    m_scenes = &engine.getSceneManager();
    m_physics = &engine.getPhysicsWorld();
    m_staticBoxes = &engine.getStaticColliderBodies();
    m_jobs = &engine.getJobSystem();
    // Without a saved copy to restore, the animators must be handed back here.
    m_playbackGate.attach(engine.getEventBus(), [this](bool playing)
    {
        Scene* scene = m_scenes->getActiveScene();
        if (!playing && scene && MotionMatchingComponent::liveCount() > 0)
        {
            scene->forEachEntity([](Entity& entity)
            {
                if (auto* character = entity.getComponent<MotionMatchingComponent>())
                {
                    character->reset();
                }
            });
        }
    });
    return true;
}

void MotionMatchingSystem::shutdown()
{
    m_playbackGate.detach();
    m_scenes = nullptr;
    m_physics = nullptr;
    m_staticBoxes = nullptr;
    m_jobs = nullptr;
}

void MotionMatchingSystem::update(float deltaTime)
{
    if (MotionMatchingComponent::liveCount() == 0 || !m_scenes || !m_playbackGate.playing())
    {
        return;
    }
    Scene* scene = m_scenes->getActiveScene();
    if (!scene)
    {
        return;
    }
    // One pointer is all a std::function holds without allocating.
    struct Step
    {
        MotionMatchingSystem& system;
        float deltaTime;
    };
    Step frame{*this, deltaTime};
    scene->forEachEntity([&frame](Entity& entity)
    {
        if (auto* character = entity.getComponent<MotionMatchingComponent>())
        {
            frame.system.step(entity, *character, frame.deltaTime);
        }
    });
}

void MotionMatchingSystem::step(Entity& entity, MotionMatchingComponent& character, float deltaTime)
{
    if (!character.isEnabled() || !isActiveInScene(entity) || isMovedByPhysics(entity)
        || character.problem() != nullptr)
    {
        character.letGo();
        return;
    }
    const auto* ragdoll = entity.getComponent<RagdollComponent>();
    const RagdollPhase phase =
        ragdoll && ragdoll->isEnabled() ? ragdoll->getPhase() : RagdollPhase::ANIMATED;
    if (phase == RagdollPhase::LIMP)
    {
        character.interrupt();
        return;
    }
    const bool wasMatching = character.isMatching();
    if (!character.prepare(m_databases, *m_jobs))
    {
        return;
    }
    if (!wasMatching)
    {
        // Its meshes had boxes, as any fixed object does; they would stay
        // behind when it walks off.
        PhysicsSceneSync::removeStaticBoxes(entity, *m_physics, *m_staticBoxes);
    }
    character.showPose();
    const auto& animator = *entity.getComponent<SkeletonAnimator>();
    if (animator.isPaused() || !animator.isEnabled() || m_physics->isPaused() || deltaTime <= 0.0f)
    {
        return;
    }

    const glm::mat4& world = entity.getWorldMatrix();
    const glm::vec3 position(world[3]);
    const float scale = glm::length(glm::vec3(world[1]));
    if (scale < 1.0e-4f)
    {
        return;
    }
    keepStandingHeight(entity, character, position);
    const auto move =
        character.advance(deltaTime, position, yawOf(world), scale, phase == RagdollPhase::ANIMATED);
    if (phase != RagdollPhase::ANIMATED)
    {
        return;  // the ragdoll has the entity
    }
    glm::vec3 next = position + glm::vec3(move.travel.x, 0.0f, move.travel.y);
    if (character.standingHeight)
    {
        const glm::vec3 above = next + glm::vec3(0.0f, STEP_UP - *character.standingHeight, 0.0f);
        if (const auto ground = findGround(*m_physics, above, STEP_UP + STEP_DOWN, &entity))
        {
            const float climb = ground->height + *character.standingHeight - next.y;
            // On a slope it goes up or down with the slope, however steep.
            const glm::vec3& normal = ground->normal;
            const float slope = std::abs(normal.x * move.travel.x + normal.z * move.travel.y)
                              / std::max(std::abs(normal.y), 0.05f);
            const float most = CLIMB_SPEED * deltaTime + slope;
            next.y += std::clamp(climb, -most, most);
        }
    }
    standAt(entity, next, move.yaw);
}

void MotionMatchingSystem::keepStandingHeight(const Entity& entity,
                                              MotionMatchingComponent& character,
                                              const glm::vec3& position) const
{
    if (character.standingHeight || !m_physics->isInitialized())
    {
        return;
    }
    const auto ground = findGround(*m_physics, position + glm::vec3(0.0f, STEP_UP, 0.0f),
                                   STEP_UP + STEP_DOWN, &entity);
    if (ground)
    {
        character.standingHeight = position.y - ground->height;
    }
}

MotionMatchingComponent* MotionMatchingSystem::findCharacter(std::uint32_t entityId) const
{
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    Entity* entity = scene && entityId != 0 ? scene->findEntityById(entityId) : nullptr;
    return entity ? entity->getComponent<MotionMatchingComponent>() : nullptr;
}

bool MotionMatchingSystem::walk(std::uint32_t entityId, const glm::vec2& worldDirection, float speed)
{
    MotionMatchingComponent* character = findCharacter(entityId);
    if (character)
    {
        character->walk(worldDirection, speed);
    }
    return character != nullptr;
}

bool MotionMatchingSystem::followRoute(std::uint32_t entityId)
{
    MotionMatchingComponent* character = findCharacter(entityId);
    if (character)
    {
        character->followRoute();
    }
    return character != nullptr;
}

} // namespace Vestige
