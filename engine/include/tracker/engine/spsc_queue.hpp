#pragma once

// Lock-free single-producer / single-consumer queue (DESIGN.md §5.2).
// The only way data crosses between the UI thread and the audio thread.
//
// - Fixed capacity, chosen at compile time; never allocates.
// - Exactly one thread may push and exactly one (other) thread may pop.
// - tryPush fails when full and tryPop fails when empty; neither blocks.

#include <array>
#include <atomic>
#include <cstddef>
#include <new>
#include <type_traits>

namespace tracker::engine {

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4324) // padding from alignas is the point: one cache line per index
#endif

template <typename T, std::size_t Capacity>
class SpscQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");
    static_assert(std::is_trivially_copyable_v<T>, "queue items must be plain data");

public:
    bool tryPush(const T& item) noexcept
    {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        if (head - tail == Capacity) {
            return false; // full
        }
        slots_[head & kMask] = item;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    bool tryPop(T& out) noexcept
    {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t head = head_.load(std::memory_order_acquire);
        if (head == tail) {
            return false; // empty
        }
        out = slots_[tail & kMask];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    // Approximate (exact only when called from one side while the other is idle).
    std::size_t sizeApprox() const noexcept
    {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }

    static constexpr std::size_t capacity() noexcept { return Capacity; }

private:
    static constexpr std::size_t kMask = Capacity - 1;
    // Keep producer and consumer indices on separate cache lines.
    static constexpr std::size_t kLine = 64;

    alignas(kLine) std::atomic<std::size_t> head_{0}; // written by the producer
    alignas(kLine) std::atomic<std::size_t> tail_{0}; // written by the consumer
    alignas(kLine) std::array<T, Capacity> slots_{};
};

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

} // namespace tracker::engine
