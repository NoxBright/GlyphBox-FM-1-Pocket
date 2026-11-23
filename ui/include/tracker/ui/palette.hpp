#pragma once

// 8-bit palette (DESIGN.md §2.1, §2.4). The framebuffer stores indices; colours
// are resolved only when the frame is presented, so a theme is just a palette.

#include <array>
#include <cstdint>

namespace tracker::ui {

// Colour roles. Views draw with roles, never with RGB values.
// Text follows a strict hierarchy (DESIGN.md §2.4):
//   Empty < Label < Text < Value, with Name and Title as accents.
enum class Colour : std::uint8_t {
    Void = 0,   // outside the layout, and the letterbox bars
    Bezel,      // top/bottom bezel
    SidePanel,  // side panel background
    Panel,      // centre panel background
    Grid,       // faint guides and separators
    Empty,      // empty cells ("---", "--"): nearly invisible
    Label,      // labels, column headers, row numbers
    Text,       // ordinary text
    Value,      // values the user entered: the brightest text
    Name,       // named values (OFF, TRI, SAMPLE), file names
    Title,      // screen titles, current track, current mini-map letter
    Cursor,     // cursor box
    CursorText, // glyphs drawn inside the cursor
    Selection,  // copy/paste selection block
    Accent,     // FX address half
    Accent2,    // FX value half
    Play,       // play markers
    Warn,       // clipping, errors
    Meter,      // meter, low range
    MeterMid,   // meter, middle range
    MeterPeak,  // meter, top range and peak hold
    Scope,      // oscilloscope trace, value bars
    Count
};

inline constexpr int kPaletteSize = 256;
inline constexpr int kColourRoleCount = static_cast<int>(Colour::Count);

struct Palette {
    std::array<std::uint32_t, kPaletteSize> argb{}; // 0xAARRGGBB
};

// The built-in default theme. Unused indices are bright magenta so a stray
// index is obvious on screen.
Palette defaultPalette() noexcept;

// Built-in palettes the Settings screen chooses from (M4.6): 0 is the default,
// 1 high contrast, and the themes of M5.1: 2 amber, 3 moss (greens), 4 paper (light).
// Out-of-range numbers give the default.
inline constexpr int kPaletteCount = 5;
Palette builtInPalette(int number) noexcept;
const char* paletteName(int number) noexcept; // "DEFAULT", "HIGH CONTRAST", "AMBER", "MOSS", "PAPER"

constexpr std::uint8_t index(Colour c) noexcept { return static_cast<std::uint8_t>(c); }

} // namespace tracker::ui
