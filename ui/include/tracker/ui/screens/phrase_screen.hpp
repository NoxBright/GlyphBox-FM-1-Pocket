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
//   START          play this phrase on track 1 (or stop)
// Every change is an edit op through the document.

#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class PhraseScreen : public Screen {
public:
    enum Field : int { Note = 0, Instrument, Volume, FxAddress, FxValue, CmdId, CmdValue, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;

    int phrase() const noexcept { return phrase_; }
    int row() const noexcept { return row_; }
    int field() const noexcept { return field_; }
    void setPhrase(int phrase) noexcept;

    // The track a preview plays on (track 1 until the Chain screen sets context, M1.6b).
    static constexpr int kPreviewTrack = 0;

private:
    void insert(ScreenContext& ctx);
    void change(ScreenContext& ctx, int delta);
    void clear(ScreenContext& ctx);
    void remember(const engine::model::PhraseStep& s) noexcept;
    bool commit(ScreenContext& ctx, const engine::model::PhraseStep& s);

    int phrase_ = 0;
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
};

} // namespace tracker::ui
