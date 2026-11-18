#pragma once

#include "tracker/ui/framebuffer.hpp"

namespace tracker::ui {

// Diagnostic screen (M0.3): every layout region, the centre-panel cell grid,
// palette swatches and 1-pixel checkerboards. If the image is scaled by
// anything other than a whole number, the checkerboards visibly shimmer.
void drawLayoutTestScreen(Framebuffer& fb) noexcept;

// Static mock of the Phrase screen (M0.4) with fake data: title, column
// labels, 16 steps, inline play marker, cursor on an FX cell with its decode
// line, instrument context with value bars, and both side panels.
void drawMockPhraseScreen(Framebuffer& fb) noexcept;

// Static mock of the Song screen (M0.4): 8 tracks of chain numbers, one play
// marker per track (tracks play independently), a selection block and cursor.
void drawMockSongScreen(Framebuffer& fb) noexcept;

} // namespace tracker::ui
