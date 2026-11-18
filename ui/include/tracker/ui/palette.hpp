#pragma once

// 8-bit palette (DESIGN.md §2.1). The framebuffer stores indices; colours are
// resolved only when the frame is presented, so a theme is just a palette.

#include <array>
#include <cstdint>

namespace tracker::ui {

// Colour roles. Views draw with roles, never with RGB values.
enum class Colour : std::uint8_t {
    Void = 0,   // outside the layout, and the letterbox bars
    Bezel,      // top/bottom bezel
    SidePanel,  // side panel background
    Panel,      // centre panel background
    Grid,       // faint guides
    TextDim,
    Text,
    TextBright,
    Cursor,     // cursor box
    CursorText, // glyph drawn inside the cursor
    Accent,     // FX address half, headings
    Accent2,    // FX value half
    Play,       // play position
    Warn,       // clipping, errors
    Meter,
    MeterPeak,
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

constexpr std::uint8_t index(Colour c) noexcept { return static_cast<std::uint8_t>(c); }

} // namespace tracker::ui
