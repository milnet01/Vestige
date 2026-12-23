// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file animation_event_system.h
/// @brief Publishes the events of animation clips on the event bus.
#pragma once

#include "animation/skeleton_animator.h"
#include "core/i_system.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class Entity;
class EventBus;
class SceneManager;

/// @brief Publishes an AnimationClipEvent, once, for each clip event the animators
///        passed in this frame. A character that lies limp fires none.
///
/// It runs after the systems that decide what an animator shows (motion
/// matching, ragdolls). A frame in which no event was passed costs one check.
class AnimationEventSystem : public ISystem
{
public:
    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

private:
    /// An event to publish. It holds its clip: a listener may remove the entity.
    struct Pending
    {
        std::uint32_t entityId = 0;
        PassedClipEvent passed;
        glm::vec3 position{0.0f};
        float speed = 0.0f;
    };

    void collect(Entity& entity);

    static inline const std::string m_name = "AnimationEvents";

    SceneManager* m_scenes = nullptr;
    EventBus* m_bus = nullptr;
    std::vector<Pending> m_pending;
};

} // namespace Vestige
