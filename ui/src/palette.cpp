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
        0xFF141821, // SidePanel
        0xFF0F1A1C, // Panel
        0xFF223038, // Grid
        0xFF4E6A70, // TextDim
        0xFFA8C8C0, // Text
        0xFFE8F4EC, // TextBright
        0xFFE8F4EC, // Cursor
        0xFF0F1A1C, // CursorText
        0xFF4FD1C5, // Accent
        0xFFF6C177, // Accent2
        0xFF7EE787, // Play
        0xFFFF6B6B, // Warn
        0xFF4FD1C5, // Meter
        0xFFFF6B6B, // MeterPeak
    };
    for (int i = 0; i < kColourRoleCount; ++i) {
        p.argb[static_cast<std::size_t>(i)] = roles[i];
    }
    return p;
}

} // namespace tracker::ui
