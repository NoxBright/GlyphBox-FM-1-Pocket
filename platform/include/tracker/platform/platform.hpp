#pragma once

// SDL lifetime, version info and timing. Plain C++ types only: no SDL type may
// appear in a platform header (DESIGN.md §5.1).

#include <cstdint>
#include <string>

namespace tracker::platform {

// Owns SDL's core lifetime. Create exactly one, before any other platform object,
// and destroy it last.
class Runtime {
public:
    Runtime();
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    bool ok() const noexcept { return ok_; }
    const std::string& error() const noexcept { return error_; }

private:
    bool ok_ = false;
    std::string error_;
};

// SDL version linked into the build, e.g. "3.4.20".
std::string sdlVersion();

// Monotonic clock in nanoseconds, and a precise sleep.
std::uint64_t nowNs() noexcept;
void sleepNs(std::uint64_t ns) noexcept;

} // namespace tracker::platform
