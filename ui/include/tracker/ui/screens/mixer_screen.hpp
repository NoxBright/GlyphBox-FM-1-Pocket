#pragma once

// The Mixer screen (DESIGN.md §3.3, decision 0030), below the Song screen:
// SELECT+Down from Song, SELECT+Up back (decision 0059); SELECT+Right opens the
// Rack of the track under the cursor (decision 0061).
//   top:    every track's VOLUME, PAN, DELAY and REVERB (how much it sends to
//           each) and WIDTH (its channel strip) with a level meter
//   bottom: the delay, the reverb and the master (EQ, limiter, volume)
// The D-pad moves to the nearest value in that direction. A + Left/Right +-1,
// A + Up/Down +-16, B + A resets to the default. Values changed live by the FX
// column show in the play colour. START plays the song.

#include "tracker/ui/shell/screen.hpp"

#include <vector>

namespace tracker::ui {

class MixerScreen : public Screen {
public:
    // One editable value: a track strip parameter or a mixer parameter.
    struct Cell {
        int track = -1; // >= 0: strip of this track; -1: mixer
        int slot = 0;   // mixer slot (kBusA, kBusB, kMaster) when track < 0
        int param = 0;
        int col = 0;    // screen cell of the value
        int row = 0;
    };

    MixerScreen();
    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }
    int currentTrack() const override { return cells_[static_cast<std::size_t>(cursor_)].track >= 0 ? cells_[static_cast<std::size_t>(cursor_)].track : 0; }

    const Cell& cell() const noexcept { return cells_[static_cast<std::size_t>(cursor_)]; }
    static const std::vector<Cell>& layout();

private:
    void move(Direction d) noexcept;
    std::vector<Cell> cells_;
    int cursor_ = 0;
};

} // namespace tracker::ui
