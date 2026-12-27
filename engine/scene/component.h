// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file component.h
/// @brief Base component class for the entity-component system.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

namespace Vestige
{

class Entity;

/// @brief Generates unique type IDs for component types at compile time.
class ComponentTypeId
{
public:
    template <typename T>
    static uint32_t get()
    {
        static uint32_t id = s_nextId++;
        return id;
    }

private:
    static std::atomic<uint32_t> s_nextId;
};

/// @brief Base class for all components attached to entities.
class Component
{
public:
    virtual ~Component() = default;

    /// @brief Called once per frame to update the component.
    /// @param deltaTime Time elapsed since last frame in seconds.
    virtual void update(float deltaTime);

    /// @brief Called instead of update() while the editor is in Edit mode.
    ///        Runs update() unless overridden; a component that must stand
    ///        still until the scene plays overrides it.
    virtual void updateInEditor(float deltaTime);

    /// @brief Called when the owner leaves its scene, or the scene stops being
    ///        the active one. The entity may live on: undo keeps a deleted one.
    ///        A component gives back here what it holds outside the entity,
    ///        such as a physics body, and gets it again once the entity is
    ///        updated in a scene.
    virtual void onLeaveScene() {}

    /// @brief Gets the entity that owns this component.
    Entity* getOwner() const;

    /// @brief Sets the entity that owns this component (called by Entity).
    void setOwner(Entity* owner);

    /// @brief Enables or disables this component.
    void setEnabled(bool isEnabled);

    /// @brief Checks if this component is enabled.
    bool isEnabled() const;

    /// @brief Creates a deep copy of this component (new instance, same data,
    ///        and switched off if this one is).
    ///
    /// Pure virtual — every concrete `Component` subclass must supply
    /// its own deep-copy. The contract exists because `Entity::clone()`
    /// iterates every owned component and calls this: a subclass that
    /// forgot to override would have been silently dropped from the
    /// duplicated entity (ROADMAP Phase 10.9 Slice 1 F2).
    ///
    /// GPU-owning subclasses (e.g. WaterSurfaceComponent,
    /// GPUParticleEmitter, ClothComponent) follow the existing
    /// convention of cloning configuration + CPU state only; the
    /// clone re-creates its GPU resources on first use or via an
    /// explicit `initialize()` call by the caller.
    virtual std::unique_ptr<Component> clone() const = 0;

protected:
    Entity* m_owner = nullptr;
    bool m_isEnabled = true;
};

} // namespace Vestige
