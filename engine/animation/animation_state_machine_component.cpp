// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file animation_state_machine_component.cpp
/// @brief AnimationStateMachineComponent implementation.
#include "animation/animation_state_machine_component.h"

#include "animation/skeleton_animator.h"
#include "scene/entity.h"

#include <memory>

namespace Vestige
{

void AnimationStateMachineComponent::rebuild()
{
    m_machine = AnimationStateMachine();
    for (const AnimState& s : states)
    {
        m_machine.addState(s);
    }
    for (const AnimTransition& t : transitions)
    {
        m_machine.addTransition(t);
    }
    m_built = true;
}

SkeletonAnimator* AnimationStateMachineComponent::findAnimator() const
{
    for (Entity* e = getOwner(); e; e = e->getParent())
    {
        if (auto* a = e->getComponent<SkeletonAnimator>())
        {
            return a;
        }
    }
    if (Entity* owner = getOwner())
    {
        for (const auto& child : owner->getChildren())
        {
            if (auto* a = child->getComponent<SkeletonAnimator>())
            {
                return a;
            }
        }
    }
    return nullptr;
}

void AnimationStateMachineComponent::update(float deltaTime)
{
    if (states.empty())
    {
        return;
    }
    SkeletonAnimator* animator = findAnimator();
    if (!animator)
    {
        return;
    }
    if (animator->isDriven())
    {
        // Motion matching has the animator. Start over once it lets go: the
        // clip of the machine's state is no longer playing then.
        m_built = false;
        return;
    }
    if (!m_built)
    {
        rebuild();
    }
    if (!m_machine.isRunning())
    {
        m_machine.start(*animator);
    }
    m_machine.update(*animator, deltaTime);
}

void AnimationStateMachineComponent::updateInEditor(float /*deltaTime*/)
{
    // Starting would change the animator's clip, and a save would keep that.
}

std::unique_ptr<Component> AnimationStateMachineComponent::clone() const
{
    auto copy = std::make_unique<AnimationStateMachineComponent>();
    copy->states = states;
    copy->transitions = transitions;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
