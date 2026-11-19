#include "tracker/ui/screens/song_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using namespace screen_util;

constexpr int kFirstRow = 3;
constexpr int kDecodeRow = kRows - 1;
constexpr int markerCol(int t) { return 3 + 4 * t; }
constexpr int chainCol(int t) { return 4 + 4 * t; }

int phrasesInChain(const Chain& c) noexcept
{
    int n = 0;
    while (n < kChainSteps && c.steps[static_cast<std::size_t>(n)].phrase < kPhraseCount) {
        ++n;
    }
    return n;
}

} // namespace

std::uint8_t SongScreen::chainAtCursor(const Song& song) const noexcept
{
    return song.rows[static_cast<std::size_t>(row_)].chain[static_cast<std::size_t>(track_)];
}

void SongScreen::setRow(int row) noexcept
{
    row_ = std::clamp(row, 0, kSongRows - 1);
    // Keep the cursor inside the visible window.
    if (row_ < top_) {
        top_ = row_;
    } else if (row_ >= top_ + kVisibleRows) {
        top_ = row_ - kVisibleRows + 1;
    }
}

void SongScreen::commit(ScreenContext& ctx, std::uint8_t chain)
{
    if (ctx.doc.edit(setSongCell(ctx.doc.song(), row_, track_, chain)) && chain < kChainCount) {
        lastChain_ = chain;
    }
}

void SongScreen::handle(const Action& a, ScreenContext& ctx)
{
    const std::uint8_t cell = chainAtCursor(ctx.doc.song());
    switch (a.type) {
    case ActionType::Move:
        switch (a.dir) {
        case Direction::Up: setRow(row_ - 1); break;
        case Direction::Down: setRow(row_ + 1); break;
        case Direction::Left: track_ = std::max(0, track_ - 1); break;
        case Direction::Right: track_ = std::min(kTrackCount - 1, track_ + 1); break;
        }
        break;
    case ActionType::PageJump:
        switch (a.dir) {
        case Direction::Up: setRow(row_ - kVisibleRows); break;
        case Direction::Down: setRow(row_ + kVisibleRows); break;
        case Direction::Left: track_ = 0; break;
        case Direction::Right: track_ = kTrackCount - 1; break;
        }
        break;
    case ActionType::Confirm:
        if (cell == kEmpty) {
            commit(ctx, lastChain_);
        }
        break;
    case ActionType::ValueChange: {
        if (cell == kEmpty) {
            break;
        }
        const int delta = a.dir == Direction::Right ? 1 : a.dir == Direction::Left ? -1 : a.dir == Direction::Up ? 16 : -16;
        commit(ctx, static_cast<std::uint8_t>(std::clamp(cell + delta, 0, kChainCount - 1)));
        break;
    }
    case ActionType::Cut: ctx.doc.edit(setSongCell(ctx.doc.song(), row_, track_, kEmpty)); break;
    default: break;
    }
}

void SongScreen::play(ScreenContext& ctx) { ctx.transport.playSong(row_); }

void SongScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    drawTextAt(fb, 0, 0, "SONG", Colour::Title);

    for (int t = 0; t < kTrackCount; ++t) {
        drawTextAt(fb, chainCol(t), 2, hexDigit(t + 1), t == track_ ? Colour::Title : Colour::Label);
    }

    for (int i = 0; i < kVisibleRows; ++i) {
        const int r = top_ + i;
        if (r >= kSongRows) {
            break;
        }
        const int screenRow = kFirstRow + i;
        drawTextAt(fb, 0, screenRow, hex2(static_cast<std::uint8_t>(r)).view(), r % 4 == 0 ? Colour::Text : Colour::Label);
        for (int t = 0; t < kTrackCount; ++t) {
            const TrackTelemetry& tt = ctx.telemetry.tracks[static_cast<std::size_t>(t)];
            if (tt.playing && tt.songRow == r) {
                drawTextAt(fb, markerCol(t), screenRow, kPlayMarker, Colour::Play);
            }
            const std::uint8_t c = song.rows[static_cast<std::size_t>(r)].chain[static_cast<std::size_t>(t)];
            drawTextAt(fb, chainCol(t), screenRow, c == kEmpty ? std::string_view("--") : hex2(c).view(),
                       c == kEmpty ? Colour::Empty : Colour::Value);
        }
    }

    const std::uint8_t cell = chainAtCursor(song);
    drawCursor(fb, chainCol(track_), kFirstRow + (row_ - top_), cell == kEmpty ? std::string_view("--") : hex2(cell).view());

    // Context: where the cursor is.
    drawTextAt(fb, 0, 20, "TRACK", Colour::Label);
    drawTextAt(fb, 6, 20, hexDigit(track_ + 1), Colour::Value);
    drawTextAt(fb, 8, 20, "ROW", Colour::Label);
    drawTextAt(fb, 12, 20, hex2(static_cast<std::uint8_t>(row_)).view(), Colour::Value);

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (cell == kEmpty) {
        drawTextAt(fb, 0, kDecodeRow, "CHAIN", Colour::Label);
        drawTextAt(fb, 6, kDecodeRow, "-- EMPTY", Colour::Empty);
    } else {
        const int n = phrasesInChain(song.chains[cell]);
        drawTextAt(fb, 0, kDecodeRow, "CHAIN", Colour::Label);
        drawTextAt(fb, 6, kDecodeRow, hex2(cell).view(), Colour::Value);
        drawTextAt(fb, 9, kDecodeRow, hex2(static_cast<std::uint8_t>(n)).view(), Colour::Value);
        drawTextAt(fb, 12, kDecodeRow, n == 1 ? "PHRASE" : "PHRASES", Colour::Label);
        if (n == 0) {
            drawTextAt(fb, 20, kDecodeRow, "SILENT", Colour::Warn);
        }
    }
}

} // namespace tracker::ui
