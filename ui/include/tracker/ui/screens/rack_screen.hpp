#pragma once

// The Rack screen (DESIGN.md §3.3, §4.2, decisions 0029, 0061), right of the Mixer:
// SELECT+Right from the Mixer on a track's column, SELECT+Left back, SELECT+Up to
// Song. One track's rack: the
// channel strip (slot 0) and effect slots 1-8 on the left, the selected
// slot's parameters on the right with their stored value, its meaning, and
// the live value when the FX column has changed it during playback.
//   Up/Down          move;  Left/Right  between the slot list and the parameters
//   slot list:       A on an empty slot puts in the last effect used;
//                    A + Left/Right (or Up/Down) changes the effect, all
//                    parameters back to their defaults; B + A empties the slot
//   parameters:      A + Left/Right +-1, A + Up/Down +-16, B + A default
//   L / R            previous / next track
//   START            play the song, like the Mixer

#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class RackScreen : public Screen {
public:
    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }
    int currentTrack() const override { return track_; }

    // The track, from the Mixer's cursor.
    void open(int track) noexcept;

    int track() const noexcept { return track_; }
    int slot() const noexcept { return slot_; }
    int param() const noexcept { return param_; }
    bool onParams() const noexcept { return onParams_; }

private:
    void setType(ScreenContext& ctx, engine::model::EffectType type);
    void settle(const ScreenContext& ctx) noexcept;

    int track_ = 0;
    int slot_ = 0;   // 0 = strip, 1-8
    int param_ = 0;
    bool onParams_ = false;
    engine::model::EffectType lastType_ = engine::model::EffectType::Filter;
};

} // namespace tracker::ui
