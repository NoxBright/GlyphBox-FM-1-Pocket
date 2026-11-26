#pragma once

// Clamping by value, for the bounds that are themselves worked out on the spot.
//
// std::clamp and std::max take and return references. Nesting them around temporaries,
// std::clamp(x, 0, std::max(0, n - 1)), is valid C++, but MSVC 19.52's Release optimiser
// turned one such expression into a wild pointer (the Sample screen crash fixed in 0f2883a).
// This takes copies, so there is no reference for an optimiser to get wrong.

namespace tracker::engine {

// v limited to lo..hi; a range with hi below lo is just lo (as std::max(lo, hi) would make it).
template <class T>
constexpr T clampTo(T v, T lo, T hi) noexcept
{
    if (hi < lo) {
        hi = lo;
    }
    return v < lo ? lo : v > hi ? hi : v;
}

} // namespace tracker::engine
