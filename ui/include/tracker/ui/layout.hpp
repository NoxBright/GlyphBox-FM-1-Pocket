#pragma once

// Screen layout constants (DESIGN.md §2.3). Change the layout here and only here.

#include "tracker/ui/geometry.hpp"

namespace tracker::ui::layout {

inline constexpr int kScreenW = 320;
inline constexpr int kScreenH = 180;

// Character cell of the Torrent font (DESIGN.md §2.2).
inline constexpr int kCellW = 6;
inline constexpr int kCellH = 7;

// Centre panel: 39 x 25 cells, ~4:3.
inline constexpr int kCols = 39;
inline constexpr int kRows = 25;

inline constexpr Rect kScreen{0, 0, kScreenW, kScreenH};
inline constexpr Rect kCentre{43, 2, kCols * kCellW, kRows * kCellH};
inline constexpr Rect kTopBezel{0, 0, kScreenW, kCentre.y};
inline constexpr Rect kBottomBezel{0, kCentre.bottom(), kScreenW, kScreenH - kCentre.bottom()};
inline constexpr Rect kLeftPanel{0, kCentre.y, kCentre.x, kCentre.h};
inline constexpr Rect kRightPanel{kCentre.right(), kCentre.y, kScreenW - kCentre.right(), kCentre.h};

// Top-left pixel of a centre-panel cell.
constexpr int cellX(int col) noexcept { return kCentre.x + col * kCellW; }
constexpr int cellY(int row) noexcept { return kCentre.y + row * kCellH; }

static_assert(kCentre.w == 234 && kCentre.h == 175, "centre panel must be 234x175");
static_assert(kLeftPanel.w == kRightPanel.w, "side panels must be symmetric");
static_assert(kTopBezel.area() + kBottomBezel.area() + kLeftPanel.area() + kRightPanel.area() +
                      kCentre.area() ==
                  kScreen.area(),
              "layout regions must tile the screen exactly");

} // namespace tracker::ui::layout
