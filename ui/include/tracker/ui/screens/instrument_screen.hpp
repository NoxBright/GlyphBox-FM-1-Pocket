#pragma once

// The Instrument screen (DESIGN.md §6), sample basics (M1.6c):
//   TYPE, NAME, SAMPLE slot, VOLUME, ROOT, FINE, START, END, LOOP, LOOP ST
// plus a waveform of the sample with its start (green), end (red) and loop
// start (amber) marked.
//   Up/Down        choose a setting
//   A + Left/Right change by 1 (points: 1/256 of the sample)
//   A + Up/Down    change by 16 (root: an octave; points: 1/16 of the sample)
//   A on TYPE NONE make it a Sample instrument
//   B + A          reset the setting to its default
//   L / R          previous / next instrument
//   START          audition the instrument at its root note (START again stops)
// The name is shown but not editable yet (text entry arrives with the File screen, M2.7).

#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class InstrumentScreen : public Screen {
public:
    enum Field : int { Type = 0, Sample, Volume, Root, Fine, Start, End, Loop, LoopStart, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }

    int instrument() const noexcept { return instrument_; }
    int field() const noexcept { return field_; }

    // Context: which instrument, and the track previews play on.
    void open(int instrument, int track) noexcept;

private:
    void change(ScreenContext& ctx, int small, int big, bool isBig);
    void reset(ScreenContext& ctx);

    int instrument_ = 0;
    int field_ = Type;
    int track_ = 0;
};

} // namespace tracker::ui
