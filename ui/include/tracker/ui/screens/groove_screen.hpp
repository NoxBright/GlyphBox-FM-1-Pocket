#pragma once

// The Groove screen (DESIGN.md §3.3, decision 0021), below the Chain screen:
// SELECT+Down from Chain, SELECT+Up back.
//
// A groove is up to 16 step lengths in ticks (24 per beat), played in order
// until the first 00 and then from the top; each phrase starts it again.
// Groove 00 is every track's groove unless a ZG command picks another.
//   A on 00          insert the last length used (6 by default)
//   A + Left/Right   ±1 tick (1-32), A + Up/Down ±4
//   B + A            00: the groove ends at this step
//   B + Up/Down      jump 4 steps;  L / R  previous / next groove
//   START            play the song from row 00
// Bars show each step's length; the panel gives the swing and timings.

#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class GrooveScreen : public Screen {
public:
    static constexpr int kMaxTicks = 32;

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }

    int groove() const noexcept { return groove_; }
    int row() const noexcept { return row_; }

private:
    void set(ScreenContext& ctx, int ticks);

    int groove_ = 0;
    int row_ = 0;
    std::uint8_t last_ = 6;
};

} // namespace tracker::ui
