// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file entity.cpp
/// @brief Entity implementation.
#include "scene/entity.h"

#include <utility>

namespace Vestige
{

uint32_t Entity::s_nextId = 1;

Entity::Entity(const std::string& name)
    : m_id(s_nextId++)
    , m_name(name)
    , m_parent(nullptr)
    , m_worldMatrix(1.0f)
    , m_isActive(true)
    , m_isVisible(true)
    , m_isLocked(false)
{
}

uint32_t Entity::getId() const
{
    return m_id;
}

void Entity::restoreId(uint32_t id)
{
    if (id == 0)
    {
        return;  // 0 means "no entity" everywhere ids are stored
    }
    m_id = id;
    if (id >= s_nextId)
    {
        s_nextId = id + 1;
    }
}

Entity::~Entity()
{
    // A component may look for another as it goes. It must find none, for some are
    // gone already, and so may the list be that it looks in.
    const auto children = std::move(m_children);
    const auto components = std::move(m_components);
    m_children.clear();
    m_components.clear();
}

void Entity::update(float deltaTime, const glm::mat4& parentWorldMatrix, bool isEditing)
{
    if (!m_isActive)
    {
        return;
    }

    // Compute world matrix from parent and local transform
    m_worldMatrix = parentWorldMatrix * transform.getLocalMatrix();

    // Update all components
    for (auto& [id, component] : m_components)
    {
        if (!component->isEnabled())
        {
            continue;
        }
        if (isEditing)
        {
            component->updateInEditor(deltaTime);
        }
        else
        {
            component->update(deltaTime);
        }
    }

    // Update children
    for (auto& child : m_children)
    {
        child->update(deltaTime, m_worldMatrix, isEditing);
    }
}

Entity* Entity::addChild(std::unique_ptr<Entity> child)
{
    child->m_parent = this;
    Entity* ptr = child.get();
    m_children.push_back(std::move(child));
    // cppcheck-suppress returnDanglingLifetime  ; ownership moved to m_children above; ptr remains valid through the container
    return ptr;
}

Entity* Entity::insertChild(std::unique_ptr<Entity> child, size_t index)
{
    child->m_parent = this;
    Entity* ptr = child.get();

    if (index >= m_children.size())
    {
        m_children.push_back(std::move(child));
    }
    else
    {
        m_children.insert(m_children.begin() + static_cast<ptrdiff_t>(index),
                          std::move(child));
    }

    // cppcheck-suppress returnDanglingLifetime  ; ownership moved to m_children above; ptr remains valid through the container
    return ptr;
}

const std::vector<std::unique_ptr<Entity>>& Entity::getChildren() const
{
    return m_children;
}

Entity* Entity::getParent() const
{
    return m_parent;
}

Entity* Entity::findChild(const std::string& name)
{
    for (auto& child : m_children)
    {
        if (child->m_name == name)
        {
            return child.get();
        }
    }
    return nullptr;
}

Entity* Entity::findDescendant(const std::string& name)
{
    for (auto& child : m_children)
    {
        if (child->m_name == name)
        {
            return child.get();
        }
        Entity* found = child->findDescendant(name);
        if (found)
        {
            return found;
        }
    }
    return nullptr;
}

glm::mat4 Entity::getWorldMatrix() const
{
    return m_worldMatrix;
}

glm::vec3 Entity::getWorldPosition() const
{
    return glm::vec3(m_worldMatrix[3]);
}

const std::string& Entity::getName() const
{
    return m_name;
}

void Entity::setName(const std::string& name)
{
    m_name = name;
}

std::unique_ptr<Entity> Entity::removeChild(Entity* child)
{
    for (auto it = m_children.begin(); it != m_children.end(); ++it)
    {
        if (it->get() == child)
        {
            std::unique_ptr<Entity> removed = std::move(*it);
            m_children.erase(it);
            removed->m_parent = nullptr;
            return removed;
        }
    }
    return nullptr;
}

void Entity::setActive(bool isActive)
{
    m_isActive = isActive;
}

bool Entity::isActive() const
{
    return m_isActive;
}

bool Entity::isActiveInScene() const
{
    const Entity* at = this;
    while (at && at->isActive())
    {
        at = at->getParent();
    }
    return at == nullptr;
}

bool Entity::isShownInScene() const
{
    const Entity* at = this;
    while (at && at->isActive() && at->isVisible())
    {
        at = at->getParent();
    }
    return at == nullptr;
}

std::unique_ptr<Component> Entity::takeComponent(uint32_t typeId)
{
    const auto it = m_components.find(typeId);
    if (it == m_components.end())
    {
        return nullptr;
    }
    it->second->onLeaveScene();
    std::unique_ptr<Component> component = std::move(it->second);
    m_components.erase(it);
    component->setOwner(nullptr);
    return component;
}

void Entity::putComponent(uint32_t typeId, std::unique_ptr<Component> component)
{
    if (component)
    {
        component->setOwner(this);
        m_components[typeId] = std::move(component);
    }
}

void Entity::leaveScene()
{
    for (auto& [id, component] : m_components)
    {
        component->onLeaveScene();
    }
}

void Entity::setVisible(bool visible)
{
    m_isVisible = visible;
}

bool Entity::isVisible() const
{
    return m_isVisible;
}

void Entity::setLocked(bool locked)
{
    m_isLocked = locked;
}

bool Entity::isLocked() const
{
    return m_isLocked;
}

void Entity::setTransient(bool isTransient)
{
    m_isTransient = isTransient;
}

bool Entity::isTransient() const
{
    return m_isTransient;
}

std::unique_ptr<Entity> Entity::clone() const
{
    auto copy = std::make_unique<Entity>(m_name);
    copy->transform = transform;
    copy->m_isActive = m_isActive;
    copy->m_isVisible = m_isVisible;
    copy->m_isLocked = m_isLocked;
    copy->m_isTransient = m_isTransient;

    // Clone all components — `Component::clone()` is pure virtual, so
    // every concrete subclass returns a valid deep copy.
    for (const auto& [typeId, comp] : m_components)
    {
        auto cloned = comp->clone();
        cloned->setOwner(copy.get());
        copy->m_components[typeId] = std::move(cloned);
    }

    // Recursively clone children
    for (const auto& child : m_children)
    {
        copy->addChild(child->clone());
    }

    return copy;
}

} // namespace Vestige
