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

// The whole screen's cell grid (decision 0057): the centre panel's 6x7 cells continued
// into both side panels, 53 columns from x = 1 (1 px spare at each edge) by 25 rows from
// y = 2. The left panel is columns 0-6, the centre 7-45, the right panel 46-52. All text
// in the side panels sits on it; only the scope and the meters draw free pixels.
inline constexpr int kGridCols = 53;
inline constexpr int kLeftCol = 0;
inline constexpr int kCentreCol = 7;
inline constexpr int kRightCol = 46;
inline constexpr int kPanelCols = 7;
constexpr int gridX(int col) noexcept { return 1 + col * kCellW; }
constexpr int gridY(int row) noexcept { return kCentre.y + row * kCellH; }

static_assert(kCentre.w == 234 && kCentre.h == 175, "centre panel must be 234x175");
static_assert(kLeftPanel.w == kRightPanel.w, "side panels must be symmetric");
static_assert(gridX(kCentreCol) == kCentre.x && gridX(kRightCol) == kRightPanel.x,
              "the centre panel and the right panel start on the screen grid");
static_assert(gridX(kLeftCol) == kLeftPanel.x + 1 && gridX(kLeftCol + kPanelCols) == kCentre.x &&
                  gridX(kGridCols) == kScreenW - 1,
              "the screen grid leaves 1 px at each edge");
static_assert(kTopBezel.area() + kBottomBezel.area() + kLeftPanel.area() + kRightPanel.area() +
                      kCentre.area() ==
                  kScreen.area(),
              "layout regions must tile the screen exactly");

} // namespace tracker::ui::layout
