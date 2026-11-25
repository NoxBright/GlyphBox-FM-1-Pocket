#pragma once

// The Groove screen (DESIGN.md §3.3, decision 0021), below the Phrase screen
// (decision 0062): SELECT+Down from Phrase, SELECT+Up back. It shows the groove
// it showed last; L/R choose another.
//
// A groove is up to 16 step lengths in ticks (24 per beat), played in order
// until the first 00 and then from the top; each phrase starts it again.
// Groove 00 is every track's groove unless a ZG command picks another.
//   A on 00          insert the last length used (6 by default)
//   A + Left/Right   ±1 tick (1-32), A + Up/Down ±4
//   B + A            00: the groove ends at this step
//   B + Up/Down      jump 4 steps;  L / R  previous / next groove
//   SELECT + A       normalise (M5.D6): scale the steps so the cycle lasts as
//                    long as plain 6-tick steps, keeping the feel as near as
//                    whole ticks allow (for example 9 4 becomes 8 4)
//   START            play the song from row 00
// Bars show each step's length; the panel gives the swing and timings.

#include "tracker/ui/shell/screen.hpp"

#include <array>
#include <cstdint>

namespace tracker::ui {

// The groove normalised (M5.D6): the playing steps scaled to 6 ticks each on
// average, in whole ticks 1-32, the sum exactly 6 x steps. Steps after the end stay.
std::array<std::uint8_t, engine::model::kGrooveSteps> normalisedGroove(const engine::model::Groove& g) noexcept;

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
    void normalise(ScreenContext& ctx);

    int groove_ = 0;
    int row_ = 0;
    std::uint8_t last_ = 6;
};

} // namespace tracker::ui
