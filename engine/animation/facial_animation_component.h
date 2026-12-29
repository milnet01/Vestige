// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_component.h
/// @brief Component that gives a model with blend shapes an expression, blinks
///        and a gaze.
#pragma once

#include "animation/facial_animation.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

class Mesh;

/// @brief What a face does. Put it on a model's root entity (or on the face
///        mesh itself): FacialAnimationSystem finds the first mesh with blend
///        shapes at or below it and drives the ones with ARKit names.
///
/// The other meshes with blend shapes under it, such as teeth and a beard, take
/// the weight of every shape they share a name with.
class FacialAnimationComponent : public Component
{
public:
    enum class GazeMode : uint8_t
    {
        AHEAD,    ///< Eyes rest looking forward.
        CAMERA,   ///< Eyes follow the camera.
        ENTITY    ///< Eyes follow the entity named gazeTarget.
    };

    static constexpr float MIN_BLINK_WAIT = 0.3f;  ///< A blink itself takes about 0.2 s.

    FacialAnimationComponent() { ++s_liveCount; }
    ~FacialAnimationComponent() override { --s_liveCount; }

    Emotion expression = Emotion::NEUTRAL;
    float intensity = 1.0f;            ///< How strongly the expression shows, 0 to 1.
    float transitionSeconds = 0.5f;    ///< Time a change of expression takes.

    bool blink = true;
    float blinkMinSeconds = 2.0f;      ///< Shortest wait between blinks.
    float blinkMaxSeconds = 6.0f;      ///< Longest wait between blinks.
    bool eyeJitter = true;             ///< The tiny movements a living eye always makes.

    GazeMode gaze = GazeMode::AHEAD;
    /// Name of the entity to look at, for GazeMode::ENTITY; the first of that
    /// name counts. A name, because a scene file does not keep entity ids.
    std::string gazeTarget;
    /// Midpoint between the eyes in this entity's space, with the model in its
    /// rest pose. The model faces +Z, as glTF asks.
    glm::vec3 eyePosition{0.0f};
    /// Joint the eyes move with. Empty for a model whose head does not move on
    /// its own.
    std::string headJoint;

    /// @brief Copies the settings; the copy starts its face afresh.
    std::unique_ptr<Component> clone() const override;

    /// @brief The animator behind this face, for code that wants more than the
    ///        settings (a forced blink, say).
    FacialAnimator& animator() { return m_animator; }

    /// @brief Whether a mesh with blend shapes was found when last driven.
    bool hasFace() const { return !m_mesh.expired(); }

    /// @brief Number of these components alive in the process, so the system
    ///        can skip its scene walk when there are none.
    static int liveCount() { return s_liveCount; }

private:
    friend class FacialAnimationSystem;

    FacialAnimator m_animator;
    std::weak_ptr<Mesh> m_mesh;  ///< The mesh m_animator's shape names were read from.

    /// Another mesh of the model, whose shapes follow the face's.
    struct Follower
    {
        std::weak_ptr<Mesh> mesh;
        std::vector<std::pair<int, int>> shapes;  ///< Index in the face, and in this mesh.
    };
    std::vector<Follower> m_followers;

    static inline std::atomic<int> s_liveCount{0};
};

} // namespace Vestige
