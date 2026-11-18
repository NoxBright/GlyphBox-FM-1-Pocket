#pragma once

// The 320x180 indexed framebuffer every view draws into (DESIGN.md §2.1).
// All drawing is clipped to the screen; out-of-range writes are ignored.

#include "tracker/ui/geometry.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/palette.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace tracker::ui {

class Framebuffer {
public:
    static constexpr int kWidth = layout::kScreenW;
    static constexpr int kHeight = layout::kScreenH;
    static constexpr std::size_t kPixelCount = static_cast<std::size_t>(kWidth) * kHeight;

    void clear(Colour c) noexcept;
    void set(int x, int y, Colour c) noexcept;
    Colour at(int x, int y) const noexcept; // Colour::Void outside the screen

    void fillRect(const Rect& r, Colour c) noexcept;
    void hline(int x, int y, int w, Colour c) noexcept;
    void vline(int x, int y, int h, Colour c) noexcept;
    void rectOutline(const Rect& r, Colour c) noexcept;

    std::span<const std::uint8_t> pixels() const noexcept { return px_; }

private:
    std::array<std::uint8_t, kPixelCount> px_{};
};

} // namespace tracker::ui
