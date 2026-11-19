#include "tracker/engine/spsc_queue.hpp"

#include <doctest.h>

#include <cstdint>
#include <deque>
#include <thread>

using tracker::engine::SpscQueue;

TEST_CASE("queue is FIFO, reports full and empty")
{
    SpscQueue<int, 4> q;
    int v = 0;
    CHECK_FALSE(q.tryPop(v));
    CHECK(q.tryPush(1));
    CHECK(q.tryPush(2));
    CHECK(q.tryPush(3));
    CHECK(q.tryPush(4));
    CHECK_FALSE(q.tryPush(5)); // full
    CHECK(q.sizeApprox() == 4);
    for (int expected = 1; expected <= 4; ++expected) {
        REQUIRE(q.tryPop(v));
        CHECK(v == expected);
    }
    CHECK_FALSE(q.tryPop(v));
}

TEST_CASE("queue matches a reference FIFO through many wrap-arounds")
{
    SpscQueue<int, 8> q;
    std::deque<int> model;
    std::uint32_t lcg = 12345; // deterministic pseudo-random push/pop pattern
    int next = 0;
    for (int step = 0; step < 10000; ++step) {
        lcg = lcg * 1664525u + 1013904223u;
        if ((lcg >> 16) % 3 != 0) { // push about 2/3 of the time
            const bool pushed = q.tryPush(next);
            CHECK(pushed == (model.size() < 8));
            if (pushed) {
                model.push_back(next);
            }
            ++next;
        } else {
            int v = -1;
            const bool popped = q.tryPop(v);
            REQUIRE(popped == !model.empty());
            if (popped) {
                CHECK(v == model.front());
                model.pop_front();
            }
        }
    }
}

TEST_CASE("queue delivers every item in order across two threads")
{
    constexpr std::uint32_t kCount = 2'000'000;
    SpscQueue<std::uint32_t, 256> q;
    bool ordered = true;
    std::uint32_t received = 0;

    std::thread consumer([&] {
        std::uint32_t expect = 0;
        std::uint32_t v = 0;
        while (expect < kCount) {
            if (q.tryPop(v)) {
                ordered = ordered && v == expect;
                ++expect;
            }
        }
        received = expect;
    });
    for (std::uint32_t i = 0; i < kCount;) {
        if (q.tryPush(i)) {
            ++i;
        }
    }
    consumer.join();
    CHECK(received == kCount);
    CHECK(ordered);
}
