#include "tracker/ui/screens/song_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/queries.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <string>
#include <vector>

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

// Selection groups are tracks.
void copyTracks(const SongRow& from, SongRow& to, int g0, int g1) noexcept
{
    for (int t = g0; t <= g1; ++t) {
        to.chain[static_cast<std::size_t>(t)] = from.chain[static_cast<std::size_t>(t)];
    }
}

void clearTracks(SongRow& r, int g0, int g1) noexcept { copyTracks(SongRow{}, r, g0, g1); }

std::string hexText(int v) { return std::string(hex2(static_cast<std::uint8_t>(v)).view()); }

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

// The copied block lands at the cursor: its first track on the cursor's track.
void SongScreen::paste(ScreenContext& ctx)
{
    sel_.status.clear();
    if (clip_.empty()) {
        sel_.status = "NOTHING COPIED YET";
        return;
    }
    int n = 0;
    for (std::size_t i = 0; i < clip_.rows.size() && row_ + static_cast<int>(i) < kSongRows; ++i) {
        for (int g = clip_.firstGroup; g <= clip_.lastGroup; ++g) {
            const int t = track_ + g - clip_.firstGroup;
            if (t < kTrackCount) {
                ctx.doc.edit(setSongCell(ctx.doc.song(), row_ + static_cast<int>(i), t,
                                         clip_.rows[i].chain[static_cast<std::size_t>(g)]));
            }
        }
        ++n;
    }
    sel_.status = rowsText("PASTED", n);
}

// SELECT + R: the cell gets a new chain with new copies of its phrases (deep);
// SELECT + L: a new chain that plays the same phrases (shallow).
void SongScreen::clone(ScreenContext& ctx, bool deep)
{
    const Song& song = ctx.doc.song();
    const std::uint8_t source = chainAtCursor(song);
    if (source == kEmpty) {
        return;
    }
    const int chain = firstFreeChain(song);
    if (chain < 0) {
        sel_.status = "NO FREE CHAIN LEFT";
        return;
    }
    Chain copy = song.chains[source];
    std::vector<int> taken;
    if (deep) {
        // Find every new phrase first, so nothing changes if one is missing.
        std::vector<std::pair<int, int>> map; // source phrase -> new phrase
        for (ChainStep& s : copy.steps) {
            if (s.phrase >= kPhraseCount) {
                continue;
            }
            auto it = std::find_if(map.begin(), map.end(), [&](const auto& m) { return m.first == s.phrase; });
            if (it == map.end()) {
                const int p = firstFreePhrase(song, taken);
                if (p < 0) {
                    sel_.status = "NO FREE PHRASE LEFT";
                    return;
                }
                taken.push_back(p);
                map.emplace_back(s.phrase, p);
                it = map.end() - 1;
            }
            s.phrase = static_cast<std::uint8_t>(it->second);
        }
        for (const auto& [from, to] : map) {
            const Phrase phrase = ctx.doc.song().phrases[static_cast<std::size_t>(from)];
            for (int i = 0; i < kPhraseSteps; ++i) {
                ctx.doc.edit(setPhraseStep(ctx.doc.song(), to, i, phrase.steps[static_cast<std::size_t>(i)]));
            }
            // Its length, beat and command too (decision 0060).
            const PhraseSettings settings = ctx.doc.song().phraseSettings[static_cast<std::size_t>(from)];
            ctx.doc.edit(setPhraseSettings(ctx.doc.song(), to, settings));
        }
    }
    for (int i = 0; i < kChainSteps; ++i) {
        ctx.doc.edit(setChainStep(ctx.doc.song(), chain, i, copy.steps[static_cast<std::size_t>(i)]));
    }
    commit(ctx, static_cast<std::uint8_t>(chain));
    sel_.status = "CHAIN " + hexText(source) + (deep ? " AND " + std::to_string(taken.size()) + " PHRASES" : std::string()) +
                  " CLONED TO " + hexText(chain);
}

void SongScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (a.type == ActionType::Paste && !sel_.active) {
        paste(ctx);
        return;
    }
    if (blockAction(a, sel_, clip_, row_, track_, kTrackCount, ctx.doc.song().rows, copyTracks, clearTracks,
                    [&](int r, const SongRow& x) {
                        for (int t = 0; t < kTrackCount; ++t) {
                            const std::uint8_t c = x.chain[static_cast<std::size_t>(t)];
                            if (ctx.doc.song().rows[static_cast<std::size_t>(r)].chain[static_cast<std::size_t>(t)] != c) {
                                ctx.doc.edit(setSongCell(ctx.doc.song(), r, t, c));
                            }
                        }
                    })) {
        return;
    }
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
    case ActionType::Clone: clone(ctx, a.dir == Direction::Right); break;
    case ActionType::PrevItem:
    case ActionType::NextItem: live_ = !live_; break;
    default: break;
    }
}

void SongScreen::play(ScreenContext& ctx)
{
    if (!live_) {
        ctx.transport.playSong(row_);
        return;
    }
    // Live: the cell's chain next on its track; an empty cell or the chain
    // already playing stops the track. Asking again for what is queued moves a
    // playing track's change up to its next phrase (decision 0043); asking a
    // third time (or a second, for an idle track) cancels it.
    const TrackTelemetry& tt = ctx.telemetry.tracks[static_cast<std::size_t>(track_)];
    const bool live = ctx.telemetry.mode == engine::PlayMode::Live;
    const bool livePlaying = live && tt.playing;
    int target = row_;
    if (chainAtCursor(ctx.doc.song()) == kEmpty || (livePlaying && tt.songRow == row_)) {
        target = engine::kLiveStop;
    }
    if (live && tt.queued == target) {
        if (livePlaying && !tt.queuedAtPhrase) {
            ctx.transport.queueLive(track_, target, true);
            return;
        }
        target = engine::kLiveNone;
    }
    ctx.transport.queueLive(track_, target, false);
}

void SongScreen::queueRow(ScreenContext& ctx) { ctx.transport.queueLiveRow(row_); }

void SongScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    drawTextAt(fb, 0, 0, live_ ? "LIVE" : "SONG", live_ ? Colour::Play : Colour::Title);
    const bool livePlay = ctx.telemetry.mode == engine::PlayMode::Live;

    for (int t = 0; t < kTrackCount; ++t) {
        drawTextAt(fb, chainCol(t), 2, hexDigit(t + 1), t == track_ ? Colour::Title : Colour::Label);
    }

    if (sel_.active) {
        const int from = std::max(sel_.top(row_), top_);
        const int to = std::min(sel_.bottom(row_), top_ + kVisibleRows - 1);
        if (from <= to) {
            drawSelectionBlock(fb, chainCol(sel_.left(track_)), chainCol(sel_.right(track_)) + 1, kFirstRow + from - top_,
                               kFirstRow + to - top_);
        }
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
            if (tt.playing && tt.songRow == r && (ctx.telemetry.mode == engine::PlayMode::Song || livePlay)) {
                const bool stopping = livePlay && tt.queued == engine::kLiveStop;
                drawTextAt(fb, markerCol(t), screenRow, kPlayMarker, stopping ? Colour::Warn : Colour::Play);
            } else if (livePlay && tt.queued == r) {
                drawTextAt(fb, markerCol(t), screenRow, kPlayMarker, Colour::Accent2); // queued next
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
    if (live_) {
        // What the cursor's track does next.
        const std::int16_t q = livePlay ? ctx.telemetry.tracks[static_cast<std::size_t>(track_)].queued : engine::kLiveNone;
        drawTextAt(fb, 15, 20, "NEXT", Colour::Label);
        if (q != engine::kLiveNone && ctx.telemetry.tracks[static_cast<std::size_t>(track_)].queuedAtPhrase) {
            drawTextAt(fb, 27, 20, "AT PHRASE", Colour::Accent2);
        }
        if (q >= 0) {
            drawTextAt(fb, 20, 20, "ROW", Colour::Label);
            drawTextAt(fb, 24, 20, hex2(static_cast<std::uint8_t>(q)).view(), Colour::Accent2);
        } else if (q == engine::kLiveStop) {
            drawTextAt(fb, 20, 20, "STOP", Colour::Warn);
        } else {
            const bool playing = livePlay && ctx.telemetry.tracks[static_cast<std::size_t>(track_)].playing;
            drawTextAt(fb, 20, 20, playing ? "LOOP" : "--", Colour::Empty);
        }
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (drawSelectionStatus(fb, sel_, sel_.bottom(row_) - sel_.top(row_) + 1)) {
        // selection hint or the last block action's result
    } else if (cell == kEmpty) {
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
