// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skeleton.cpp
/// @brief Skeleton implementation.
#include "animation/skeleton.h"

#include <cassert>
#include <cmath>
#include <vector>

namespace Vestige
{

int Skeleton::getJointCount() const
{
    return static_cast<int>(m_joints.size());
}

int Skeleton::findJoint(const std::string& name) const
{
    for (int i = 0; i < static_cast<int>(m_joints.size()); ++i)
    {
        if (m_joints[static_cast<size_t>(i)].name == name)
        {
            return i;
        }
    }
    return -1;
}

// AUDIT A1 — DFS pre-order build. glTF does not require skin.joints to be
// listed parent-before-child; computeBoneMatrices used to assume that
// ordering and produced silent corruption when an exporter wrote a leaf
// before its parent. m_updateOrder makes the iteration order explicit and
// independent of the storage order in m_joints.
void Skeleton::buildUpdateOrder()
{
    const int n = static_cast<int>(m_joints.size());
    m_updateOrder.clear();
    m_updateOrder.reserve(static_cast<size_t>(n));

    if (n == 0)
    {
        return;
    }

    std::vector<std::vector<int>> children(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
    {
        const int p = m_joints[static_cast<size_t>(i)].parentIndex;
        if (p >= 0 && p < n)
        {
            children[static_cast<size_t>(p)].push_back(i);
        }
    }

    std::vector<char> visited(static_cast<size_t>(n), 0);
    std::vector<int> stack;
    stack.reserve(static_cast<size_t>(n));

    for (int root : m_rootJoints)
    {
        if (root < 0 || root >= n)
        {
            continue;
        }
        stack.push_back(root);
        while (!stack.empty())
        {
            const int j = stack.back();
            stack.pop_back();
            if (visited[static_cast<size_t>(j)])
            {
                continue;  // Cycle / multi-parent — skip the duplicate.
            }
            visited[static_cast<size_t>(j)] = 1;
            m_updateOrder.push_back(j);
            const auto& kids = children[static_cast<size_t>(j)];
            for (auto it = kids.rbegin(); it != kids.rend(); ++it)
            {
                stack.push_back(*it);
            }
        }
    }

    // Defensive: any joint not reachable from a root (orphan parent index
    // out of range, or cycle) appended at the tail in storage order so the
    // caller still iterates every joint exactly once.
    for (int i = 0; i < n; ++i)
    {
        if (!visited[static_cast<size_t>(i)])
        {
            m_updateOrder.push_back(i);
        }
    }

#ifndef NDEBUG
    // Invariant: parent's position in m_updateOrder < its own position.
    std::vector<int> position(static_cast<size_t>(n), -1);
    for (size_t k = 0; k < m_updateOrder.size(); ++k)
    {
        position[static_cast<size_t>(m_updateOrder[k])] = static_cast<int>(k);
    }
    for (int i = 0; i < n; ++i)
    {
        const int p = m_joints[static_cast<size_t>(i)].parentIndex;
        if (p >= 0 && p < n)
        {
            assert(position[static_cast<size_t>(p)]
                 < position[static_cast<size_t>(i)]
                 && "Skeleton::buildUpdateOrder: parent must precede child");
        }
    }
#endif
}

void decomposeJointTransform(const glm::mat4& transform, glm::vec3& translation,
                             glm::quat& rotation, glm::vec3& scale)
{
    translation = glm::vec3(transform[3]);
    const glm::vec3 axisX(transform[0]);
    const glm::vec3 axisY(transform[1]);
    const glm::vec3 axisZ(transform[2]);
    scale = glm::vec3(glm::length(axisX), glm::length(axisY), glm::length(axisZ));
    if (glm::dot(glm::cross(axisX, axisY), axisZ) < 0.0f)
    {
        scale.x = -scale.x;
    }

    // An axis scaled to nothing (a joint shrunk to hide it) has no direction of
    // its own: the other two give it. With two such axes there is no turn left.
    constexpr float LEAST_SCALE = 1e-8f;
    glm::mat3 turn(1.0f);
    int flatAxis = -1;
    int flatCount = 0;
    for (int i = 0; i < 3; ++i)
    {
        if (std::abs(scale[i]) > LEAST_SCALE)
        {
            turn[i] = glm::vec3(transform[i]) / scale[i];
        }
        else
        {
            flatAxis = i;
            ++flatCount;
        }
    }
    if (flatCount == 1)
    {
        turn[flatAxis] = glm::cross(turn[(flatAxis + 1) % 3], turn[(flatAxis + 2) % 3]);
    }
    rotation = flatCount <= 1 ? glm::normalize(glm::quat_cast(turn))
                              : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
}

glm::quat jointRotation(const glm::mat4& transform)
{
    glm::vec3 translation;
    glm::quat rotation;
    glm::vec3 scale;
    decomposeJointTransform(transform, translation, rotation, scale);
    return rotation;
}

} // namespace Vestige
