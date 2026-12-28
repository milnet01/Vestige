// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file weld.h
/// @brief Finds the vertices of a mesh that stand for one point.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <type_traits>
#include <vector>

namespace Vestige
{

/// @brief For each of @a count items, the first item with the same key.
///
/// A mesh has several vertices at one point where the normal or the texture
/// breaks, and one for every triangle there when it is shaded flat.
/// @param keyOf Gives an item's key as a std::array of numbers. Keys are
///        compared by their bytes, so NaN is safe; add 0.0f to a number that
///        may be -0.
template <typename KeyOf>
std::vector<std::uint32_t> firstWithSameKey(std::size_t count, KeyOf keyOf)
{
    using Key = decltype(keyOf(std::size_t{0}));
    static_assert(std::is_trivially_copyable_v<Key>);
    const auto compare = [&keyOf](std::uint32_t a, std::uint32_t b)
    {
        const Key keyA = keyOf(a);
        const Key keyB = keyOf(b);
        return std::memcmp(&keyA, &keyB, sizeof(Key));
    };
    std::vector<std::uint32_t> order(count);
    std::iota(order.begin(), order.end(), std::uint32_t{0});
    std::sort(order.begin(), order.end(), [&compare](std::uint32_t a, std::uint32_t b)
    {
        const int difference = compare(a, b);
        return difference != 0 ? difference < 0 : a < b;
    });
    std::vector<std::uint32_t> first(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const bool same = i > 0 && compare(order[i - 1], order[i]) == 0;
        first[order[i]] = same ? first[order[i - 1]] : order[i];
    }
    return first;
}

} // namespace Vestige
