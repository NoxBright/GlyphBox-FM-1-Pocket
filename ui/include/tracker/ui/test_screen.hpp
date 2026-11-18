#pragma once

#include "tracker/ui/framebuffer.hpp"

namespace tracker::ui {

// Diagnostic screen for M0.3: draws every layout region, the centre-panel cell
// grid, palette swatches and 1-pixel checkerboards. If the image is scaled by
// anything other than a whole number, the checkerboards visibly shimmer.
void drawLayoutTestScreen(Framebuffer& fb) noexcept;

} // namespace tracker::ui
