// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file alloc_counter.h
/// @brief Counts heap allocations made on the calling thread, so a test can
///        prove a per-frame path allocates nothing after warm-up.
#pragma once

#include <cstddef>

namespace Vestige::Test
{

/// @brief While alive, counts the heap allocations the calling thread makes.
///        Other threads are not counted. Do not nest two counters on one thread.
///
/// What is counted depends on the build:
///   - With a sanitizer (ASan, TSan, MSan), the count comes from the
///     sanitizer's allocation hook, so its own new/delete checks stay on.
///     Every heap allocation counts: each form of `new`, and malloc, calloc
///     and realloc.
///   - Otherwise alloc_counter.cpp replaces the global `operator new` and
///     `operator delete` in all their forms (array, nothrow, aligned). Every
///     form of `new` counts; direct malloc/calloc/realloc calls do not.
///
/// If the sanitizer hook cannot be installed the constructor aborts, so a
/// broken counter cannot pass a test by reading 0.
class AllocationCounter
{
public:
    AllocationCounter();
    ~AllocationCounter();
    AllocationCounter(const AllocationCounter&) = delete;
    AllocationCounter& operator=(const AllocationCounter&) = delete;

    /// @brief Allocations counted since construction.
    std::size_t count() const;
};

}  // namespace Vestige::Test
