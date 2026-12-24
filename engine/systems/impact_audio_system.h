// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file impact_audio_system.h
/// @brief AX4 S7 — procedural object-collision audio. Subscribes to the S3
///        `CollisionEvent` bus and synthesises a material-aware impact strike
///        per contact onset via AudioEngine::playSynth (the S5 play glue).
///        Design: docs/phases/phase_10_procedural_audio_design.md; the § marks
///        below are its sections.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "physics/surface_material.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class AudioEngine;
class EventBus;
struct CollisionEvent;

// ---------------------------------------------------------------------------
// Pure decision logic — no engine deps, unit-tested in isolation
// ---------------------------------------------------------------------------

/// @brief Loudness/timbre-dominance rank of a surface material when two bodies
///        strike. Higher = harder / brighter, so it wins the impact timbre.
///        Order (design §8): Metal > Stone > Glass > Wood > Dirt > Grass >
///        Sand > Cloth > Water > Default (untagged is the softest partner).
///        AX4 S7.
int materialHardnessRank(SurfaceMaterial material);

/// @brief The harder (higher-ranked) of two struck materials — the one whose
///        timbre dominates the impact sound. Ties keep `a`. AX4 S7.
SurfaceMaterial harderMaterial(SurfaceMaterial a, SurfaceMaterial b);

/// @brief What (if anything) an impact should sound like. `play == false`
///        means the collision stays silent (not an onset, sub-threshold, or a
///        suppressed untagged-vs-untagged contact).
struct ImpactDecision
{
    bool            play = false;
    SurfaceMaterial material = SurfaceMaterial::Default;
};

/// @brief Decide whether a collision event synthesises an impact, and with
///        which material. Pure — the whole S7 policy in one testable function:
///        - Exit events are silent (audio cares about the onset only).
///        - Below `kMinImpactSpeed` (collision_event.h) is inaudible → silent.
///        - Both bodies `Default` (untagged) → silent unless
///          `emitUntaggedCollisions` (else an unauthored scene full of untagged
///          boxes would thud on every contact — design §8, an explicit gate).
///        - Otherwise play the harder material's timbre.
/// AX4 S7.
ImpactDecision decideImpact(const CollisionEvent& event, bool emitUntaggedCollisions);

/// @brief The most impacts sounded in one frame; the quieter rest are not
///        heard. A strike takes up to about 0.2 ms to synthesise on the dev
///        hardware, so a pile landing at once would otherwise spend 6 ms of
///        the 16.7 ms frame filling all 32 voices. Among louder strikes in the
///        same instant a fifth is hard to make out.
inline constexpr std::size_t kMaxImpactsPerFrame = 4;

/// @brief One impact waiting for the frame's update.
struct PendingImpact
{
    SurfaceMaterial material = SurfaceMaterial::Default;
    float           approachSpeed = 0.0f;
    glm::vec3       point{0.0f};
    float           loudness = 0.0f;  ///< `AudioEngine::synthLoudnessAt`.
};

/// @brief Keeps the `maxCount` loudest impacts, loudest first; equally loud
///        ones keep their order, so a replay picks the same.
void keepLoudestImpacts(std::vector<PendingImpact>& impacts, std::size_t maxCount);

// ---------------------------------------------------------------------------
// The system
// ---------------------------------------------------------------------------

/// @brief Turns physics collisions into procedural impact sounds. It collects
///        the `CollisionEvent`s that should sound (published by PhysicsWorld's
///        main-thread contact drain, S3) and plays the frame's loudest
///        `kMaxImpactsPerFrame` in update(), which runs after the physics step
///        in the same frame.
class ImpactAudioSystem : public ISystem
{
public:
    ImpactAudioSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

private:
    /// @brief Bus callback: decide, and keep the impact for update(). The
    ///        untagged-collision gate is read live from
    ///        `AudioEngine::emitUntaggedCollisions()` — S9 wires that flag to
    ///        the `proceduralAudio.emitUntaggedCollisions` setting, so a single
    ///        source of truth drives both the decision here and the settings UI.
    void onCollision(const CollisionEvent& event);

    static inline const std::string m_name = "ImpactAudio";

    AudioEngine* m_audio = nullptr;
    EventBus*    m_bus = nullptr;
    ScenePlaybackGate m_playbackGate;       ///< Silent while the editor is in EDIT mode.
    std::uint32_t m_subId = 0;              ///< CollisionEvent subscription (0 = none).
    std::vector<PendingImpact> m_pending;   ///< This frame's impacts so far.
};

} // namespace Vestige
