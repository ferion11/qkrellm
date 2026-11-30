// SPDX-License-Identifier: GPL-3.0-or-later
// Counts heap allocations made by the calling thread between start() and stop(), for the
// "no allocation on the steady-state path" invariant (AGENTS.md). Include in exactly ONE
// translation unit of a test executable linked with ENABLE_EXPORTS.
//
// It interposes the C allocator (malloc, calloc, realloc, memalign) rather than only C++
// operator new: Qt containers (QString, QByteArray, QList) and libc (opendir, strdup) call
// malloc directly, and libstdc++'s operator new does too, so everything is seen once.
// The real functions are glibc's __libc_* entry points (no dlsym recursion). On other C
// libraries, or under AddressSanitizer (which owns the allocator), kAvailable is false and
// tests should QSKIP.
#pragma once

#include <cstddef>
#include <cstdlib> // glibc declares the allocator noexcept (__THROW): match it

// NOLINTBEGIN(cppcoreguidelines-macro-usage,readability-use-concise-preprocessor-directives)
#if defined(__SANITIZE_ADDRESS__)
#define QK_ALLOC_PROBE 0
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define QK_ALLOC_PROBE 0
#endif
#endif
#if !defined(QK_ALLOC_PROBE) && defined(__GLIBC__)
#define QK_ALLOC_PROBE 1
#endif
#ifndef QK_ALLOC_PROBE
#define QK_ALLOC_PROBE 0
#endif
// NOLINTEND(cppcoreguidelines-macro-usage,readability-use-concise-preprocessor-directives)

namespace qk::test {

struct AllocationCount
{
    long calls = 0;
    std::size_t bytes = 0;
};

/// Per-thread probe state: other threads (Qt's, the allocator's) never pollute a count.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
inline thread_local bool allocCounting = false;
inline thread_local AllocationCount allocCount{};
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

class AllocProbe
{
public:
    static constexpr bool kAvailable = QK_ALLOC_PROBE != 0;

    static void start()
    {
        allocCount = {};
        allocCounting = true;
    }
    static AllocationCount stop()
    {
        allocCounting = false;
        return allocCount;
    }
};

inline void noteAllocation(std::size_t bytes)
{
    if (allocCounting) {
        ++allocCount.calls;
        allocCount.bytes += bytes;
    }
}

} // namespace qk::test

#if QK_ALLOC_PROBE
extern "C" {
void* __libc_malloc(std::size_t size);                      // NOLINT(bugprone-reserved-identifier)
void* __libc_calloc(std::size_t count, std::size_t size);   // NOLINT(bugprone-reserved-identifier)
void* __libc_realloc(void* ptr, std::size_t size);          // NOLINT(bugprone-reserved-identifier)
void* __libc_memalign(std::size_t align, std::size_t size); // NOLINT(bugprone-reserved-identifier)

// Strong definitions in the executable interpose libc's for every library (the header is
// included by exactly one TU per executable).
// NOLINTBEGIN(misc-definitions-in-headers,cppcoreguidelines-no-malloc)
__attribute__((visibility("default"))) void* malloc(std::size_t size) noexcept
{
    qk::test::noteAllocation(size);
    return __libc_malloc(size);
}
__attribute__((visibility("default"))) void* calloc(std::size_t nmemb, std::size_t size) noexcept
{
    qk::test::noteAllocation(nmemb * size);
    return __libc_calloc(nmemb, size);
}
__attribute__((visibility("default"))) void* realloc(void* ptr, std::size_t size) noexcept
{
    qk::test::noteAllocation(size);
    return __libc_realloc(ptr, size);
}
__attribute__((visibility("default"))) void* memalign(std::size_t alignment,
                                                      std::size_t size) noexcept
{
    qk::test::noteAllocation(size);
    return __libc_memalign(alignment, size);
}
__attribute__((visibility("default"))) void* aligned_alloc(std::size_t alignment,
                                                           std::size_t size) noexcept
{
    qk::test::noteAllocation(size);
    return __libc_memalign(alignment, size);
}
__attribute__((visibility("default"))) int posix_memalign(void** memptr, std::size_t alignment,
                                                          std::size_t size) noexcept
{
    qk::test::noteAllocation(size);
    void* p = __libc_memalign(alignment, size);
    if (p == nullptr) {
        return 12; // ENOMEM
    }
    *memptr = p;
    return 0;
}
// NOLINTEND(misc-definitions-in-headers,cppcoreguidelines-no-malloc)
} // extern "C"
#endif
