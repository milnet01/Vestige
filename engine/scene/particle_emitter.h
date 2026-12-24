// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file particle_emitter.h
/// @brief Particle emitter component with SoA data container and CPU simulation.
#pragma once

#include "accessibility/photosensitive_safety.h"
#include "scene/component.h"
#include "renderer/light.h"
#include "editor/widgets/animation_curve.h"
#include "editor/widgets/color_gradient.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Emitter configuration — all tweakable parameters for a particle system.
struct ParticleEmitterConfig
{
    // Emission
    float emissionRate = 10.0f;          ///< Particles spawned per second
    static constexpr float MAX_EMISSION_RATE = 100'000.0f;  ///< Largest rate a scene may ask for
    static constexpr float MIN_LIGHT_RANGE = 0.01f;         ///< Smallest light range a scene may ask for
    static constexpr int MAX_PARTICLES = 100'000;  ///< Largest pool a scene may ask for
    int maxParticles = 1000;             ///< Pool capacity
    bool looping = true;                 ///< Restart after duration
    float duration = 5.0f;              ///< System duration in seconds (if not looping)

    // Start properties (randomized between min and max)
    float startLifetimeMin = 1.0f;
    float startLifetimeMax = 3.0f;
    float startSpeedMin = 1.0f;
    float startSpeedMax = 3.0f;
    float startSizeMin = 0.1f;
    float startSizeMax = 0.5f;
    glm::vec4 startColor = {1.0f, 1.0f, 1.0f, 1.0f};

    // Forces
    glm::vec3 gravity = {0.0f, -9.81f, 0.0f};

    // Emission shape
    enum class Shape
    {
        POINT,
        SPHERE,
        CONE,
        BOX
    };
    Shape shape = Shape::POINT;
    float shapeRadius = 1.0f;            ///< Sphere/cone radius
    float shapeConeAngle = 25.0f;        ///< Half-angle in degrees
    glm::vec3 shapeBoxSize = {1.0f, 1.0f, 1.0f};

    static constexpr float MAX_SHAPE_SIZE = 10000.0f;  ///< Metres.

    /// @brief Keeps the shape sizes finite, not negative and no larger than
    ///        the spawn code can draw between (3D_E-1459).
    void clampShape();

    // Over-lifetime modifiers
    bool useColorOverLifetime = false;
    ColorGradient colorOverLifetime;      ///< RGBA gradient sampled by normalized age

    bool useSizeOverLifetime = false;
    AnimationCurve sizeOverLifetime;      ///< Multiplier on startSize (default: 1→0 fade-out)

    bool useSpeedOverLifetime = false;
    AnimationCurve speedOverLifetime;     ///< Multiplier on velocity magnitude

    // Rendering
    enum class BlendMode
    {
        ADDITIVE,
        ALPHA_BLEND
    };
    BlendMode blendMode = BlendMode::ADDITIVE;
    std::string texturePath;              ///< Optional particle texture

    // Light coupling (fire emitters create a co-located flickering point light)
    bool emitsLight = false;
    glm::vec3 lightColor = {1.0f, 0.6f, 0.2f};
    float lightRange = 5.0f;
    float lightIntensity = 1.0f;
    float flickerSpeed = 10.0f;
};

/// @brief SoA (Structure of Arrays) particle data container.
///
/// Uses swap-on-death compaction: when a particle dies, it is swapped with
/// the last live particle, keeping all live particles contiguous in memory.
struct ParticleData
{
    int count = 0;       ///< Number of live particles
    int maxCount = 0;    ///< Allocated capacity

    // SoA arrays — pre-allocated to maxCount
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> velocities;
    std::vector<glm::vec4> colors;
    std::vector<float> sizes;
    std::vector<float> startSizes;     ///< Initial size (for over-lifetime multiplier)
    std::vector<float> startSpeeds;    ///< Initial speed magnitude (for over-lifetime multiplier)
    std::vector<float> ages;
    std::vector<float> lifetimes;
    std::vector<float> normalizedAges;  ///< age / lifetime [0, 1] for rendering

    /// @brief Allocates all arrays to the given capacity. Live particles are
    ///        kept; those beyond the new capacity are dropped.
    void resize(int max);

    /// @brief Kills particle at index by swapping with the last live particle.
    void kill(int index);

    /// @brief Resets all particles.
    void clear();
};

/// @brief Entity component that manages a particle emitter and its simulation.
class ParticleEmitterComponent : public Component
{
public:
    ParticleEmitterComponent();

    /// @brief Per-frame simulation: spawn new particles, update existing, kill expired.
    /// @param deltaTime Frame time in seconds.
    void update(float deltaTime) override;

    /// @brief Creates a deep copy for entity duplication.
    std::unique_ptr<Component> clone() const override;

    /// @brief Gets the emitter configuration (for editor / serialization).
    ParticleEmitterConfig& getConfig();
    const ParticleEmitterConfig& getConfig() const;

    /// @brief Gets the live particle data (for rendering).
    const ParticleData& getData() const;

    /// @brief Resets the emitter: kills all particles and restarts the timer.
    void restart();

    /// @brief Pauses/resumes simulation.
    void setPaused(bool paused);
    bool isPaused() const;

    /// @brief Returns true if the emitter is currently active (playing and within duration).
    bool isPlaying() const;

    /// @brief Returns a coupled point light if emitsLight is enabled, or nullopt.
    /// The light flickers based on elapsed time.
    /// @param worldPos World-space position of the emitter.
    /// @param photosensitiveEnabled When true, the flicker's dominant
    ///        frequency is clamped through `clampStrobeHz` so a fire
    ///        emitter cannot strobe faster than the safe-mode ceiling.
    ///        The authored `flickerSpeed` in `ParticleEmitterConfig`
    ///        is preserved — only the effective frequency at draw
    ///        time is clamped, so disabling safe mode returns the
    ///        emitter to its authored character.
    /// @param limits Photosensitive caps to apply when
    ///        `photosensitiveEnabled` is true.
    std::optional<PointLight> getCoupledLight(
        const glm::vec3& worldPos,
        bool photosensitiveEnabled = false,
        const PhotosensitiveLimits& limits = {}) const;

private:
    void spawnParticle(const glm::mat4& worldMatrix);
    glm::vec3 generateSpawnOffset() const;
    glm::vec3 generateSpawnDirection() const;

    ParticleEmitterConfig m_config;
    ParticleData m_data;

    float m_emitAccumulator = 0.0f;   ///< Fractional particle accumulator
    float m_elapsedTime = 0.0f;       ///< Total time since start/restart
    bool m_paused = false;
};

} // namespace Vestige
