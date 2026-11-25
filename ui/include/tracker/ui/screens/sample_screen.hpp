#pragma once

// The Sample screen (DESIGN.md §3.3, decision 0032), below the Instrument
// screen when the instrument is a Sample: SELECT+Down from Instrument,
// SELECT+Up back. A close-up editor of the instrument's sample:
//   - a waveform that zooms (1x-256x) around the point being edited, with the
//     region, loop start and slice lines marked;
//   - START, END, LOOP, LOOP ST: the region and loop (A+Left/Right moves a
//     point one pixel at the current zoom, A+Up/Down 16 pixels);
//   - REVERSE, NORMALISE, SLICES (0 or 2-64 slices), ZOOM;
//   - with SLICES on, SLICE (which slice, 01 to the last) and SL ST (where it starts:
//     A+Left/Right moves it like START, never past its neighbours; B+A puts it back where
//     equal slices would; decision 0056).
// Nothing changes the sample file: every setting lives in the instrument and
// can be undone. B+A resets a setting. L/R: previous/next instrument. START
// previews the instrument at its root note.

#include "tracker/ui/shell/screen.hpp"

namespace tracker::ui {

class SampleScreen : public Screen {
public:
    enum Field : int { Start = 0, End, Loop, LoopStart, Reverse, Normalise, Slices, Zoom, Slice, SliceStart, FieldCount };
    static constexpr int kMaxZoom = 8; // 2^8 = 256x

    void open(int instrument, int track) noexcept;

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }

    int instrument() const noexcept { return instrument_; }
    int field() const noexcept { return field_; }
    int zoom() const noexcept { return zoom_; }
    int slice() const noexcept { return slice_; }

    // 16-bit point units per screen pixel at zoom level `zoom` (the A+Left/Right step).
    static int pointStep(int zoom) noexcept;

private:
    void change(ScreenContext& ctx, int sign, bool big);
    void reset(ScreenContext& ctx);

    int instrument_ = 0;
    int track_ = 0;
    int field_ = Start;
    int zoom_ = 0;
    int slice_ = 1; // the slice SL ST moves (1 to SLICES - 1)
};

} // namespace tracker::ui
