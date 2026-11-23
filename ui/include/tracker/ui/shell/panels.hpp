#pragma once

// The frame around every screen (DESIGN.md §2.3): bezels, and the two side
// panels drawn from live telemetry.
//   Left:  oscilloscope, stereo output meter, pad diagnostic, mini-map.
//   Right: tempo + play state, 8-track note monitor, audio diagnostics.

#include "tracker/common/pad.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/shell/telemetry.hpp"
#include "tracker/ui/widgets.hpp"

#include <cstdint>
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

} // namespace tracker::ui
