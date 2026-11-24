#include "tracker/ui/screens/groove_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using screen_util::hexDigit;

constexpr int kFirstRow = 3;
constexpr int kValueCol = 2;
constexpr int kBarCol = 5;
constexpr int kDecodeRow = kRows - 1;

// Steps that play: those before the first 00.
int activeSteps(const Groove& g) noexcept
{
    int n = 0;
    while (n < kGrooveSteps && g.ticks[static_cast<std::size_t>(n)] != 0) {
        ++n;
    }
    return n;
}

// Ticks in one phrase: 16 steps through the groove, restarting it each phrase
// (as the sequencer does); an empty groove plays 6 per step.
int phraseTicks(const Groove& g) noexcept
{
    const int n = activeSteps(g);
    if (n == 0) {
        return kPhraseSteps * kDefaultTicksPerStep;
    }
    int total = 0;
    for (int i = 0; i < kPhraseSteps; ++i) {
        total += g.ticks[static_cast<std::size_t>(i % n)];
    }
    return total;
}

// Milliseconds for `ticks` at `bpm` (a tick is 60000 / (bpm x 24) ms).
int ms(int ticks, int bpm) noexcept { return ticks * 2500 / std::max(1, bpm); }

} // namespace

std::array<std::uint8_t, kGrooveSteps> normalisedGroove(const Groove& g) noexcept
{
    std::array<std::uint8_t, kGrooveSteps> out = g.ticks;
    const int n = activeSteps(g);
    if (n == 0) {
        return out;
    }
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += g.ticks[static_cast<std::size_t>(i)];
    }
    const int target = n * kDefaultTicksPerStep;
    // Scale each step by target / sum; round down, then hand the ticks left over to the
    // steps that lost the most (largest remainder), so the sum is exactly the target.
    std::array<int, kGrooveSteps> whole{};
    std::array<int, kGrooveSteps> remainder{};
    // A step is 1 to kMaxTicks ticks: one scaled past the top is cut there first, and its
    // ticks are shared with the others below, so the sum still comes out exact (the
    // target, 6 a step, always fits: kMaxTicks is far above 6).
    constexpr int kMax = GrooveScreen::kMaxTicks;
    int given = 0;
    for (int i = 0; i < n; ++i) {
        const int scaled = g.ticks[static_cast<std::size_t>(i)] * target;
        whole[static_cast<std::size_t>(i)] = std::clamp(scaled / sum, 1, kMax);
        remainder[static_cast<std::size_t>(i)] = scaled / sum >= kMax ? -2 : scaled % sum;
        given += whole[static_cast<std::size_t>(i)];
    }
    while (given < target) {
        // The step with room that lost the most to rounding; after those, the longest with room.
        int best = -1;
        for (int i = 0; i < n; ++i) {
            const auto at = static_cast<std::size_t>(i);
            if (whole[at] >= kMax) {
                continue;
            }
            if (best < 0) {
                best = i;
                continue;
            }
            const auto b = static_cast<std::size_t>(best);
            if (remainder[at] > remainder[b] || (remainder[at] == remainder[b] && g.ticks[at] > g.ticks[b])) {
                best = i;
            }
        }
        if (best < 0) {
            break; // every step full (cannot happen: 6 a step fits)
        }
        ++whole[static_cast<std::size_t>(best)];
        remainder[static_cast<std::size_t>(best)] = -1;
        ++given;
    }
    while (given > target) { // only when steps had to be raised to 1: take from the longest
        int best = 0;
        for (int i = 1; i < n; ++i) {
            if (whole[static_cast<std::size_t>(i)] > whole[static_cast<std::size_t>(best)]) {
                best = i;
            }
        }
        --whole[static_cast<std::size_t>(best)];
        --given;
    }
    for (int i = 0; i < n; ++i) {
        out[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(std::clamp(whole[static_cast<std::size_t>(i)], 1, GrooveScreen::kMaxTicks));
    }
    return out;
}

void GrooveScreen::normalise(ScreenContext& ctx)
{
    const Groove& g = ctx.doc.song().grooves[static_cast<std::size_t>(groove_)];
    const auto next = normalisedGroove(g);
    for (int i = 0; i < kGrooveSteps; ++i) {
        if (next[static_cast<std::size_t>(i)] != g.ticks[static_cast<std::size_t>(i)]) {
            ctx.doc.edit(setGrooveTicks(ctx.doc.song(), groove_, i, next[static_cast<std::size_t>(i)]));
        }
    }
}

void GrooveScreen::set(ScreenContext& ctx, int ticks)
{
    if (ctx.doc.edit(setGrooveTicks(ctx.doc.song(), groove_, row_, static_cast<std::uint8_t>(ticks))) && ticks > 0) {
        last_ = static_cast<std::uint8_t>(ticks);
    }
}

void GrooveScreen::handle(const Action& a, ScreenContext& ctx)
{
    const int ticks = ctx.doc.song().grooves[static_cast<std::size_t>(groove_)].ticks[static_cast<std::size_t>(row_)];
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up) {
            row_ = std::max(0, row_ - 1);
        } else if (a.dir == Direction::Down) {
            row_ = std::min(kGrooveSteps - 1, row_ + 1);
        }
        break;
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            row_ = std::max(0, row_ - 4);
        } else if (a.dir == Direction::Down) {
            row_ = std::min(kGrooveSteps - 1, row_ + 4);
        }
        break;
    case ActionType::PrevItem: groove_ = std::max(0, groove_ - 1); break;
    case ActionType::NextItem: groove_ = std::min(kGrooveCount - 1, groove_ + 1); break;
    case ActionType::Confirm:
        if (ticks == 0) {
            set(ctx, last_);
        }
        break;
    case ActionType::ValueChange: {
        if (ticks == 0) {
            break;
        }
        const int delta = a.dir == Direction::Right ? 1 : a.dir == Direction::Left ? -1 : a.dir == Direction::Up ? 4 : -4;
        set(ctx, std::clamp(ticks + delta, 1, kMaxTicks));
        break;
    }
    case ActionType::Cut: set(ctx, 0); break;
    case ActionType::Paste: normalise(ctx); break; // SELECT + A (M5.D6)
    default: break;
    }
}

void GrooveScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Groove& g = song.grooves[static_cast<std::size_t>(groove_)];
    const int bpm = song.project.tempo;
    const int active = activeSteps(g);

    drawTextAt(fb, 0, 0, "GROOVE", Colour::Title);
    drawTextAt(fb, 7, 0, hex2(static_cast<std::uint8_t>(groove_)).view(), Colour::Value);
    if (groove_ == 0) {
        drawTextAt(fb, 10, 0, "EVERY TRACK'S DEFAULT", Colour::Label);
    }
    drawTextAt(fb, kValueCol, 2, "TK", Colour::Text);

    for (int i = 0; i < kGrooveSteps; ++i) {
        const int r = kFirstRow + i;
        const int t = g.ticks[static_cast<std::size_t>(i)];
        const bool plays = i < active;
        drawTextAt(fb, 0, r, hexDigit(i), i % 4 == 0 ? Colour::Text : Colour::Label);
        drawTextAt(fb, kValueCol, r, t == 0 ? std::string_view("00") : hex2(static_cast<std::uint8_t>(t)).view(),
                   t == 0 ? Colour::Empty : (plays ? Colour::Value : Colour::Label));
        if (t > 0) {
            // One pixel per tick: 6 ticks (a plain 16th) is one cell wide.
            const Rect bar{cellX(kBarCol), cellY(r) + 1, t * kCellW / kDefaultTicksPerStep, kCellH - 3};
            fb.fillRect(bar, plays ? Colour::Scope : Colour::Grid);
        }
    }
    const Hex2 cur = hex2(g.ticks[static_cast<std::size_t>(row_)]);
    drawCursor(fb, kValueCol, kFirstRow + row_, cur.view());

    // Summary.
    const int info = kFirstRow + kGrooveSteps + 1;
    char text[40];
    if (active == 0) {
        drawTextAt(fb, 0, info, "EMPTY: PLAYS 6 TICKS PER STEP", Colour::Label);
    } else {
        std::snprintf(text, sizeof(text), "%d STEP%s, LOOPING", active, active == 1 ? "" : "S");
        drawTextAt(fb, 0, info, text, Colour::Label);
        if (active == 2) {
            const int a = g.ticks[0];
            const int b = g.ticks[1];
            std::snprintf(text, sizeof(text), "SWING %d%%", a * 100 / (a + b));
            drawTextAt(fb, 20, info, text, Colour::Value);
        }
    }
    const int pt = phraseTicks(g);
    std::snprintf(text, sizeof(text), "PHRASE %d TICKS = %d MS", pt, ms(pt, bpm));
    drawTextAt(fb, 0, info + 1, text, Colour::Label);
    std::snprintf(text, sizeof(text), "AT %d BPM (24 TICKS = 1 BEAT)", bpm);
    drawTextAt(fb, 0, info + 2, text, Colour::Empty);

    // Decode line.
    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    const int t = g.ticks[static_cast<std::size_t>(row_)];
    std::snprintf(text, sizeof(text), "STEP %c", "0123456789ABCDEF"[row_]);
    drawTextAt(fb, 0, kDecodeRow, text, Colour::Label);
    if (t == 0) {
        drawTextAt(fb, 7, kDecodeRow, row_ < active ? "" : "00: THE GROOVE ENDS HERE", Colour::Empty);
    } else if (row_ >= active) {
        drawTextAt(fb, 7, kDecodeRow, "AFTER THE END: NOT PLAYED", Colour::Empty);
    } else {
        std::snprintf(text, sizeof(text), "%d TICKS = %d MS", t, ms(t, bpm));
        drawTextAt(fb, 7, kDecodeRow, text, Colour::Value);
    }
}

} // namespace tracker::ui
