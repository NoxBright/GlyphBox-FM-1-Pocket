#pragma once

// The Table screen (DESIGN.md §3.3, decision 0020): 16 rows, played one per
// tick while a table runs on a track (started by 0Z):
//   R▶VL TSP FX   CMD
// VL volume (like the phrase Volume column), TSP transpose in semitones from
// the playing note, FX and CMD as in a phrase (ZB jumps to a row of the table).
// Same grammar as the Phrase screen:
//   A on an empty field inserts the last value; A + Left/Right ±1, A + Up/Down
//   ±16 (transpose: ±12); B + A clears (transpose: back to 0); B + Up/Down jump
//   4 rows; L / R previous / next table.
//   START auditions the table: one note of the current instrument (at its root)
//   with the table running, on the current track, until stopped.
// Reached with SELECT + Right from the Instrument screen; it opens the table of
// the phrase step the cursor was on, if that step has 0Z.
// RATE (Up from row 0; decision 0044): each row lasts 01-10 ticks (01 = every tick).

#include "tracker/ui/screens/selection.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class TableScreen : public Screen {
public:
    enum Field : int { Volume = 0, Transpose, FxAddress, FxValue, CmdId, CmdValue, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }
    void leave() override // also on Undo: a COPIED or PASTED line would describe rows that changed
    {
        sel_.end();
        sel_.status.clear();
    }

    int table() const noexcept { return table_; }
    int row() const noexcept { return row_; } // -1: the RATE field above the rows
    int field() const noexcept { return field_; }

    // Context: which table, the track to audition on, and the instrument to audition with.
    void open(int table, int track, int instrument) noexcept;

private:
    void insert(ScreenContext& ctx);
    void change(ScreenContext& ctx, int delta);
    void clear(ScreenContext& ctx);
    void changeRate(ScreenContext& ctx, int delta); // 0: back to one row per tick
    bool commit(ScreenContext& ctx, const engine::model::TableStep& s);

    int table_ = 0;
    int track_ = 0;
    int instrument_ = 0;
    int row_ = 0;
    int field_ = Volume;

    std::uint8_t lastVolume_ = 0xC0;
    std::uint8_t lastFxAddress_ = 0x00;
    std::uint8_t lastFxValue_ = 0x00;
    std::uint8_t lastCmd_ = 0x01;
    std::uint8_t lastCmdValue_ = 0x00;

    Selection sel_;
    Clipboard<engine::model::TableStep> clip_;
};

} // namespace tracker::ui
