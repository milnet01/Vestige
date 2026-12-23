// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file spsc_ring.h
/// @brief Lock-free hand-off of plain values from one thread to one other.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <type_traits>
#include <vector>

namespace Vestige
{

/// @brief A fixed-size queue with one producer thread and one consumer thread.
///
/// push() is for the producer only and pop() for the consumer only. Neither
/// locks, waits or allocates, so an audio callback may push. A full ring drops
/// what does not fit and says how much it took.
template <typename T>
class SpscRing
{
    static_assert(std::is_trivially_copyable_v<T>, "SpscRing copies raw values");

public:
    /// @param minCapacity Values it must hold; rounded up to a power of two.
    explicit SpscRing(std::size_t minCapacity)
    {
        std::size_t capacity = 1;
        while (capacity < minCapacity)
        {
            capacity *= 2;
        }
        m_items.resize(capacity);
    }

    /// @brief Producer: appends up to @a count values.
    /// @return How many fitted.
    std::size_t push(const T* items, std::size_t count) noexcept
    {
        const std::size_t written = m_written.load(std::memory_order_relaxed);
        // Acquire: the consumer has finished reading the slots it released.
        const std::size_t read = m_read.load(std::memory_order_acquire);
        const std::size_t accepted = std::min(count, m_items.size() - (written - read));
        for (std::size_t i = 0; i < accepted; ++i)
        {
            m_items[(written + i) & (m_items.size() - 1)] = items[i];
        }
        m_written.store(written + accepted, std::memory_order_release);
        return accepted;
    }

    /// @brief Consumer: takes up to @a maxCount of the oldest values.
    /// @return How many were taken.
    std::size_t pop(T* out, std::size_t maxCount) noexcept
    {
        const std::size_t read = m_read.load(std::memory_order_relaxed);
        // Acquire: the producer has finished writing the slots it published.
        const std::size_t written = m_written.load(std::memory_order_acquire);
        const std::size_t taken = std::min(maxCount, written - read);
        for (std::size_t i = 0; i < taken; ++i)
        {
            out[i] = m_items[(read + i) & (m_items.size() - 1)];
        }
        m_read.store(read + taken, std::memory_order_release);
        return taken;
    }

    std::size_t capacity() const noexcept { return m_items.size(); }

private:
    std::vector<T> m_items;
    // Running totals; they may wrap, and their difference stays right.
    std::atomic<std::size_t> m_written{0};
    std::atomic<std::size_t> m_read{0};
};

} // namespace Vestige
