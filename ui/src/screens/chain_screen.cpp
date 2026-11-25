#include "tracker/ui/screens/chain_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/queries.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using namespace screen_util;

constexpr int kFirstRow = 3;
constexpr int kDecodeRow = kRows - 1;
constexpr int kColStep = 0;
constexpr int kColMarker = 1;
constexpr int kColPhrase = 2;
constexpr int kColTranspose = 5;

int notesInPhrase(const engine::model::Phrase& p) noexcept
{
    int n = 0;
    for (const PhraseStep& s : p.steps) {
        n += s.note < kNoteCount ? 1 : 0;
    }
    return n;
}

// Selection groups: phrase, transpose.
constexpr int kGroupCount = 2;
constexpr int kGroupFrom[kGroupCount] = {2, 5};
constexpr int kGroupTo[kGroupCount] = {3, 6};

void copyGroups(const ChainStep& from, ChainStep& to, int g0, int g1) noexcept
{
    if (g0 <= 0 && 0 <= g1) to.phrase = from.phrase;
    if (g0 <= 1 && 1 <= g1) to.transpose = from.transpose;
}

void clearGroups(ChainStep& s, int g0, int g1) noexcept { copyGroups(ChainStep{}, s, g0, g1); }

} // namespace

void ChainScreen::open(int chain, int track, int songRow) noexcept
{
    chain_ = std::clamp(chain, 0, kChainCount - 1);
    track_ = std::clamp(track, 0, kTrackCount - 1);
    songRow_ = std::clamp(songRow, 0, kSongRows - 1);
}

std::uint8_t ChainScreen::phraseAtCursor(const Song& song) const noexcept
{
    return song.chains[static_cast<std::size_t>(chain_)].steps[static_cast<std::size_t>(row_)].phrase;
}

void ChainScreen::commit(ScreenContext& ctx, const ChainStep& s)
{
    if (ctx.doc.edit(setChainStep(ctx.doc.song(), chain_, row_, s)) && s.phrase < kPhraseCount) {
        lastPhrase_ = s.phrase;
    }
}

void ChainScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (blockAction(a, sel_, clip_, row_, field_, kGroupCount, ctx.doc.song().chains[static_cast<std::size_t>(chain_)].steps,
                    copyGroups, clearGroups,
                    [&](int r, const ChainStep& st) { ctx.doc.edit(setChainStep(ctx.doc.song(), chain_, r, st)); })) {
        return;
    }
    ChainStep s = ctx.doc.song().chains[static_cast<std::size_t>(chain_)].steps[static_cast<std::size_t>(row_)];
    switch (a.type) {
    case ActionType::Move:
        switch (a.dir) {
        case Direction::Up: row_ = std::max(0, row_ - 1); break;
        case Direction::Down: row_ = std::min(kChainSteps - 1, row_ + 1); break;
        case Direction::Left: field_ = std::max(0, field_ - 1); break;
        case Direction::Right: field_ = std::min(FieldCount - 1, field_ + 1); break;
        }
        break;
    case ActionType::PageJump:
        switch (a.dir) {
        case Direction::Up: row_ = std::max(0, row_ - 4); break;
        case Direction::Down: row_ = std::min(kChainSteps - 1, row_ + 4); break;
        case Direction::Left: field_ = 0; break;
        case Direction::Right: field_ = FieldCount - 1; break;
        }
        break;
    case ActionType::PrevItem: chain_ = std::max(0, chain_ - 1); break;
    case ActionType::NextItem: chain_ = std::min(kChainCount - 1, chain_ + 1); break;
    case ActionType::Confirm:
        if (field_ == Phrase && s.phrase == kEmpty) {
            s.phrase = lastPhrase_;
            commit(ctx, s);
        }
        break;
    case ActionType::ValueChange: {
        if (s.phrase == kEmpty) {
            break; // an empty step has nothing to change
        }
        const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        if (field_ == Phrase) {
            s.phrase = static_cast<std::uint8_t>(std::clamp(s.phrase + sign * (big ? 16 : 1), 0, kPhraseCount - 1));
        } else {
            s.transpose = static_cast<std::int8_t>(std::clamp(s.transpose + sign * (big ? 12 : 1), -128, 127));
        }
        commit(ctx, s);
        break;
    }
    case ActionType::Cut: ctx.doc.edit(setChainStep(ctx.doc.song(), chain_, row_, ChainStep{})); break;
    case ActionType::Clone: {
        // SELECT + L/R on a phrase: give this step its own copy of the phrase.
        if (field_ != Phrase || s.phrase == kEmpty) {
            break;
        }
        const int copy = firstFreePhrase(ctx.doc.song());
        if (copy < 0) {
            sel_.status = "NO FREE PHRASE LEFT";
            break;
        }
        const engine::model::Phrase source = ctx.doc.song().phrases[s.phrase];
        for (int i = 0; i < kPhraseSteps; ++i) {
            ctx.doc.edit(setPhraseStep(ctx.doc.song(), copy, i, source.steps[static_cast<std::size_t>(i)]));
        }
        // Its length, beat and command too (decision 0060).
        ctx.doc.edit(setPhraseSettings(ctx.doc.song(), copy, ctx.doc.song().phraseSettings[s.phrase]));
        const std::uint8_t from = s.phrase;
        s.phrase = static_cast<std::uint8_t>(copy);
        commit(ctx, s);
        sel_.status = "PHRASE " + std::string(hex2(from).view()) + " CLONED TO " + std::string(hex2(s.phrase).view());
        break;
    }
    default: break;
    }
}

void ChainScreen::play(ScreenContext& ctx) { ctx.transport.playChain(track_, chain_); }

void ChainScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Chain& chain = song.chains[static_cast<std::size_t>(chain_)];

    drawTextAt(fb, 0, 0, "CHAIN", Colour::Title);
    drawTextAt(fb, 6, 0, hex2(static_cast<std::uint8_t>(chain_)).view(), Colour::Value);
    drawTextAt(fb, 31, 0, "TRACK", Colour::Label);
    drawTextAt(fb, 37, 0, hexDigit(track_ + 1), Colour::Value);

    drawTextAt(fb, kColPhrase, 2, "PH", field_ == Phrase ? Colour::Text : Colour::Label);
    drawTextAt(fb, kColTranspose, 2, "TSP", field_ == Transpose ? Colour::Text : Colour::Label);

    // Steps a track is playing in this chain right now.
    bool playingStep[kChainSteps] = {};
    for (int t = 0; t < kTrackCount; ++t) {
        const TrackTelemetry& tt = ctx.telemetry.tracks[static_cast<std::size_t>(t)];
        if (tt.playing && tt.chainStep < kChainSteps && tt.chain == chain_) {
            playingStep[tt.chainStep] = true;
        }
    }

    if (sel_.active) {
        drawSelectionBlock(fb, kGroupFrom[sel_.left(field_)], kGroupTo[sel_.right(field_)], kFirstRow + sel_.top(row_),
                           kFirstRow + sel_.bottom(row_));
    }

    for (int i = 0; i < kChainSteps; ++i) {
        const int row = kFirstRow + i;
        const ChainStep& s = chain.steps[static_cast<std::size_t>(i)];
        const Colour stepColour = playingStep[i] ? Colour::Play : (i % 4 == 0 ? Colour::Text : Colour::Label);
        drawTextAt(fb, kColStep, row, hexDigit(i), stepColour);
        if (playingStep[i]) {
            drawTextAt(fb, kColMarker, row, kPlayMarker, Colour::Play);
        }
        const bool empty = s.phrase == kEmpty;
        drawTextAt(fb, kColPhrase, row, empty ? std::string_view("--") : hex2(s.phrase).view(),
                   empty ? Colour::Empty : Colour::Value);
        drawTextAt(fb, kColTranspose, row, hex2(static_cast<std::uint8_t>(s.transpose)).view(),
                   empty || s.transpose == 0 ? Colour::Empty : Colour::Value);
    }

    const ChainStep& cur = chain.steps[static_cast<std::size_t>(row_)];
    const bool empty = cur.phrase == kEmpty;
    // hex2() returns by value: its text lives until the end of each call below.
    if (field_ == Phrase) {
        drawCursor(fb, kColPhrase, kFirstRow + row_, empty ? std::string_view("--") : hex2(cur.phrase).view());
    } else {
        drawCursor(fb, kColTranspose, kFirstRow + row_, hex2(static_cast<std::uint8_t>(cur.transpose)).view());
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (drawSelectionStatus(fb, sel_, sel_.bottom(row_) - sel_.top(row_) + 1)) {
        // selection hint or the last block action's result
    } else if (field_ == Phrase) {
        drawTextAt(fb, 0, kDecodeRow, "PHRASE", Colour::Label);
        if (empty) {
            drawTextAt(fb, 7, kDecodeRow, "-- END OF CHAIN", Colour::Empty);
        } else {
            const int n = notesInPhrase(song.phrases[cur.phrase]);
            drawTextAt(fb, 7, kDecodeRow, hex2(cur.phrase).view(), Colour::Value);
            drawTextAt(fb, 10, kDecodeRow, hex2(static_cast<std::uint8_t>(n)).view(), Colour::Value);
            drawTextAt(fb, 13, kDecodeRow, n == 1 ? "NOTE" : "NOTES", Colour::Label);
        }
    } else {
        char text[16];
        std::snprintf(text, sizeof(text), "%+d", static_cast<int>(cur.transpose));
        drawTextAt(fb, 0, kDecodeRow, "TRANSPOSE", Colour::Label);
        drawTextAt(fb, 10, kDecodeRow, text, Colour::Value);
        drawTextAt(fb, 15, kDecodeRow, "SEMITONES", Colour::Label);
    }
}

} // namespace tracker::ui
