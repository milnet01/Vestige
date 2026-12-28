// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file footstep_system.cpp
/// @brief AX4 S6 — footstep + landing emission implementation. The § marks are
///        sections of docs/phases/phase_10_procedural_audio_design.md.
#include "systems/footstep_system.h"

#include "audio/audio_engine.h"
#include "core/engine.h"
#include "core/first_person_controller.h"
#include "core/system_events.h"
#include "core/system_registry.h"
#include "physics/ground_probe.h"
#include "physics/physics_character_controller.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/audio_system.h"
#include "systems/character_system.h"

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

// --- Cadence / landing tuning ---------------------------------------------
// Non-curve constants (the speed→loudness/pitch curves live in the Formula
// Workbench, §9). TODO: revisit via Formula Workbench.
constexpr float kMinFootstepSpeedMps = 0.5f;   ///< Below this = standing; no walk steps.
constexpr float kStrideBaseMeters    = 0.85f;  ///< Walk stride at the speed floor.
constexpr float kStridePerSpeed      = 0.18f;  ///< Extra metres of stride per m/s.
constexpr float kLandingMinSpeedMps  = 1.5f;   ///< Descent below this = a soft step-down.
constexpr float kLandingEnvelopeScale = 1.3f;  ///< Landing rings longer than a step.
constexpr float kInPlaceStepSpeedMps  = 1.2f;  ///< A step of a clip that walks on the spot.
constexpr float kGroundProbeAbove     = 0.5f;  ///< Metres above a character's origin to look
constexpr float kGroundProbeReach     = 1.5f;  ///< down from, and how far, for its surface.

}  // namespace

float strideLengthMeters(float horizontalSpeedMps)
{
    const float s = std::max(0.0f, horizontalSpeedMps);
    return kStrideBaseMeters + kStridePerSpeed * s;
}

bool landingTriggered(bool wasOnGround, bool onGround, float descentSpeedMps)
{
    return onGround && !wasOnGround && descentSpeedMps > kLandingMinSpeedMps;
}

bool StrideAccumulator::tick(float horizontalSpeedMps, float dt)
{
    if (horizontalSpeedMps < kMinFootstepSpeedMps)
    {
        m_distance = 0.0f;   // don't bank distance while standing still
        return false;
    }
    m_distance += horizontalSpeedMps * dt;
    const float stride = strideLengthMeters(horizontalSpeedMps);
    if (m_distance >= stride)
    {
        m_distance -= stride;   // carry the remainder → steady cadence
        return true;
    }
    return false;
}

std::optional<ClipFootstep> footstepOf(const AnimationClipEvent& event, const PhysicsWorld& world,
                                       Scene* scene)
{
    constexpr std::string_view PREFIX = "footstep";
    if (event.name.substr(0, PREFIX.size()) != PREFIX)
    {
        return std::nullopt;
    }
    ClipFootstep step;
    step.position = event.position;
    step.speed = event.speed < kMinFootstepSpeedMps ? kInPlaceStepSpeedMps : event.speed;
    if (world.isInitialized())
    {
        const Entity* walker = scene ? scene->findEntityById(event.entityId) : nullptr;
        const auto ground = findGround(world, event.position + glm::vec3(0.0f, kGroundProbeAbove, 0.0f),
                                       kGroundProbeReach, walker);
        if (ground)
        {
            step.surface = world.getSurfaceMaterial(ground->body);
        }
    }
    return step;
}

bool FootstepSystem::initialize(Engine& engine)
{
    SystemRegistry& reg = engine.getSystemRegistry();
    if (CharacterSystem* charSys = reg.getSystem<CharacterSystem>())
    {
        m_controller = &charSys->getPhysicsCharController();
    }
    if (AudioSystem* audioSys = reg.getSystem<AudioSystem>())
    {
        m_audio = &audioSys->getAudioEngine();
    }
    m_world = &engine.getPhysicsWorld();
    m_scenes = &engine.getSceneManager();
    m_bus = &engine.getEventBus();
    m_clipEventSub = m_bus->subscribe<AnimationClipEvent>(
        [this](const AnimationClipEvent& event) { onClipEvent(event); });
    m_playbackGate.attach(engine.getEventBus(),
        [this](bool)
        {
            // Walking in the editor must not bank steps for the next PLAY.
            resetCadence();
        });
    return true;
}

void FootstepSystem::setWalker(const FirstPersonController* walker)
{
    m_walker = walker;
    resetCadence();
}

void FootstepSystem::resetCadence()
{
    m_stride.reset();
    m_airborneDownSpeed = 0.0f;
    m_wasOnGround = true;
}

void FootstepSystem::shutdown()
{
    m_playbackGate.detach();
    if (m_bus != nullptr && m_clipEventSub != 0)
    {
        m_bus->unsubscribe(m_clipEventSub);
    }
    m_clipEventSub = 0;
    m_bus = nullptr;
    m_audio = nullptr;
    m_controller = nullptr;
    m_walker = nullptr;
    m_world = nullptr;
    m_scenes = nullptr;
}

std::optional<FootstepSystem::PlayerMotion> FootstepSystem::playerMotion() const
{
    if (m_walker != nullptr)
    {
        if (!m_walker->isWalkMode())
        {
            return std::nullopt;
        }
        return PlayerMotion{m_walker->getLinearVelocity(), m_walker->getFeetPosition(),
                            m_walker->isOnGround()};
    }
    if (m_controller == nullptr || !m_controller->isInitialized())
    {
        return std::nullopt;
    }
    return PlayerMotion{m_controller->getLinearVelocity(), m_controller->getPosition(),
                        m_controller->isOnGround()};
}

std::optional<SurfaceMaterial> FootstepSystem::surfaceUnder(const glm::vec3& feet) const
{
    if (m_walker == nullptr)
    {
        const JPH::BodyID ground = m_controller->getGroundBodyId();
        if (!ground.IsInvalid() && ground == m_world->getStandInGround())
        {
            // It may be the floor at the same height that they stand on.
            if (const auto real = findGround(*m_world, feet + glm::vec3(0.0f, kGroundProbeAbove, 0.0f),
                                             kGroundProbeReach, nullptr))
            {
                return m_world->getSurfaceMaterial(real->body);
            }
        }
        // Invalid / removed ground reads as Default.
        return m_world->getSurfaceMaterial(ground);
    }
    if (!m_world->isInitialized())
    {
        return SurfaceMaterial::Default;
    }
    if (const auto ground = findGround(*m_world, feet + glm::vec3(0.0f, kGroundProbeAbove, 0.0f),
                                       kGroundProbeReach, nullptr))
    {
        return m_world->getSurfaceMaterial(ground->body);
    }
    // The default walker's floor of last resort is world Y = 0, which has no
    // body (FirstPersonController::flyModeFloorY). Any higher is thin air.
    if (feet.y <= kGroundProbeReach - kGroundProbeAbove)
    {
        return SurfaceMaterial::Default;
    }
    return std::nullopt;
}

void FootstepSystem::emitStep(const glm::vec3& feet, float speedMps, float envelopeScale)
{
    if (const auto surface = surfaceUnder(feet))
    {
        // Above the knocks of the world, so a pile of falling boxes does not
        // leave the player walking in silence.
        m_audio->playSynth(*surface, speedMps, feet, envelopeScale, AudioBus::Sfx,
                           SoundPriority::High);
    }
}

void FootstepSystem::onClipEvent(const AnimationClipEvent& event)
{
    if (!m_playbackGate.playing() || m_audio == nullptr || !m_audio->isAvailable())
    {
        return;
    }
    if (glm::distance(event.position, m_audio->getListenerPosition())
        > AudioEngine::ONE_SHOT_HEARING_DISTANCE)
    {
        return;  // it would only take a voice from a sound that is heard
    }
    if (const auto step = footstepOf(event, *m_world, m_scenes->getActiveScene()))
    {
        m_audio->playSynth(step->surface, step->speed, step->position, 1.0f, AudioBus::Sfx,
                           SoundPriority::Low);
    }
}

void FootstepSystem::update(float deltaTime)
{
    if (!m_playbackGate.playing())
    {
        return;  // EDIT mode: the scene is silent.
    }
    if (m_audio == nullptr || !m_audio->isAvailable())
    {
        return;
    }
    const std::optional<PlayerMotion> motion = playerMotion();
    if (!motion)
    {
        resetCadence();
        return;
    }

    const glm::vec3 vel = motion->velocity;
    const float horizSpeed = std::sqrt(vel.x * vel.x + vel.z * vel.z);
    const bool onGround = motion->onGround;

    if (landingTriggered(m_wasOnGround, onGround, m_airborneDownSpeed))
    {
        // A hard landing is one louder strike, not a walk step: energy from the
        // descent speed, a slightly longer ring (§7 step 4-5). Reset the walk
        // cadence so the first stride after landing starts fresh.
        emitStep(motion->feet, m_airborneDownSpeed, kLandingEnvelopeScale);
        m_stride.reset();
    }
    else if (onGround && m_stride.tick(horizSpeed, deltaTime))
    {
        emitStep(motion->feet, horizSpeed, 1.0f);   // footstep envelopeScale = 1.0 (§7 step 5)
    }

    // Track descent for the next landing; cleared once grounded. Read AFTER the
    // landing check so the landing frame still sees the airborne peak.
    m_airborneDownSpeed = onGround ? 0.0f : std::max(m_airborneDownSpeed, -vel.y);
    m_wasOnGround = onGround;
}

} // namespace Vestige
