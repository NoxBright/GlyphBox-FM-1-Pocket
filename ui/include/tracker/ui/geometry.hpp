#pragma once

namespace tracker::ui {

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    constexpr int right() const noexcept { return x + w; }  // one past the last column
    constexpr int bottom() const noexcept { return y + h; } // one past the last row
    constexpr int area() const noexcept { return w * h; }
    constexpr bool contains(int px, int py) const noexcept
    {
        return px >= x && py >= y && px < right() && py < bottom();
    }
    constexpr bool overlaps(const Rect& o) const noexcept
    {
        return x < o.right() && o.x < right() && y < o.bottom() && o.y < bottom();
    }
    constexpr bool operator==(const Rect&) const = default;
};

} // namespace tracker::ui
