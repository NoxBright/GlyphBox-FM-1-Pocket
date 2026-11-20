#include "tracker/ui/screens/mixer_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/ui/fx_text.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using engine::EffectInfo;
using engine::ParamInfo;
using screen_util::hexDigit;

constexpr int kDecodeRow = kRows - 1;
constexpr int kStripRows[5] = {3, 4, 5, 6, 7};
constexpr std::string_view kStripLabels[5] = {"VOLUME", "PAN", "SEND A", "SEND B", "WIDTH"};
constexpr int kMeterTop = 9;
constexpr int kMeterRows = 5;
constexpr int kBusRow[kMixerSlots] = {16, 18, 20}; // value rows; names on the row above
constexpr std::string_view kBusLabels[kMixerSlots] = {"DELAY", "REVERB", "MASTER"};
constexpr std::string_view kBusShort[kMixerSlots][8] = {
    {"TIME", "FDBK", "TONE", "RET"},
    {"SIZE", "DAMP", "PRE", "RET"},
    {"LOW", "MID", "FRQ", "HI", "DRV", "CEL", "REL", "VOL"}};

int trackCol(int t) noexcept { return 8 + t * 4; }
int busCol(int slot, int i) noexcept { return slot == kMaster ? 8 + i * 4 : 8 + i * 6; }

const ParamInfo& infoOf(const MixerScreen::Cell& c) noexcept
{
    return c.track >= 0 ? engine::stripInfo().params[static_cast<std::size_t>(c.param)]
                        : engine::mixerInfo(c.slot).params[static_cast<std::size_t>(c.param)];
}

std::uint8_t storedOf(const Song& song, const MixerScreen::Cell& c) noexcept
{
    return c.track >= 0 ? song.racks[static_cast<std::size_t>(c.track)].strip.params[static_cast<std::size_t>(c.param)]
                        : song.mixer.slots[static_cast<std::size_t>(c.slot)].params[static_cast<std::size_t>(c.param)];
}

// The live value if telemetry has one, else the stored value.
std::uint8_t liveOf(const ScreenContext& ctx, const MixerScreen::Cell& c, std::uint8_t stored) noexcept
{
    if (c.track >= 0) {
        return ctx.telemetry.rack.valid ? ctx.telemetry.rack.values[static_cast<std::size_t>(c.track)][0][static_cast<std::size_t>(c.param)]
                                        : stored;
    }
    return ctx.telemetry.mixer.valid ? ctx.telemetry.mixer.values[static_cast<std::size_t>(c.slot)][static_cast<std::size_t>(c.param)]
                                     : stored;
}

} // namespace

const std::vector<MixerScreen::Cell>& MixerScreen::layout()
{
    static const std::vector<Cell> cells = [] {
        std::vector<Cell> v;
        for (int p = 0; p < 5; ++p) {
            for (int t = 0; t < kTrackCount; ++t) {
                v.push_back({t, 0, p, trackCol(t), kStripRows[p]});
            }
        }
        for (int slot = 0; slot < kMixerSlots; ++slot) {
            for (int i = 0; i < engine::mixerInfo(slot).paramCount; ++i) {
                v.push_back({-1, slot, i, busCol(slot, i), kBusRow[slot]});
            }
        }
        return v;
    }();
    return cells;
}

MixerScreen::MixerScreen() : cells_(layout()) {}

// The nearest value in direction `d`: along the row for Left/Right, the
// nearest row (then the nearest column) for Up/Down.
void MixerScreen::move(Direction d) noexcept
{
    const Cell& from = cells_[static_cast<std::size_t>(cursor_)];
    int best = cursor_;
    long bestScore = 1L << 30;
    for (std::size_t i = 0; i < cells_.size(); ++i) {
        const Cell& c = cells_[i];
        long score = -1;
        if (d == Direction::Left && c.row == from.row && c.col < from.col) {
            score = from.col - c.col;
        } else if (d == Direction::Right && c.row == from.row && c.col > from.col) {
            score = c.col - from.col;
        } else if (d == Direction::Up && c.row < from.row) {
            score = (from.row - c.row) * 1000L + std::abs(c.col - from.col);
        } else if (d == Direction::Down && c.row > from.row) {
            score = (c.row - from.row) * 1000L + std::abs(c.col - from.col);
        }
        if (score >= 0 && score < bestScore) {
            bestScore = score;
            best = static_cast<int>(i);
        }
    }
    cursor_ = best;
}

void MixerScreen::handle(const Action& a, ScreenContext& ctx)
{
    const Cell& c = cells_[static_cast<std::size_t>(cursor_)];
    const auto write = [&](std::uint8_t v) {
        ctx.doc.edit(c.track >= 0 ? setRackParam(ctx.doc.song(), c.track, 0, c.param, v)
                                  : setMixerParam(ctx.doc.song(), c.slot, c.param, v));
    };
    switch (a.type) {
    case ActionType::Move: move(a.dir); break;
    case ActionType::PageJump:
        for (int i = 0; i < 8; ++i) {
            move(a.dir);
        }
        break;
    case ActionType::ValueChange: {
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
        write(static_cast<std::uint8_t>(std::clamp(storedOf(ctx.doc.song(), c) + sign * (big ? 16 : 1), 0, 0xFF)));
        break;
    }
    case ActionType::Cut: write(infoOf(c).defaultValue); break;
    default: break;
    }
}

void MixerScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Cell& cur = cells_[static_cast<std::size_t>(cursor_)];
    drawTextAt(fb, 0, 0, "MIXER", Colour::Title);

    for (int t = 0; t < kTrackCount; ++t) {
        drawTextAt(fb, trackCol(t), 2, hexDigit(t + 1), cur.track == t ? Colour::Title : Colour::Label);
    }
    for (int p = 0; p < 5; ++p) {
        drawTextAt(fb, 0, kStripRows[p], kStripLabels[p], cur.track >= 0 && cur.param == p ? Colour::Text : Colour::Label);
    }
    for (int slot = 0; slot < kMixerSlots; ++slot) {
        const EffectInfo& info = engine::mixerInfo(slot);
        drawTextAt(fb, 0, kBusRow[slot], kBusLabels[slot], cur.track < 0 && cur.slot == slot ? Colour::Text : Colour::Label);
        for (int i = 0; i < info.paramCount; ++i) {
            drawTextAt(fb, busCol(slot, i), kBusRow[slot] - 1, kBusShort[slot][i], Colour::Empty);
        }
    }

    // Values: stored hex; in the play colour when the FX column has them elsewhere right now.
    for (const Cell& c : cells_) {
        const std::uint8_t v = storedOf(song, c);
        const std::uint8_t live = liveOf(ctx, c, v);
        const bool neutral = v == infoOf(c).defaultValue;
        drawTextAt(fb, c.col, c.row, hex2(live).view(), live != v ? Colour::Play : neutral ? Colour::Text : Colour::Value);
    }

    // Track meters: -48 .. 0 dB over five rows.
    const int top = cellY(kMeterTop);
    const int h = kMeterRows * kCellH;
    for (int t = 0; t < kTrackCount; ++t) {
        const int x = cellX(trackCol(t));
        fb.rectOutline({x - 1, top - 1, 2 * kCellW, h + 2}, Colour::Grid);
        const float peak = ctx.telemetry.tracks[static_cast<std::size_t>(t)].peak;
        const float db = peak > 0.0f ? 20.0f * std::log10(peak) : -100.0f;
        const int filled = std::clamp(static_cast<int>((db + 48.0f) / 48.0f * static_cast<float>(h)), 0, h);
        for (int y = 0; y < filled; ++y) {
            const Colour c = y > h * 9 / 10 ? Colour::MeterPeak : y > h * 6 / 10 ? Colour::MeterMid : Colour::Meter;
            fb.hline(x, top + h - 1 - y, 2 * kCellW - 2, c);
        }
    }
    if (ctx.telemetry.mixer.valid && ctx.telemetry.mixer.limiterDb > 0.05f) {
        char text[24];
        std::snprintf(text, sizeof(text), "LIMITING -%.1fDB", static_cast<double>(ctx.telemetry.mixer.limiterDb));
        drawTextAt(fb, 0, 22, text, Colour::Warn);
    }

    drawCursor(fb, cur.col, cur.row, hex2(storedOf(song, cur)).view());

    // Decode line: what the value is, and its FX column address.
    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    const ParamInfo& p = infoOf(cur);
    char text[48];
    if (cur.track >= 0) {
        std::snprintf(text, sizeof(text), "T%d %.*s %s  FX 0%X", cur.track + 1, static_cast<int>(p.name.size()), p.name.data(),
                      paramText(p, storedOf(song, cur)).c_str(), cur.param);
    } else {
        constexpr std::string_view names[3] = {"SEND A", "SEND B", "MASTER"};
        std::snprintf(text, sizeof(text), "%.*s %.*s %s  FX %X%X", static_cast<int>(names[cur.slot].size()),
                      names[cur.slot].data(), static_cast<int>(p.name.size()), p.name.data(),
                      paramText(p, storedOf(song, cur)).c_str(), kFxSlotBusA + cur.slot, cur.param);
    }
    drawTextAt(fb, 0, kDecodeRow, std::string_view(text).substr(0, static_cast<std::size_t>(kCols)), Colour::Text);
}

} // namespace tracker::ui
