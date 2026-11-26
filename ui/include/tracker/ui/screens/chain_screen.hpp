#pragma once

// The Chain screen (DESIGN.md §4): 16 steps of (phrase, transpose).
//   S▶PH TSP
// A chain plays its phrases in order and ends at the first empty step.
//   D-pad          move (fields: phrase, transpose)
//   A              on an empty phrase: insert the last phrase used
//   A + Left/Right phrase or transpose by 1
//   A + Up/Down    phrase by 16, transpose by an octave (12 semitones)
//   B + A          clear the step (phrase and transpose)
//   B + Up/Down    jump 4 steps;  L / R: previous / next chain
//   START          play the song from the row this chain was opened from
//   SELECT + Right open the phrase under the cursor

#include "tracker/ui/screens/selection.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class ChainScreen : public Screen {
public:
    enum Field : int { Phrase = 0, Transpose, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }
    void leave() override // also on Undo: a COPIED or PASTED line would describe rows that changed
    {
        sel_.end();
        sel_.status.clear();
    }

    int chain() const noexcept { return chain_; }
    const Selection& selection() const noexcept { return sel_; }
    int row() const noexcept { return row_; }
    int field() const noexcept { return field_; }
    int songRow() const noexcept { return songRow_; }

    // Context from the Song screen: which chain, on which track, from which row.
    void open(int chain, int track, int songRow) noexcept;

    // The phrase under the cursor, or kEmpty.
    std::uint8_t phraseAtCursor(const engine::model::Song& song) const noexcept;

private:
    void commit(ScreenContext& ctx, const engine::model::ChainStep& s);

    int chain_ = 0;
    int row_ = 0;
    int field_ = Phrase;
    int track_ = 0;
    int songRow_ = 0;
    std::uint8_t lastPhrase_ = 0x00;

    Selection sel_;
    Clipboard<engine::model::ChainStep> clip_;
};

} // namespace tracker::ui
