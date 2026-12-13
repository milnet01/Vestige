// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_doppler.h
/// @brief Phase 10 spatial audio — Doppler-shift pitch calculation for
///        fast-moving sources / listeners.
///
/// The pitch heard by a listener differs from the source pitch when
/// either endpoint has a velocity component along the source-listener
/// axis. Approaching endpoints raise the pitch; receding endpoints
/// lower it. The OpenAL 1.1 specification §3.5.2 formalises this as:
///
///     f' = f · (SS − DF · vLs) / (SS − DF · vSs)
///
/// where:
///   SS  = speed of sound (m/s, air ≈ 343.3 at 20 °C)
///   DF  = Doppler factor (global scale on the effect)
///   vLs = listener velocity projected onto the unit vector
///         pointing from source to listener
///   vSs = source velocity projected onto that same vector
///   vLs, vSs are each clamped from above to SS/DF (no lower clamp, as
///   in the spec) to keep the denominator and numerator positive when an
///   endpoint travels at or past the speed of sound. At the limit OpenAL
///   Soft plays pitch 0 or infinity; this function stops just short of
///   it and returns a tiny or large finite ratio.
///
/// The sign convention: a positive vLs means the listener is moving
/// *away* from the source (same direction as source→listener), which
/// — per the formula — *lowers* the pitch. Likewise a positive vSs
/// means the source is moving *toward* the listener, which *raises*
/// the pitch (denominator shrinks).
///
/// This module is pure-function. OpenAL evaluates the formula natively
/// for playback from the `AL_VELOCITY` set on the listener and on each
/// source; no engine code calls `computeDopplerPitchRatio`. It is the
/// reference the unit tests in `test_audio_doppler.cpp` check the
/// formula against.
///
/// Reference: OpenAL 1.1 Specification §3.5 ("Doppler Shift") and
/// OpenAL Soft Programmer's Guide §5.4. The formula is canonical
/// textbook — no coefficients to fit — so the engine-wide Formula
/// Workbench rule (author via fit + export) does not apply. See
/// CLAUDE.md rule 6.
#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>

namespace Vestige
{

/// @brief Doppler-shift tuning parameters.
///
/// Defaults match the OpenAL 1.1 specification defaults (speedOfSound
/// = 343.3 m/s, dopplerFactor = 1.0). Setting `dopplerFactor = 0.0`
/// disables the effect entirely — `computeDopplerPitchRatio` returns
/// 1.0 for any velocity pair.
struct DopplerParams
{
    /// Speed of sound, in engine units (meters) per second. Air at
    /// 20 °C ≈ 343.3 m/s; water ≈ 1480; underwater scenes may lower
    /// this to make the effect more pronounced at slow speeds.
    ///
    /// AUDIT Au2 — must be strictly positive. `AudioEngine::initialize`
    /// and `setSpeedOfSound` clamp to 1e-3 if a non-positive value
    /// reaches them, because `alSpeedOfSound(0)` is silently rejected
    /// by OpenAL and the formula divides by `(SS − DF·vSs)`.
    float speedOfSound = 343.3f;

    /// Global scale on the Doppler effect. 0.0 disables; 1.0 matches
    /// the canonical formula; >1.0 exaggerates (cinematic), <1.0
    /// attenuates (subtle).
    float dopplerFactor = 1.0f;
};

/// @brief Computes the pitch multiplier due to Doppler shift.
///
/// @param params Tuning parameters — speed of sound and factor.
/// @param sourcePosition World position of the emitter.
/// @param sourceVelocity Emitter velocity (m/s).
/// @param listenerPosition World position of the listener (typically
///        the active camera / player head).
/// @param listenerVelocity Listener velocity (m/s).
/// @returns A strictly positive ratio f' / f. Values > 1 raise pitch
///          (approach), < 1 lower it (recede), held within the float
///          range for extreme speeds. Returns 1.0 when
///          `dopplerFactor == 0`, when any input is not finite, when
///          source and listener are co-located (no well-defined axis),
///          or when both velocities are zero.
float computeDopplerPitchRatio(const DopplerParams& params,
                               const glm::vec3& sourcePosition,
                               const glm::vec3& sourceVelocity,
                               const glm::vec3& listenerPosition,
                               const glm::vec3& listenerVelocity);

/// @brief Limits for `deriveVelocity`.
struct VelocityDerivationLimits
{
    /// A position jump longer than this (metres) in one step is a teleport
    /// or a scene load, not motion: the velocity is zero.
    float teleportDistance = 25.0f;
    /// The derived speed is clamped to this (m/s), so a long frame or a
    /// fast fall cannot ask for an absurd pitch shift.
    float maxSpeed = 100.0f;
};

/// @brief Velocity (m/s) of something that moved from @a previous to
///        @a current over @a deltaTime seconds.
///
/// Returns zero for a non-positive @a deltaTime or a jump over
/// `limits.teleportDistance`, and clamps the speed to `limits.maxSpeed`.
/// The caller passes zero velocity itself for a first frame with no
/// previous position.
glm::vec3 deriveVelocity(const glm::vec3& previous, const glm::vec3& current,
                         float deltaTime,
                         const VelocityDerivationLimits& limits = {});

/// @brief Remembers each key's last position and turns the next one into a
///        velocity with `deriveVelocity`. A key seen for the first time
///        gets zero velocity (nothing to difference against).
class MotionVelocityTracker
{
public:
    glm::vec3 update(std::uint32_t key, const glm::vec3& position, float deltaTime,
                     const VelocityDerivationLimits& limits = {});

    /// @brief Forgets every key for which @a isGone returns true.
    void forgetGone(const std::function<bool(std::uint32_t)>& isGone);

    /// @brief Forgets one key (the next update reads as a first frame).
    void forget(std::uint32_t key) { m_last.erase(key); }

    std::size_t size() const { return m_last.size(); }

private:
    std::unordered_map<std::uint32_t, glm::vec3> m_last;
};

} // namespace Vestige
