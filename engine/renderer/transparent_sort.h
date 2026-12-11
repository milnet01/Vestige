// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file transparent_sort.h
/// @brief Back-to-front draw order for blended items.
#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <vector>

namespace Vestige
{

/// @brief Sorts @p items so the one whose origin (`worldMatrix[3]`) is
///        farthest from @p camPos comes first.
template <typename Item>
void sortBackToFront(std::vector<Item>& items, const glm::vec3& camPos)
{
    std::sort(items.begin(), items.end(),
        [&camPos](const Item& a, const Item& b)
        {
            const glm::vec3 da = glm::vec3(a.worldMatrix[3]) - camPos;
            const glm::vec3 db = glm::vec3(b.worldMatrix[3]) - camPos;
            return glm::dot(da, da) > glm::dot(db, db);
        });
}

} // namespace Vestige
