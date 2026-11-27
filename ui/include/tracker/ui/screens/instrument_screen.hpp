#pragma once

// The Instrument screen (DESIGN.md §6, decisions 0014 and 0026).
//   TYPE  MIDI, NONE, SAMPLE, WAVE, CEPH, SHARK, PULSE or NOISE (A + Left/Right; A on NONE: SAMPLE)
//   NAME  every type: A opens the letter grid (decision 0050), B + A clears it
//   Sample: SAMPLE slot, VOLUME, ROOT, FINE, START, END, LOOP, LOOP ST, with a
//           waveform of the sample (start green, end red, loop start amber)
//   Pulse:  VOLUME, DUTY, SWEEP, FINE, CRUSH, with one cycle drawn
//   Wave:   VOLUME, WAVE shape, FINE, CRUSH, with one cycle drawn
//   Noise:  VOLUME, MODE (long, short, white), FINE, CRUSH
//   MIDI:   CHANNEL, VEL (velocity), PROGRAM, BEND range, CC (for 0M), VOL CC
//           (decision 0035): notes go to the MIDI out port, nothing sounds here
//   every sounding type: the envelope ATTACK, DECAY, SUSTAIN, RELEASE and RPT
//                        (repeat: attack and decay cycle while held) (right column)
//   every type: TABLE, the table each note starts (right column; decision 0042)
// Controls:
//   Up/Down        choose a setting (Left/Right: the other column)
//   A + Left/Right change by 1 (points: 1/256 of the sample)
//   A + Up/Down    change by 16 (root: an octave; points: 1/16 of the sample)
//   B + A          reset the setting to its default
//   L / R          previous / next instrument
//   START          audition the instrument (Sample: at its root; chips: C-4)
// Switching type keeps every type's settings (each has its own bytes); a type
// used for the first time starts from its defaults.

#include "tracker/ui/name_editor.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <cstdint>
#include <span>

namespace tracker::ui {

class InstrumentScreen : public Screen {
public:
    enum Field : int {
        Type = 0,
        Sample,
        Volume,
        Root,
        Fine,
        Start,
        End,
        Loop,
        LoopStart,
        Shape, // Pulse duty, Wave shape, Noise mode
        Sweep,
        Crush,
        Attack,
        Decay,
        Sustain,
        Release,
        Interp, // Sample: the resampler, CUBIC or SINC
        Morph,  // Wave: sweep through a drawn wave's frames
        Channel, // MIDI: 0-F
        Velocity,
        Program,
        Bend,
        Cc,
        VolumeCc,
        Table, // every type: the table each note starts (decision 0042)
        Repeat, // every sounding type: the envelope's attack and decay repeat while held (decision 0046)
        Name,   // every type (decision 0050)
        CephModel, // CEPH: synthesis model (CHORD, FOLD, SYNC, FM2, PLUCK, FORMANT, RING)
        Timbre,    // CEPH: primary tonal axis
        Color,     // CEPH: secondary tonal axis
        Mod,       // CEPH: internal mod-env depth on TIMBRE (signed)
        ModDecay,  // CEPH: internal mod-env decay time
        SharkVoices, // SHARK (decision 0073): how many saws, 1-9, odd
        SharkDetune, //        how far the outer ones are from the note
        SharkMix,    //        the side saws' level
        SharkSpread, //        stereo width
        FieldCount
    };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }
    void leave() override { names_.close(); } // leaving cancels a name being typed

    int instrument() const noexcept { return instrument_; }
    int field() const noexcept { return field_; }

    // Context: which instrument, and the track previews play on.
    void open(int instrument, int track) noexcept;

    // The settings the instrument's type shows, in Up/Down order.
    static std::span<const int> fieldsFor(engine::model::InstrumentType type) noexcept;
    // `field` if the type has it, else TYPE.
    static int fieldOn(int field, engine::model::InstrumentType type) noexcept;
    // The letter grid, open while a name is being typed.
    const NameEditor& names() const noexcept { return names_; }

private:
    void change(ScreenContext& ctx, int small, int big, bool isBig);
    void reset(ScreenContext& ctx);
    void changeType(ScreenContext& ctx, int delta);

    int instrument_ = 0;
    int field_ = Type;
    int track_ = 0;
    NameEditor names_;
};

} // namespace tracker::ui
