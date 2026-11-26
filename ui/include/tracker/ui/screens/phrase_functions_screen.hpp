#pragma once

// The Phrase Functions screen (decision 0060), above the Phrase screen: SELECT+Up from
// Phrase, SELECT+Down back. Settings and actions for the whole phrase:
//   LENGTH     steps it plays, 1-16 (A+Left/Right 1, A+Up/Down 4; B+A 16). The chain
//              moves on after the last; the steps after it stay, unplayed.
//   BEATS      rows per beat line on the Phrase screen, 1-16 (B+A 4): with LENGTH, the
//              time signature you see, e.g. 12 steps in 3s. Timing stays the groove's.
//   CMD        a command every note plays with when its step has none of its own:
//              A inserts the last used, A+Left/Right picks, B+A clears; then its value.
//   TRANSPOSE  moves every note of the phrase: A+Left/Right a semitone, A+Up/Down an
//              octave. Refused if a note would leave C-0..B-9.
//   BOUNCE     A renders the phrase once on its track, with its tail, to a WAV in the
//              bounces folder with a marker at each note, and loads it as a new Sample
//              instrument sliced at the notes: a kit (decision 0063).
// L/R previous/next phrase; START plays the phrase. Every change is an edit op.

#include "tracker/ui/shell/screen.hpp"

#include <cstdint>
#include <string>

namespace tracker::ui {

class PhraseFunctionsScreen : public Screen {
public:
    enum Field : int { Length = 0, Beat, CmdId, CmdValue, Transpose, Bounce, FieldCount };

    void open(int phrase, int track) noexcept;
    void leave() override { message_.clear(); } // also on Undo: "4 HITS TO ..." would no longer be true

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playPhrase(track_, phrase_); }
    int currentTrack() const override { return track_; }

    int phrase() const noexcept { return phrase_; }
    int field() const noexcept { return field_; }
    const std::string& message() const noexcept { return message_; }

private:
    void change(ScreenContext& ctx, Direction d);
    void transpose(ScreenContext& ctx, int semitones);
    void bounce(ScreenContext& ctx);

    int phrase_ = 0;
    int track_ = 0;
    int field_ = Length;
    std::uint8_t lastCmd_ = 0;      // 0: the first command in the table
    std::uint8_t lastCmdValue_ = 0;
    std::string message_;
    bool messageOk_ = false; // a report (BOUNCE), not a warning
};

} // namespace tracker::ui
