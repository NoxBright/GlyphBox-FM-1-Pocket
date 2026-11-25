#pragma once

// Reusable drawing widgets (DESIGN.md §2.4). Pure drawing: no state, no model.

#include "tracker/ui/framebuffer.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace tracker::ui {

// --- Value bar ---------------------------------------------------------------
// A horizontal bar whose length shows a 00-FF value, drawn inside one text row
// (rows 2-4 of the 7-px cell, level with the middle of the glyphs).
// Length = round(value * maxWidth / 255). A value too small for one pixel
// shows a 1 x 2 px tick so "zero" and "nothing" never look the same.
inline constexpr int kValueBarTop = 2;    // offset from the cell's top edge
inline constexpr int kValueBarHeight = 3;

int valueBarLength(std::uint8_t value, int maxWidth) noexcept;
void drawValueBar(Framebuffer& fb, int x, int cellTop, std::uint8_t value, int maxWidth, Colour fill) noexcept;

// A parameter line on the centre grid: LABEL  HH ▬▬▬▬
// `labelCells` is the width reserved for the label; the bar starts one cell
// after the two hex digits and is `barCells` cells long.
void drawParam(Framebuffer& fb, int col, int row, std::string_view label, int labelCells, std::uint8_t value,
               int barCells) noexcept;

// --- Level meter -------------------------------------------------------------
// Horizontal meter: colour depends on position (low / mid / peak ranges),
// so a loud signal reads as a gradient. `level` and `width` in pixels.
void drawHMeter(Framebuffer& fb, int x, int y, int width, int height, int level) noexcept;

// Meter length in pixels for a linear peak (0..1), on a 48 dB scale:
// -48 dBFS or quieter = 0 px, 0 dBFS = `width`.
int meterPixels(float peak, int width) noexcept;

// --- Oscilloscope ------------------------------------------------------------
// Draws `samples` (each -128..127) across `width` px centred on `midY`,
// joining neighbours with vertical runs so the trace is continuous.
void drawScope(Framebuffer& fb, int x, int midY, int width, int halfHeight, std::span<const std::int8_t> samples,
               Colour c) noexcept;

// --- Mini-map ----------------------------------------------------------------
// The compact screen map (decision 0059): three rows of five cells, the screens above
// the main row, the main row (SCPIT) and the screens below it. Each cell is one glyph
// (0: nothing drawn) in a colour that says how it relates to where you are; the shell
// decides both.
struct MiniMap {
    struct Cell {
        char glyph = 0;
        Colour colour = Colour::Empty;
    };
    static constexpr int kRows = 3;
    static constexpr int kCols = 5;
    std::array<std::array<Cell, kCols>, kRows> cells{};
};
void drawMiniMap(Framebuffer& fb, int x, int y, const MiniMap& map) noexcept;

} // namespace tracker::ui
