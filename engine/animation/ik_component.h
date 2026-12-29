// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ik_component.h
/// @brief Component that bends part of a skeleton toward a target (two-bone or look-at IK).
#pragma once

#include "scene/component.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Vestige
{

class SkeletonAnimator;

/// @brief After the animator samples its pose, SkeletonAnimator calls apply() so this
///        component's solver can correct the joint rotations. The target is another entity
///        (targetEntityId) or, when that is 0, a fixed world position.
class IKComponent : public Component
{
public:
    enum class Mode : uint8_t
    {
        TWO_BONE,   ///< Arm or leg: startJoint -> midJoint -> endJoint reaches the target.
        LOOK_AT     ///< startJoint turns to face the target.
    };

    Mode mode = Mode::TWO_BONE;
    std::string startJoint;
    std::string midJoint;
    std::string endJoint;
    uint32_t targetEntityId = 0;
    glm::vec3 targetPosition{0.0f};  ///< World space; used when targetEntityId is 0.
    glm::vec3 poleVector{0.0f, 0.0f, 1.0f};  ///< Which way the middle joint points, in the entity's space.
    float maxAngleDeg = 90.0f;       ///< LOOK_AT clamp.
    float weight = 1.0f;

    /// @brief Corrects the animator's local joint rotations. Returns true if any changed.
    bool apply(SkeletonAnimator& animator) const;

    std::unique_ptr<Component> clone() const override;
};

} // namespace Vestige
