#include "tracker/ui/palette.hpp"

#include <cstddef>

namespace tracker::ui {

Palette defaultPalette() noexcept
{
    Palette p;
    p.argb.fill(0xFFFF00FFu);
    constexpr std::uint32_t roles[kColourRoleCount] = {
        0xFF0B0D12, // Void
        0xFF1A1E27, // Bezel
        0xFF12161E, // SidePanel
        0xFF0E1619, // Panel
        0xFF1F2B31, // Grid
        0xFF26353B, // Empty
        0xFF557178, // Label
        0xFF9DBDB5, // Text
        0xFFEEF6F1, // Value
        0xFF8EE3D8, // Name
        0xFF4FD1C5, // Title
        0xFF4FD1C5, // Cursor
        0xFF0B1214, // CursorText
        0xFF33505A, // Selection
        0xFF4FD1C5, // Accent
        0xFFF6C177, // Accent2
        0xFF7EE787, // Play
        0xFFFF6B6B, // Warn
        0xFF4FD1C5, // Meter
        0xFFF6C177, // MeterMid
        0xFFFF6B6B, // MeterPeak
        0xFF4FD1C5, // Scope
    };
    for (int i = 0; i < kColourRoleCount; ++i) {
        p.argb[static_cast<std::size_t>(i)] = roles[i];
    }
    return p;
}

namespace {

// Black background, white text, bright accents: for bright rooms and weak eyes.
Palette highContrastPalette() noexcept
{
    Palette p;
    p.argb.fill(0xFFFF00FFu);
    constexpr std::uint32_t roles[kColourRoleCount] = {
        0xFF000000, // Void
        0xFF1C1C1C, // Bezel
        0xFF000000, // SidePanel
        0xFF000000, // Panel
        0xFF3A3A3A, // Grid
        0xFF4A4A4A, // Empty
        0xFFB0B0B0, // Label
        0xFFE8E8E8, // Text
        0xFFFFFFFF, // Value
        0xFF7FFFF0, // Name
        0xFFFFE14D, // Title
        0xFFFFE14D, // Cursor
        0xFF000000, // CursorText
        0xFF2F4F8F, // Selection
        0xFF5CE1FF, // Accent
        0xFFFFB347, // Accent2
        0xFF5CFF7A, // Play
        0xFFFF5050, // Warn
        0xFF5CFF7A, // Meter
        0xFFFFE14D, // MeterMid
        0xFFFF5050, // MeterPeak
        0xFF5CE1FF, // Scope
    };
    for (int i = 0; i < kColourRoleCount; ++i) {
        p.argb[static_cast<std::size_t>(i)] = roles[i];
    }
    return p;
}

} // namespace

Palette builtInPalette(int number) noexcept { return number == 1 ? highContrastPalette() : defaultPalette(); }

const char* paletteName(int number) noexcept { return number == 1 ? "HIGH CONTRAST" : "DEFAULT"; }

} // namespace tracker::ui
