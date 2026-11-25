#pragma once

// The frame around every screen (DESIGN.md §2.3): bezels, and the two side
// panels drawn from live telemetry, every line of text on the screen grid (decision 0057).
//   Left:  oscilloscope, stereo output meter, tempo + play state, 8-track note
//          monitor, audio diagnostics, play mode.
//   Right: pad diagnostic, last action, mini-map.

#include "tracker/common/pad.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/shell/telemetry.hpp"
#include "tracker/ui/widgets.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace tracker::ui {

struct PanelState {
    MiniMap map;
    int currentTrack = 0;
    std::uint16_t tempo = 128;
    const Telemetry* telemetry = nullptr;
    PadBits held = 0;
    std::string_view lastAction; // empty = none yet
    std::string_view lastDetail; // a second line under it: what an undo / redo changed (M5.C3)
};

// Clears the screen, draws bezels and both side panels, and fills the centre
// panel's background. Screens then draw into the centre panel.
void drawFrame(Framebuffer& fb, const PanelState& state) noexcept;

// A right-panel diagnostic in its 3 cells: up to 999 as it is, then thousands with K
// ("2K" for a 2048-frame buffer), never a clamped 999 that looks like a real value.
// NUL-terminated, in a fixed buffer: drawFrame() is noexcept and allocates nothing.
std::array<char, 4> panelNumber(unsigned value) noexcept;

} // namespace tracker::ui
