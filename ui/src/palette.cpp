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

Palette fromRoles(const std::uint32_t (&roles)[kColourRoleCount]) noexcept
{
    Palette p;
    p.argb.fill(0xFFFF00FFu);
    for (int i = 0; i < kColourRoleCount; ++i) {
        p.argb[static_cast<std::size_t>(i)] = roles[i];
    }
    return p;
}

// Themes (M5.1). Each keeps the roles' order of brightness, so every screen reads the same way.

// Warm amber on near-black, like an old terminal.
constexpr std::uint32_t kAmber[kColourRoleCount] = {
    0xFF0C0A07, // Void
    0xFF1E1910, // Bezel
    0xFF15110B, // SidePanel
    0xFF120E08, // Panel
    0xFF2B2213, // Grid
    0xFF3A2E19, // Empty
    0xFF8A6A35, // Label
    0xFFD9A85A, // Text
    0xFFFFE6B3, // Value
    0xFFFFC46B, // Name
    0xFFFFB000, // Title
    0xFFFFB000, // Cursor
    0xFF120E08, // CursorText
    0xFF4A3818, // Selection
    0xFFFFB000, // Accent
    0xFFFF7A3D, // Accent2
    0xFFFFD27A, // Play
    0xFFFF4D3D, // Warn
    0xFFFFB000, // Meter
    0xFFFF7A3D, // MeterMid
    0xFFFF4D3D, // MeterPeak
    0xFFFFB000, // Scope
};

// Four greens of an old handheld screen, from darkest to lightest, with red kept for warnings.
constexpr std::uint32_t kMoss[kColourRoleCount] = {
    0xFF0F1A0F, // Void
    0xFF1C2E1C, // Bezel
    0xFF162616, // SidePanel
    0xFF13220F, // Panel
    0xFF223A1E, // Grid
    0xFF2E4A27, // Empty
    0xFF5E8C47, // Label
    0xFF9BBC0F, // Text
    0xFFE0F8D0, // Value
    0xFFC4E86A, // Name
    0xFF9BBC0F, // Title
    0xFF9BBC0F, // Cursor
    0xFF0F1A0F, // CursorText
    0xFF3E5F2E, // Selection
    0xFF8BAC0F, // Accent
    0xFFE0F8D0, // Accent2
    0xFFC4E86A, // Play
    0xFFFF5A4D, // Warn
    0xFF8BAC0F, // Meter
    0xFFC4E86A, // MeterMid
    0xFFFF5A4D, // MeterPeak
    0xFF9BBC0F, // Scope
};

// Dark ink on warm paper: a light theme for daylight.
constexpr std::uint32_t kPaper[kColourRoleCount] = {
    0xFFD9D2C3, // Void
    0xFFCFC6B4, // Bezel
    0xFFE4DDCD, // SidePanel
    0xFFF2ECDF, // Panel
    0xFFDDD5C4, // Grid
    0xFFCFC5B1, // Empty
    0xFF8C8170, // Label
    0xFF3F3A33, // Text
    0xFF101010, // Value
    0xFF1F5F8B, // Name
    0xFFB0412E, // Title
    0xFF1F5F8B, // Cursor
    0xFFF2ECDF, // CursorText
    0xFFC9D8E6, // Selection
    0xFF1F5F8B, // Accent
    0xFFB0412E, // Accent2
    0xFF2E7D32, // Play
    0xFFC62828, // Warn
    0xFF2E7D32, // Meter
    0xFFB07B1E, // MeterMid
    0xFFC62828, // MeterPeak
    0xFF1F5F8B, // Scope
};

} // namespace

Palette builtInPalette(int number) noexcept
{
    switch (number) {
    case 1: return highContrastPalette();
    case 2: return fromRoles(kAmber);
    case 3: return fromRoles(kMoss);
    case 4: return fromRoles(kPaper);
    default: return defaultPalette();
    }
}

const char* paletteName(int number) noexcept
{
    switch (number) {
    case 1: return "HIGH CONTRAST";
    case 2: return "AMBER";
    case 3: return "MOSS";
    case 4: return "PAPER";
    default: return "DEFAULT";
    }
}

} // namespace tracker::ui
