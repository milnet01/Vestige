// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file animation_state_machine_component.h
/// @brief Component that runs an AnimationStateMachine on the entity's SkeletonAnimator.
#pragma once

#include "animation/animation_state_machine.h"
#include "scene/component.h"

#include <vector>

namespace Vestige
{

class SkeletonAnimator;

/// @brief Holds an animation state machine's states and transitions and steps it each
///        frame, driving the SkeletonAnimator on this entity (or its parent or a child).
///        The machine starts on the first frame an animator is found.
class AnimationStateMachineComponent : public Component
{
public:
    std::vector<AnimState> states;
    std::vector<AnimTransition> transitions;

    /// @brief The running machine (rebuilt by rebuild()).
    AnimationStateMachine& machine() { return m_machine; }
    const AnimationStateMachine& machine() const { return m_machine; }

    /// @brief Rebuilds the machine from states/transitions; it restarts on the next update.
    void rebuild();

    /// @brief Finds the animator this component drives: own entity, ancestors, then children.
    SkeletonAnimator* findAnimator() const;

    void update(float deltaTime) override;

    /// @brief Does nothing: the machine starts when the scene plays.
    void updateInEditor(float deltaTime) override;
    std::unique_ptr<Component> clone() const override;

private:
    AnimationStateMachine m_machine;
    bool m_built = false;
};

} // namespace Vestige
