// Replacement global operator new/delete that counts allocations made on a
// thread marked real-time (tracker/engine/realtime.hpp). Compiled directly into
// each executable (app, unit tests): replacing operator new from a static
// library is not reliable.
//
// Covers the ordinary and array forms. Aligned forms keep the standard
// library's implementation and are not counted.

#include "tracker/engine/realtime.hpp"

#include <cstdlib>
#include <new>

namespace {

void* allocate(std::size_t size)
{
    tracker::engine::rt::noteAllocation();
    if (size == 0) {
        size = 1;
    }
    if (void* p = std::malloc(size)) {
        return p;
    }
    throw std::bad_alloc();
}

void* allocateNoThrow(std::size_t size) noexcept
{
    tracker::engine::rt::noteAllocation();
    return std::malloc(size == 0 ? 1 : size);
}

} // namespace

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return allocateNoThrow(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return allocateNoThrow(size); }

void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }
