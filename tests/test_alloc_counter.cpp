// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_alloc_counter.cpp
/// @brief Self-test of AllocationCounter: a known allocation registers, so a
///        "0 allocations" result elsewhere means something.
#include "alloc_counter.h"

#include <gtest/gtest.h>

#include <new>

namespace
{
// Called through a volatile pointer, and the result stored to a volatile
// sink, so the compiler cannot drop the allocations under test.
void* (*volatile g_plainNew)(std::size_t) = &::operator new;
void* (*volatile g_arrayNew)(std::size_t) = &::operator new[];
void* volatile g_sink = nullptr;

struct alignas(64) OverAligned
{
    float values[16];
};
}  // namespace

TEST(AllocationCounter, CountsPlainAndArrayNew)
{
    Vestige::Test::AllocationCounter allocations;
    void* plain = g_plainNew(64);
    void* array = g_arrayNew(64);
    g_sink = plain;
    g_sink = array;
    const std::size_t counted = allocations.count();
    ::operator delete(plain);
    ::operator delete[](array);
    EXPECT_GE(counted, 2u);
}

TEST(AllocationCounter, CountsAlignedNew)
{
    Vestige::Test::AllocationCounter allocations;
    auto* aligned = new OverAligned[2];  // the aligned operator new[]
    g_sink = aligned;
    const std::size_t counted = allocations.count();
    delete[] aligned;
    EXPECT_GE(counted, 1u);
}

TEST(AllocationCounter, StartsAtZeroAndStopsWhenDestroyed)
{
    {
        Vestige::Test::AllocationCounter allocations;
        EXPECT_EQ(allocations.count(), 0u);
    }
    void* outside = g_plainNew(16);  // after the counter: not counted, no crash
    ::operator delete(outside);
    Vestige::Test::AllocationCounter fresh;
    EXPECT_EQ(fresh.count(), 0u);
}
