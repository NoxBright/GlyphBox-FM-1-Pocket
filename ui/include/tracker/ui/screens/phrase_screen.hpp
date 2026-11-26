#pragma once

// The Phrase screen (DESIGN.md §4.1, §3.2): 16 steps of
//   S▶NOT IN VL FX   CMD
// edited with the controller grammar:
//   D-pad          move (column fields: note, instrument, volume, FX slot.param,
//                  FX value, CMD id, CMD value)
//   A              on an empty field: insert the last value used in that column
//   A + Left/Right change by 1 (note: semitone)
//   A + Up/Down    change by 16 (note: octave)
//   B + A          clear the field (on the note: note and instrument)
//   B + Up/Down    jump 4 steps; B + Left/Right: first/last field
//   L / R          previous / next phrase
//   START          play this phrase on its track (or stop): the track it was
//                  opened from on the Chain screen, track 1 by default
// Every change is an edit op through the document.

#include "tracker/ui/screens/selection.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class PhraseScreen : public Screen {
public:
    enum Field : int { Note = 0, Instrument, Volume, FxAddress, FxValue, CmdId, CmdValue, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }
    void leave() override // also on Undo: a COPIED or PASTED line would describe rows that changed
    {
        sel_.end();
        sel_.status.clear();
    }

    int phrase() const noexcept { return phrase_; }
    const Selection& selection() const noexcept { return sel_; }
    int row() const noexcept { return row_; }
    int field() const noexcept { return field_; }
    void setPhrase(int phrase) noexcept;

    // Context from the Chain screen: which phrase, and the track it plays on.
    void open(int phrase, int track) noexcept;

    // The instrument the cursor's step plays: its own, or the nearest set above it.
    std::uint8_t instrumentAtCursor(const engine::model::Song& song) const noexcept;

    // The table the cursor's step starts with 0Z, or kEmpty.
    std::uint8_t tableAtCursor(const engine::model::Song& song) const noexcept;

private:
    void insert(ScreenContext& ctx);
    void change(ScreenContext& ctx, int delta);
    void clear(ScreenContext& ctx);
    void remember(const engine::model::PhraseStep& s) noexcept;
    bool commit(ScreenContext& ctx, const engine::model::PhraseStep& s);

    int phrase_ = 0;
    int track_ = 0; // previews play here; FX decoding reads this track's rack
    int row_ = 0;
    int field_ = Note;

    // Last values used, inserted by A on an empty field (LSDJ-style).
    std::uint8_t lastNote_ = 48; // C-4
    std::uint8_t lastInstrument_ = 0x00;
    std::uint8_t lastVolume_ = 0xC0;
    std::uint8_t lastFxAddress_ = 0x00;
    std::uint8_t lastFxValue_ = 0x00;
    std::uint8_t lastCmd_ = 0x01;
    std::uint8_t lastCmdValue_ = 0x00;

    Selection sel_;
    Clipboard<engine::model::PhraseStep> clip_;
};

} // namespace tracker::ui
