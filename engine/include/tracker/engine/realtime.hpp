#pragma once

// Real-time discipline checks (DESIGN.md §5.2, PLAN.md §5.2 item 3).
//
// Code that runs on the audio thread marks itself with ScopedRealtime. The
// executables (app and tests) replace the global operator new
// (cmake/realtime_alloc_guard.cpp) and count every allocation made while a
// thread is marked: a non-zero count is a bug.

#include <atomic>
#include <cstdint>

namespace tracker::engine::rt {

inline thread_local bool tlInRealtime = false;
inline std::atomic<std::uint32_t> gAllocationsInRealtime{0};

// Marks the current thread as real-time for the lifetime of the object.
class ScopedRealtime {
public:
    ScopedRealtime() noexcept : previous_(tlInRealtime) { tlInRealtime = true; }
    ~ScopedRealtime() { tlInRealtime = previous_; }
    ScopedRealtime(const ScopedRealtime&) = delete;
    ScopedRealtime& operator=(const ScopedRealtime&) = delete;

private:
    bool previous_;
};

// Called by the operator new replacement.
inline void noteAllocation() noexcept
{
    if (tlInRealtime) {
        gAllocationsInRealtime.fetch_add(1, std::memory_order_relaxed);
    }
}

inline std::uint32_t allocationsInRealtime() noexcept
{
    return gAllocationsInRealtime.load(std::memory_order_relaxed);
}

} // namespace tracker::engine::rt
