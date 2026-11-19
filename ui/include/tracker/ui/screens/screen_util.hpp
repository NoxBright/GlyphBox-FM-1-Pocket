#pragma once

// Small helpers shared by the screens.

#include "tracker/ui/font.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace tracker::ui::screen_util {

inline constexpr char kHexDigits[] = "0123456789ABCDEF";
inline constexpr std::string_view kPlayMarker{&glyph::Play, 1};

inline std::string_view hexDigit(int v) noexcept { return {&kHexDigits[v & 0x0F], 1}; }

// A fixed-length, '\0'-padded name as text.
template <std::size_t N>
std::string_view fixedText(const std::array<char, N>& a) noexcept
{
    std::size_t n = 0;
    while (n < N && a[n] != '\0') {
        ++n;
    }
    return {a.data(), n};
}

} // namespace tracker::ui::screen_util
