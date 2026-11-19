#pragma once

#include "tracker/common/pad.hpp"
#include "tracker/ui/framebuffer.hpp"

#include <string_view>

namespace tracker::ui {

// Diagnostic screen (M0.3): every layout region, the centre-panel cell grid,
// palette swatches and 1-pixel checkerboards. If the image is scaled by
// anything other than a whole number, the checkerboards visibly shimmer.
void drawLayoutTestScreen(Framebuffer& fb) noexcept;

// What the mock screens show besides their fixed fake data: where the cursor
// is, whether playback is running, and the pad diagnostic (held buttons and
// the last action) drawn in the left panel.
struct MockView {
    int cursorRow = 0;           // Phrase: step 0-15. Song: row 0-15.
    int cursorCol = 0;           // Phrase: column 0-4 (note, inst, vol, fx, cmd). Song: track 0-7.
    bool playing = true;
    PadBits held = 0;
    std::string_view lastAction; // empty = none yet
};

inline constexpr int kPhraseColumns = 5;
inline constexpr int kSongTracks = 8;
inline constexpr int kMockRows = 16;

// Static mock of the Phrase screen (M0.4) with fake data: title, column
// labels, 16 steps, inline play marker, cursor with its decode line,
// instrument context with value bars, and both side panels.
void drawMockPhraseScreen(Framebuffer& fb, const MockView& view) noexcept;
void drawMockPhraseScreen(Framebuffer& fb) noexcept; // cursor on step 4's FX cell

// Static mock of the Song screen (M0.4): 8 tracks of chain numbers, one play
// marker per track (tracks play independently), a selection block and cursor.
void drawMockSongScreen(Framebuffer& fb, const MockView& view) noexcept;
void drawMockSongScreen(Framebuffer& fb) noexcept; // cursor on row 5, track 3

// A screen that does not exist yet: title plus a note. `mapIndex` is its
// position in the SCPIT mini-map row.
void drawMockPlaceholderScreen(Framebuffer& fb, std::string_view title, int mapIndex,
                               const MockView& view) noexcept;

} // namespace tracker::ui
