#pragma once

// The Song screen (DESIGN.md §3.3, §4): 256 rows x 8 tracks of chain numbers,
// 16 rows visible, scrolling with the cursor. Every track plays on its own, so
// each has its own play marker.
//   D-pad          move (row, track)
//   A              on an empty cell: insert the last chain used
//   A + Left/Right change by 1;  A + Up/Down by 16
//   B + A          clear the cell
//   B + Up/Down    jump 16 rows;  B + Left/Right: first/last track
//   START          play the song from the cursor row (or stop)
//   SELECT + Right open the chain under the cursor

#include "tracker/ui/screens/selection.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <cstdint>

namespace tracker::ui {

class SongScreen : public Screen {
public:
    static constexpr int kVisibleRows = 16;

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }
    void leave() override { sel_.end(); }

    int row() const noexcept { return row_; }
    const Selection& selection() const noexcept { return sel_; }
    int track() const noexcept { return track_; }
    int top() const noexcept { return top_; }

    // The chain under the cursor, or kEmpty.
    std::uint8_t chainAtCursor(const engine::model::Song& song) const noexcept;

private:
    void setRow(int row) noexcept;
    void commit(ScreenContext& ctx, std::uint8_t chain);
    void paste(ScreenContext& ctx);
    void clone(ScreenContext& ctx, bool deep);

    int row_ = 0;
    int track_ = 0;
    int top_ = 0; // first visible row
    std::uint8_t lastChain_ = 0x00;

    Selection sel_;
    Clipboard<engine::model::SongRow> clip_;
};

} // namespace tracker::ui
