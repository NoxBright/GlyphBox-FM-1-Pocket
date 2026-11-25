#pragma once

// Slicing a Sample instrument at its file's markers (decision 0063): a WAV with cue
// points, imported, or bounced from a phrase, arrives with a slice starting at each.

#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

// The 16-bit point (as START, END and slice starts use) at or just before `frame` in a
// sample of `frames` frames, so a slice never starts after its hit.
std::uint16_t pointAtOrBefore(std::uint32_t frame, std::uint32_t frames) noexcept;

// Gives `instrument` (a Sample instrument playing sample slot `slot`) a slice at each of the
// markers of the sample in that slot (ctx.samples): START at the first, END at the end, SLICES
// their count (at most 64), each slice moved to its marker. One marker: START at it, END at
// the end, SLICES off (a one-hit bounce whose note starts late loses its leading silence).
// Returns the markers used (the slice count, or 1), 0 if the sample has none. Edits through
// the document.
int sliceAtMarkers(ScreenContext& ctx, int instrument, int slot);

} // namespace tracker::ui
