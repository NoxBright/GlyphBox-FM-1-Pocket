#include "tracker/ui/framebuffer.hpp"

#include <algorithm>

namespace tracker::ui {

namespace {

constexpr std::size_t offset(int x, int y) noexcept
{
    return static_cast<std::size_t>(y) * Framebuffer::kWidth + static_cast<std::size_t>(x);
}

} // namespace

void Framebuffer::clear(Colour c) noexcept { px_.fill(index(c)); }

void Framebuffer::set(int x, int y, Colour c) noexcept
{
    if (x >= 0 && y >= 0 && x < kWidth && y < kHeight) {
        px_[offset(x, y)] = index(c);
    }
}

Colour Framebuffer::at(int x, int y) const noexcept
{
    if (x >= 0 && y >= 0 && x < kWidth && y < kHeight) {
        return static_cast<Colour>(px_[offset(x, y)]);
    }
    return Colour::Void;
}

void Framebuffer::fillRect(const Rect& r, Colour c) noexcept
{
    const int x0 = std::max(r.x, 0);
    const int y0 = std::max(r.y, 0);
    const int x1 = std::min(r.right(), kWidth);
    const int y1 = std::min(r.bottom(), kHeight);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    for (int y = y0; y < y1; ++y) {
        std::fill_n(px_.begin() + static_cast<std::ptrdiff_t>(offset(x0, y)), x1 - x0, index(c));
    }
}

void Framebuffer::hline(int x, int y, int w, Colour c) noexcept { fillRect({x, y, w, 1}, c); }

void Framebuffer::vline(int x, int y, int h, Colour c) noexcept { fillRect({x, y, 1, h}, c); }

void Framebuffer::rectOutline(const Rect& r, Colour c) noexcept
{
    if (r.w <= 0 || r.h <= 0) {
        return;
    }
    hline(r.x, r.y, r.w, c);
    hline(r.x, r.bottom() - 1, r.w, c);
    vline(r.x, r.y, r.h, c);
    vline(r.right() - 1, r.y, r.h, c);
}

} // namespace tracker::ui
