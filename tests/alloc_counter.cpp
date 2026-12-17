// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file alloc_counter.cpp
/// @brief AllocationCounter: a sanitizer allocation hook, or replaced global
///        operator new / delete when no sanitizer is built in.
#include "alloc_counter.h"

#include <cstdio>
#include <cstdlib>
#include <new>

// The sanitizer test mirrors lsan_guard.h. A sanitizer supplies its own
// operator new to check new/delete pairing; replacing it would switch those
// checks off for the whole test binary, so use its hook instead. MSVC's
// /fsanitize=address also defines __SANITIZE_ADDRESS__ and takes this path.
#if defined(__has_feature)
#  if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) \
      || __has_feature(memory_sanitizer)
#    define VESTIGE_ALLOC_COUNT_BY_HOOK 1
#  endif
#endif
#if !defined(VESTIGE_ALLOC_COUNT_BY_HOOK) \
    && (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__))
#  define VESTIGE_ALLOC_COUNT_BY_HOOK 1
#endif

#if !defined(VESTIGE_ALLOC_COUNT_BY_HOOK) && defined(_MSC_VER)
#  include <malloc.h>  // _aligned_malloc, _aligned_free
#endif

namespace
{
thread_local bool t_counting = false;
thread_local std::size_t t_count = 0;

void noteAllocation() noexcept
{
    if (t_counting)
    {
        ++t_count;
    }
}
}  // namespace

#if defined(VESTIGE_ALLOC_COUNT_BY_HOOK)

// Declared in clang's <sanitizer/allocator_interface.h>, which GCC does not
// ship; libasan, libtsan and libmsan all export it.
extern "C" int __sanitizer_install_malloc_and_free_hooks(
    void (*mallocHook)(const volatile void*, std::size_t),
    void (*freeHook)(const volatile void*));

namespace
{
void onMalloc(const volatile void* /*ptr*/, std::size_t /*size*/)
{
    noteAllocation();
}

void onFree(const volatile void* /*ptr*/)
{
}

void installHooksOnce()
{
    // 0 means the sanitizer refused the hook (its hook slots are full): every
    // count would read 0 and every allocation test would pass for nothing.
    static const int installed = __sanitizer_install_malloc_and_free_hooks(onMalloc, onFree);
    if (installed == 0)
    {
        std::fputs("AllocationCounter: the sanitizer refused the allocation hook\n", stderr);
        std::abort();
    }
}
}  // namespace

#else  // no sanitizer: replace the global allocation functions

namespace
{
void installHooksOnce()
{
}

void* countedMalloc(std::size_t size) noexcept
{
    noteAllocation();
    return std::malloc(size == 0 ? 1 : size);
}

void* countedAlignedMalloc(std::size_t size, std::align_val_t alignment) noexcept
{
    noteAllocation();
    std::size_t align = static_cast<std::size_t>(alignment);
    if (align < sizeof(void*))
    {
        align = sizeof(void*);
    }
#if defined(_MSC_VER)
    return _aligned_malloc(size == 0 ? 1 : size, align);
#else
    void* ptr = nullptr;
    return (posix_memalign(&ptr, align, size == 0 ? 1 : size) == 0) ? ptr : nullptr;
#endif
}

void alignedFree(void* ptr) noexcept
{
#if defined(_MSC_VER)
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

void* orThrow(void* ptr)
{
    if (ptr == nullptr)
    {
        throw std::bad_alloc();
    }
    return ptr;
}
}  // namespace

// --- Plain ---

void* operator new(std::size_t size)
{
    return orThrow(countedMalloc(size));
}

void* operator new[](std::size_t size)
{
    return orThrow(countedMalloc(size));
}

void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    return countedMalloc(size);
}

void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    return countedMalloc(size);
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t /*size*/) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t /*size*/) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, const std::nothrow_t& /*tag*/) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, const std::nothrow_t& /*tag*/) noexcept
{
    std::free(ptr);
}

// --- Aligned (over-aligned types) ---

void* operator new(std::size_t size, std::align_val_t alignment)
{
    return orThrow(countedAlignedMalloc(size, alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return orThrow(countedAlignedMalloc(size, alignment));
}

void* operator new(std::size_t size, std::align_val_t alignment,
                   const std::nothrow_t& /*tag*/) noexcept
{
    return countedAlignedMalloc(size, alignment);
}

void* operator new[](std::size_t size, std::align_val_t alignment,
                     const std::nothrow_t& /*tag*/) noexcept
{
    return countedAlignedMalloc(size, alignment);
}

void operator delete(void* ptr, std::align_val_t /*alignment*/) noexcept
{
    alignedFree(ptr);
}

void operator delete[](void* ptr, std::align_val_t /*alignment*/) noexcept
{
    alignedFree(ptr);
}

void operator delete(void* ptr, std::size_t /*size*/, std::align_val_t /*alignment*/) noexcept
{
    alignedFree(ptr);
}

void operator delete[](void* ptr, std::size_t /*size*/, std::align_val_t /*alignment*/) noexcept
{
    alignedFree(ptr);
}

void operator delete(void* ptr, std::align_val_t /*alignment*/,
                     const std::nothrow_t& /*tag*/) noexcept
{
    alignedFree(ptr);
}

void operator delete[](void* ptr, std::align_val_t /*alignment*/,
                       const std::nothrow_t& /*tag*/) noexcept
{
    alignedFree(ptr);
}

#endif

namespace Vestige::Test
{

AllocationCounter::AllocationCounter()
{
    installHooksOnce();
    t_count = 0;
    t_counting = true;
}

AllocationCounter::~AllocationCounter()
{
    t_counting = false;
}

std::size_t AllocationCounter::count() const
{
    return t_count;
}

}  // namespace Vestige::Test
