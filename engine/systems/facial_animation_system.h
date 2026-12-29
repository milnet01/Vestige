// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_system.h
/// @brief Domain system that drives faces: expressions, eyes and lip sync.
#pragma once

#include "animation/lip_sync_component.h"
#include "core/i_system.h"
#include "core/scene_playback_gate.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

class AudioSystem;
class Entity;
class FacialAnimationComponent;
class Mesh;
class SkeletonAnimator;

/// @brief Each frame, writes the blend-shape weights of every entity with a
///        FacialAnimationComponent, and of its LipSyncComponent if it has one.
///
/// While the game runs the face lives: it blinks, looks, speaks. While the
/// editor is in EDIT mode it holds its expression, so an author sees what they
/// choose, and nothing else moves.
class FacialAnimationSystem : public ISystem
{
public:
    FacialAnimationSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief PostCamera, and registered after AudioSystem: gaze reads the
    ///        camera, and lip sync the sound's position, of this frame. The
    ///        animators have posed by then; the renderer reads the weights later.
    UpdatePhase getUpdatePhase() const override { return UpdatePhase::PostCamera; }

private:
    /// @brief A face written to in a frame.
    struct DrivenFace
    {
        std::uint32_t animatorEntity;  ///< Id of the entity whose animator holds the weights.
        std::weak_ptr<Mesh> mesh;
    };

    /// @brief Gives each face driven last frame but not in this one, because
    ///        its component went or was switched off, its model's own look back.
    void releaseFaces(Scene& scene);

    void driveFace(Scene& scene, Entity& entity, FacialAnimationComponent& face, float deltaTime);

    /// @brief Finds the meshes at or below @a root that show the same face as
    ///        face.m_mesh, and which of its shapes each has.
    /// @param skeleton The animator that holds the weights of all of them.
    static void findFollowers(Entity& root, const SkeletonAnimator& skeleton,
                              FacialAnimationComponent& face);

    /// @brief Gives the followers the face's weights.
    void driveFollowers(SkeletonAnimator& skeleton, const FacialAnimationComponent& face);

    /// @brief Aims the eyes at the component's gaze target.
    /// @param faceMesh The entity that draws the face.
    void aimEyes(Scene& scene, const Entity& entity, const Entity& faceMesh,
                 const SkeletonAnimator& skeleton, FacialAnimationComponent& face) const;

    /// @brief Moves the lips. @return The expression the speech asks for, if any.
    std::optional<Emotion> driveMouth(Entity& entity, LipSyncComponent& lips,
                                      FacialAnimator& face, float deltaTime);

    /// @brief Loads the component's track when its path is new.
    void ensureTrack(LipSyncComponent& lips) const;

    /// @brief Track mode: at the sound's position, or on the track's own clock.
    std::optional<Emotion> playTrack(Entity& entity, LipSyncComponent& lips, float deltaTime);

    /// @brief Loudness mode: analyses the sound just before its position.
    void followLoudness(Entity& entity, LipSyncComponent& lips, float deltaTime);

    /// @brief Starts decoding @a clipPath on a worker unless it already was.
    void requestSamples(LipSyncComponent& lips, const std::string& clipPath);

    static inline const std::string m_name = "Facial Animation";

    /// Samples analysed per frame in loudness mode: twice the analyzer's FFT
    /// block, 23 ms at 44.1 kHz.
    static constexpr size_t LOUDNESS_WINDOW = 1024;

    ScenePlaybackGate m_playbackGate;
    Engine* m_engine = nullptr;
    AudioSystem* m_audio = nullptr;
    std::vector<DrivenFace> m_driven;      ///< This frame's faces.
    std::vector<DrivenFace> m_wasDriven;   ///< Last frame's.
    std::array<float, LOUDNESS_WINDOW> m_window{};
};

} // namespace Vestige
