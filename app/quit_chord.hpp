#pragma once

// Quitting without a window to close (decision 0071): on a handheld the app fills the screen
// and nothing outside it can close it, so L + R + SELECT + START held for a second quits. All
// four at once is no chord the grammar uses (SELECT + START alone plays), so it never happens
// by accident; it works the same on every platform.

#include "tracker/common/pad.hpp"

namespace tracker::app {

class QuitChord {
public:
    static constexpr PadBits kButtons =
        padBit(PadButton::L) | padBit(PadButton::R) | padBit(PadButton::Select) | padBit(PadButton::Start);
    static constexpr int kFrames = 60; // a second at the UI's 60 Hz

    // One frame's held buttons; true on the frame the chord has been held long enough.
    bool update(PadBits held) noexcept
    {
        frames_ = (held & kButtons) == kButtons ? frames_ + 1 : 0;
        return frames_ == kFrames;
    }

private:
    int frames_ = 0;
};

} // namespace tracker::app
