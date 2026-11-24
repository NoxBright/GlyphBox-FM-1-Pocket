#pragma once

// The virtual pad (DESIGN.md §3.1). Every input source (gamepad, keyboard,
// recorded log) is reduced to this one set of 10 buttons, sampled once per
// UI frame. Produced by platform, consumed by ui.

#include <cstdint>
#include <string_view>

namespace tracker {

enum class PadButton : std::uint8_t {
    Up,
    Down,
    Left,
    Right,
    A,
    B,
    Select,
    Start,
    L,
    R,
    Count
};

inline constexpr int kPadButtonCount = static_cast<int>(PadButton::Count);

// Held buttons as a bit set: bit n = PadButton n.
using PadBits = std::uint16_t;

constexpr PadBits padBit(PadButton b) noexcept { return static_cast<PadBits>(1u << static_cast<unsigned>(b)); }

constexpr bool isHeld(PadBits bits, PadButton b) noexcept { return (bits & padBit(b)) != 0; }

inline constexpr PadBits kAllPadBits = static_cast<PadBits>((1u << kPadButtonCount) - 1u);

// What the key-press report gives for a gamepad button (not a key name SDL
// uses), so key rebinding can be left with the pad alone (M5.D3).
inline constexpr std::string_view kGamepadPressName = "Gamepad";

constexpr std::string_view padButtonName(PadButton b) noexcept
{
    switch (b) {
    case PadButton::Up: return "UP";
    case PadButton::Down: return "DOWN";
    case PadButton::Left: return "LEFT";
    case PadButton::Right: return "RIGHT";
    case PadButton::A: return "A";
    case PadButton::B: return "B";
    case PadButton::Select: return "SELECT";
    case PadButton::Start: return "START";
    case PadButton::L: return "L";
    case PadButton::R: return "R";
    case PadButton::Count: break;
    }
    return "?";
}

} // namespace tracker
