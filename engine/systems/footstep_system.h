// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file footstep_system.h
/// @brief AX4 S6 — procedural footstep + landing audio for the player, and
///        footsteps for animated characters whose clips mark them. The physics
///        character's surface comes from its existing ground-contact body (no
///        raycast), the default walker's and an animated character's from a
///        ray cast only when a step sounds; the sound
///        is synthesised on the fly via AudioEngine::playSynth (the S5 play glue).
///        Design: docs/phases/phase_10_procedural_audio_design.md; the § marks
///        are its sections.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "physics/surface_material.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string>

namespace Vestige
{

struct AnimationClipEvent;
class AudioEngine;
class EventBus;
class FirstPersonController;
class PhysicsCharacterController;
class PhysicsWorld;
class SceneManager;

// ---------------------------------------------------------------------------
// Pure cadence logic — no engine deps, unit-tested in isolation
// ---------------------------------------------------------------------------

/// @brief Stride length in metres for a given horizontal speed. Strides
///        lengthen with speed (running), so cadence (= speed / stride)
///        rises but saturates rather than growing without bound. AX4 S6.
/// TODO: revisit via Formula Workbench (non-curve tuning constants).
float strideLengthMeters(float horizontalSpeedMps);

/// @brief True when the foot has just landed hard enough for a distinct
///        landing strike: airborne→grounded with descent speed above the
///        floor. A gentle step-down stays a normal step. AX4 S6.
/// TODO: revisit via Formula Workbench (landing-speed floor).
bool landingTriggered(bool wasOnGround, bool onGround, float descentSpeedMps);

/// @brief Distance-based stride accumulator. Pure: fed horizontal speed + dt,
///        returns true on the frame a footstep should fire. Distance-based so
///        cadence tracks speed naturally — walk vs run falls out, no separate
///        timers. AX4 S6.
struct StrideAccumulator
{
    /// @brief Advance one frame. Returns true exactly when a step fires; the
    ///        crossing remainder carries forward so cadence stays steady frame
    ///        to frame. Below the walk-speed floor the accumulator is bled to
    ///        zero so the next step after stopping doesn't fire instantly.
    bool tick(float horizontalSpeedMps, float dt);

    void reset() { m_distance = 0.0f; }

    float m_distance = 0.0f;   ///< Horizontal distance banked since last step (m).
};

/// @brief What an animated character's step sounds like, and where.
struct ClipFootstep
{
    SurfaceMaterial surface = SurfaceMaterial::Default;
    float speed = 0.0f;  ///< For the loudness and pitch curves (m/s).
    glm::vec3 position{0.0f};
};

/// @brief The step a clip event stands for: one whose name starts with
///        "footstep". Nothing for any other event.
/// @param scene Where to find whose step it is: its own bodies are not its
///        ground. May be null.
std::optional<ClipFootstep> footstepOf(const AnimationClipEvent& event, const PhysicsWorld& world,
                                       Scene* scene);

// ---------------------------------------------------------------------------
// The system
// ---------------------------------------------------------------------------

/// @brief Emits procedural footstep + landing sounds for the player, whichever
///        of the two controllers moves them (setWalker). Each frame it reads
///        the controller's ground state and speed, and when a step or landing
///        is due it looks up the surface material under the foot and plays a
///        synthesised strike via AudioEngine::playSynth.
///
/// It also plays a step for every "footstep" event an animation clip fires
/// (AnimationClipEvent), at the same loudness and through the same bus and
/// procedural-audio setting as the player's own, from where the character is.
/// It leaves out steps too far off to hear, and when sounds run short the
/// player's own steps go before a crowd's.
///
/// The physics character's surface is read from its existing ground contact
/// (`CharacterVirtual::GetGroundBodyID`), not a raycast.
class FootstepSystem : public ISystem
{
public:
    FootstepSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief The controller that moves the player: the default one, or null
    ///        for CharacterSystem's physics character. Not owned; must stay
    ///        valid until replaced or shutdown().
    void setWalker(const FirstPersonController* walker);

private:
    /// @brief What a step needs to know of the player this frame.
    struct PlayerMotion
    {
        glm::vec3 velocity{0.0f};
        glm::vec3 feet{0.0f};
        bool onGround = false;
    };

    /// @brief The motion of the controller in use; nothing when none is, or
    ///        while the player flies.
    std::optional<PlayerMotion> playerMotion() const;

    /// @brief Forgets the stride and fall in progress.
    void resetCadence();

    /// @brief The surface under the player's feet; nothing when there is none.
    std::optional<SurfaceMaterial> surfaceUnder(const glm::vec3& feet) const;

    /// @brief Synthesise + play one strike at the foot, with the surface under
    ///        the foot as the timbre and `speedMps` as the impact energy.
    void emitStep(const glm::vec3& feet, float speedMps, float envelopeScale);

    void onClipEvent(const AnimationClipEvent& event);

    static inline const std::string m_name = "Footstep";

    AudioEngine* m_audio = nullptr;
    PhysicsCharacterController* m_controller = nullptr;
    const FirstPersonController* m_walker = nullptr;  ///< See setWalker().
    PhysicsWorld* m_world = nullptr;
    SceneManager* m_scenes = nullptr;
    EventBus* m_bus = nullptr;
    std::uint32_t m_clipEventSub = 0;

    ScenePlaybackGate m_playbackGate;   ///< Silent while the editor is in EDIT mode.
    StrideAccumulator m_stride;
    bool m_wasOnGround = true;          ///< Ground state last frame (landing edge).
    float m_airborneDownSpeed = 0.0f;   ///< Peak descent speed while airborne (m/s).
};

} // namespace Vestige
