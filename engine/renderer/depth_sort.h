// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file depth_sort.h
/// @brief Stable far-to-near ordering of particles by view depth.
///
/// A radix sort: its cost grows in step with the particle count, where a
/// comparison sort of a full emitter costs several milliseconds a frame. It
/// is stable, so particles at the same depth keep their order from frame to
/// frame and do not flicker.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace Vestige
{

/// @brief One particle to order: its depth as a sortable number, and which
///        particle it is.
struct DepthSortEntry
{
    uint32_t key;
    uint32_t index;
};

/// @brief Turns a view-space z into a number that sorts the same way. View
///        space looks down -z, so the farthest particle gets the smallest.
///        A z that is not a number counts as farthest.
inline uint32_t depthSortKey(float viewZ)
{
    if (std::isnan(viewZ))
    {
        return 0;
    }
    viewZ += 0.0f;  // -0 becomes +0, so the two are equal here as well.
    uint32_t bits = 0;
    std::memcpy(&bits, &viewZ, sizeof(bits));
    // Read as integers, positive floats already sort in order, but negative
    // ones sort backwards and above them. Setting the sign bit lifts the
    // positive ones; flipping every bit turns the negative ones round.
    constexpr uint32_t signBit = 0x80000000u;
    return (bits & signBit) != 0 ? ~bits : bits | signBit;
}

/// @brief Sorts @p entries by key, smallest first; equal keys keep their order.
/// @param scratch Working memory, kept by the caller so that a sort no larger
///        than an earlier one allocates nothing.
inline void sortByDepthKey(std::vector<DepthSortEntry>& entries,
                           std::vector<DepthSortEntry>& scratch)
{
    // Three passes of 11, 11 and 10 bits cover the 32-bit key.
    constexpr size_t passes = 3;
    constexpr uint32_t bitsPerPass = 11;
    constexpr size_t buckets = size_t{1} << bitsPerPass;
    constexpr uint32_t mask = static_cast<uint32_t>(buckets - 1);

    std::array<std::array<uint32_t, buckets>, passes> counts{};
    for (const DepthSortEntry& e : entries)
    {
        ++counts[0][e.key & mask];
        ++counts[1][(e.key >> bitsPerPass) & mask];
        ++counts[2][e.key >> (2 * bitsPerPass)];
    }

    scratch.resize(entries.size());
    for (size_t pass = 0; pass < passes; ++pass)
    {
        const uint32_t shift = static_cast<uint32_t>(pass) * bitsPerPass;
        uint32_t next = 0;
        for (uint32_t& count : counts[pass])
        {
            const uint32_t here = count;
            count = next;  // From here on: where this bucket's next entry goes.
            next += here;
        }
        for (const DepthSortEntry& e : entries)
        {
            scratch[counts[pass][(e.key >> shift) & mask]++] = e;
        }
        entries.swap(scratch);
    }
}

} // namespace Vestige
