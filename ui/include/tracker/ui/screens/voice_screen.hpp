#pragma once

// The VOICE screen (decision 0072), above a PULSE, WAVE, NOISE or CEPH instrument: SELECT+Up
// from the Instrument screen, SELECT+Down back. The instrument's own filter, LFO, pitch
// envelope and pan, applied to every note it plays:
//   FILTER   OFF, LOW, HIGH or BAND; CUTOFF 20 Hz-20 kHz; RESO; ENV, how far the volume
//            envelope moves the cutoff (+ opens, - closes, up to 6 octaves)
//   LFO      TO (OFF, PITCH, LEVEL, CUTOFF, PAN; TIMBRE on CEPH); RATE in Hz, or a note value
//            with SYNC on TEMPO; DEPTH; SHAPE (SINE, TRI, SQUARE, SAW, RANDOM)
//   PITCH    AMOUNT, semitones at the note's start (-48..+48), falling back over TIME
//   PAN      the instrument's place, L to R
// Everything at 00 is "nothing": a song that never touches this sounds as before.
// Controls as on the Instrument screen: Up/Down a setting, A+Left/Right by 1, A+Up/Down by 16
// (or the next choice), B+A back to 00, L/R another instrument, START plays C-4.

#include "tracker/engine/model/song.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <string>

namespace tracker::ui {

class VoiceScreen : public Screen {
public:
    enum Field : int {
        Filter = 0, Cutoff, Resonance, FilterEnv,
        LfoTo, LfoRate, LfoSync, LfoDepth, LfoShape,
        PitchAmount, PitchTime,
        Pan,
        FieldCount
    };

    void open(int instrument, int track) noexcept;

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }

    int instrument() const noexcept { return instrument_; }
    int field() const noexcept { return field_; }

    // What a setting's byte reads as on screen (tests use it too).
    static std::string valueText(int field, const engine::model::VoiceSettings& v);

private:
    void change(ScreenContext& ctx, Direction d);

    int instrument_ = 0;
    int track_ = 0;
    int field_ = Filter;
};

} // namespace tracker::ui
