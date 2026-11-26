#include "tracker/ui/screens/table_screen.hpp"

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/ui/command_text.hpp"
#include "tracker/ui/fx_text.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using screen_util::hexDigit;

constexpr int kFirstRow = 3;
constexpr int kRateCol = 16; // the RATE value, on the title row (decision 0044)
constexpr int kDecodeRow = kRows - 1;
constexpr int kFieldCol[TableScreen::FieldCount] = {2, 5, 9, 11, 14, 16};
constexpr int kFieldWidth[TableScreen::FieldCount] = {2, 3, 2, 2, 2, 2};

bool fieldEmpty(const TableStep& s, int field) noexcept
{
    switch (field) {
    case TableScreen::Volume: return (s.flags & kStepHasVolume) == 0;
    case TableScreen::Transpose: return false; // always has a value (0 = none)
    case TableScreen::FxAddress:
    case TableScreen::FxValue: return s.fxAddress == kEmpty;
    case TableScreen::CmdId:
    case TableScreen::CmdValue: return s.cmd == kCmdNone;
    default: return true;
    }
}

// "+03", "-12", "+00".
struct Signed3 {
    char text[5];
    std::string_view view() const noexcept { return {text, 3}; }
};

Signed3 signed3(int v) noexcept
{
    Signed3 s{};
    std::snprintf(s.text, sizeof(s.text), "%c%02d", v < 0 ? '-' : '+', std::min(99, std::abs(v)));
    return s;
}

// Selection groups: volume, transpose, FX, CMD.
constexpr int kGroupCount = 4;
constexpr int kGroupOf[TableScreen::FieldCount] = {0, 1, 2, 2, 3, 3};
constexpr int kGroupFrom[kGroupCount] = {2, 5, 9, 14};
constexpr int kGroupTo[kGroupCount] = {3, 7, 12, 17};

void copyGroups(const TableStep& from, TableStep& to, int g0, int g1) noexcept
{
    auto in = [&](int g) { return g >= g0 && g <= g1; };
    if (in(0)) {
        to.volume = from.volume;
        to.flags = static_cast<std::uint8_t>((to.flags & ~kStepHasVolume) | (from.flags & kStepHasVolume));
    }
    if (in(1)) to.transpose = from.transpose;
    if (in(2)) {
        to.fxAddress = from.fxAddress;
        to.fxValue = from.fxValue;
    }
    if (in(3)) {
        to.cmd = from.cmd;
        to.cmdValue = from.cmdValue;
    }
}

void clearGroups(TableStep& s, int g0, int g1) noexcept { copyGroups(TableStep{}, s, g0, g1); }

std::uint8_t rootNoteOf(const Song& song, int instrument) noexcept
{
    const Instrument& inst = song.instruments[static_cast<std::size_t>(instrument)];
    return inst.type == InstrumentType::Sample ? engine::readSampleParams(inst).rootNote : std::uint8_t{48};
}

} // namespace

void TableScreen::open(int table, int track, int instrument) noexcept
{
    table_ = std::clamp(table, 0, kTableCount - 1);
    track_ = std::clamp(track, 0, kTrackCount - 1);
    instrument_ = std::clamp(instrument, 0, kInstrumentCount - 1);
}

bool TableScreen::commit(ScreenContext& ctx, const TableStep& s)
{
    const bool ok = ctx.doc.edit(setTableStep(ctx.doc.song(), table_, row_, s));
    if (ok) {
        if (s.flags & kStepHasVolume) {
            lastVolume_ = s.volume;
        }
        if (s.fxAddress != kEmpty) {
            lastFxAddress_ = s.fxAddress;
            lastFxValue_ = s.fxValue;
        }
        if (s.cmd != kCmdNone) {
            lastCmd_ = s.cmd;
            lastCmdValue_ = s.cmdValue;
        }
    }
    return ok;
}

void TableScreen::insert(ScreenContext& ctx)
{
    TableStep s = ctx.doc.song().tables[static_cast<std::size_t>(table_)].steps[static_cast<std::size_t>(row_)];
    if (!fieldEmpty(s, field_)) {
        return; // A on a filled field just "grabs" it for A + D-pad
    }
    switch (field_) {
    case Volume:
        s.volume = lastVolume_;
        s.flags |= kStepHasVolume;
        break;
    case FxAddress:
    case FxValue:
        s.fxAddress = lastFxAddress_;
        s.fxValue = lastFxValue_;
        break;
    case CmdId:
    case CmdValue:
        s.cmd = lastCmd_;
        s.cmdValue = lastCmdValue_;
        break;
    default: return;
    }
    commit(ctx, s);
}

void TableScreen::change(ScreenContext& ctx, int delta)
{
    TableStep s = ctx.doc.song().tables[static_cast<std::size_t>(table_)].steps[static_cast<std::size_t>(row_)];
    if (fieldEmpty(s, field_)) {
        return;
    }
    const bool big = delta == 16 || delta == -16;
    switch (field_) {
    case Volume: s.volume = static_cast<std::uint8_t>(std::clamp(s.volume + delta, 0, 0xFF)); break;
    case Transpose: {
        const int step = big ? (delta > 0 ? 12 : -12) : delta;
        s.transpose = static_cast<std::int8_t>(std::clamp(s.transpose + step, -96, 96));
        break;
    }
    case FxAddress: s.fxAddress = static_cast<std::uint8_t>(std::clamp(s.fxAddress + delta, 0x00, 0xBF)); break;
    case FxValue: s.fxValue = static_cast<std::uint8_t>(std::clamp(s.fxValue + delta, 0, 0xFF)); break;
    case CmdId: {
        const int count = static_cast<int>(kCommands.size());
        const int at = commandIndex(s.cmd);
        const int step = big ? (delta > 0 ? 4 : -4) : delta;
        const int next = at < 0 ? 0 : std::clamp(at + step, 0, count - 1);
        s.cmd = kCommands[static_cast<std::size_t>(next)].id;
        break;
    }
    case CmdValue: s.cmdValue = static_cast<std::uint8_t>(std::clamp(s.cmdValue + delta, 0, 0xFF)); break;
    default: return;
    }
    commit(ctx, s);
}

void TableScreen::clear(ScreenContext& ctx)
{
    TableStep s = ctx.doc.song().tables[static_cast<std::size_t>(table_)].steps[static_cast<std::size_t>(row_)];
    switch (field_) {
    case Volume:
        s.volume = 0;
        s.flags = static_cast<std::uint8_t>(s.flags & ~kStepHasVolume);
        break;
    case Transpose: s.transpose = 0; break;
    case FxAddress:
    case FxValue:
        s.fxAddress = kEmpty;
        s.fxValue = 0;
        break;
    case CmdId:
    case CmdValue:
        s.cmd = kCmdNone;
        s.cmdValue = 0;
        break;
    default: return;
    }
    ctx.doc.edit(setTableStep(ctx.doc.song(), table_, row_, s));
}

void TableScreen::changeRate(ScreenContext& ctx, int delta)
{
    TableStep s = ctx.doc.song().tables[static_cast<std::size_t>(table_)].steps[0];
    const int ticks = delta == 0 ? 1 : std::clamp(s.rate + 1 + delta, 1, kMaxTableTicksPerRow);
    s.rate = static_cast<std::uint8_t>(ticks - 1);
    ctx.doc.edit(setTableStep(ctx.doc.song(), table_, 0, s));
}

void TableScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (row_ < 0) {
        // The RATE field above the rows (decision 0044).
        switch (a.type) {
        case ActionType::Move:
        case ActionType::PageJump:
            if (a.dir == Direction::Down) {
                row_ = 0;
            }
            break;
        case ActionType::ValueChange:
            changeRate(ctx, a.dir == Direction::Right ? 1 : a.dir == Direction::Left ? -1 : a.dir == Direction::Up ? 4 : -4);
            break;
        case ActionType::Cut: changeRate(ctx, 0); break; // back to every tick
        case ActionType::PrevItem: table_ = std::max(0, table_ - 1); break;
        case ActionType::NextItem: table_ = std::min(kTableCount - 1, table_ + 1); break;
        default: break;
        }
        return;
    }
    if (a.type == ActionType::Move && a.dir == Direction::Up && row_ == 0 && !sel_.active) {
        row_ = -1;
        return;
    }
    if (blockAction(a, sel_, clip_, row_, kGroupOf[field_], kGroupCount,
                    ctx.doc.song().tables[static_cast<std::size_t>(table_)].steps, copyGroups, clearGroups,
                    [&](int r, const TableStep& s) { ctx.doc.edit(setTableStep(ctx.doc.song(), table_, r, s)); })) {
        return;
    }
    switch (a.type) {
    case ActionType::Move:
        switch (a.dir) {
        case Direction::Up: row_ = std::max(0, row_ - 1); break;
        case Direction::Down: row_ = std::min(kTableSteps - 1, row_ + 1); break;
        case Direction::Left: field_ = std::max(0, field_ - 1); break;
        case Direction::Right: field_ = std::min(FieldCount - 1, field_ + 1); break;
        }
        break;
    case ActionType::PageJump:
        switch (a.dir) {
        case Direction::Up: row_ = std::max(0, row_ - 4); break;
        case Direction::Down: row_ = std::min(kTableSteps - 1, row_ + 4); break;
        case Direction::Left: field_ = 0; break;
        case Direction::Right: field_ = FieldCount - 1; break;
        }
        break;
    case ActionType::PrevItem: table_ = std::max(0, table_ - 1); break;
    case ActionType::NextItem: table_ = std::min(kTableCount - 1, table_ + 1); break;
    case ActionType::Confirm: insert(ctx); break;
    case ActionType::ValueChange:
        switch (a.dir) {
        case Direction::Right: change(ctx, 1); break;
        case Direction::Left: change(ctx, -1); break;
        case Direction::Up: change(ctx, 16); break;
        case Direction::Down: change(ctx, -16); break;
        }
        break;
    case ActionType::Cut: clear(ctx); break;
    default: break;
    }
}

void TableScreen::play(ScreenContext& ctx)
{
    ctx.transport.playTable(track_, instrument_, rootNoteOf(ctx.doc.song(), instrument_), table_);
}

void TableScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Table& table = song.tables[static_cast<std::size_t>(table_)];

    drawTextAt(fb, 0, 0, "TABLE", Colour::Title);
    drawTextAt(fb, 6, 0, hex2(static_cast<std::uint8_t>(table_)).view(), Colour::Value);
    const int ticks = tableTicksPerRow(table);
    const Hex2 rate = hex2(static_cast<std::uint8_t>(ticks));
    drawTextAt(fb, kRateCol - 5, 0, "RATE", row_ < 0 ? Colour::Text : Colour::Label);
    drawTextAt(fb, kRateCol, 0, rate.view(), ticks == 1 ? Colour::Empty : Colour::Value);

    constexpr std::string_view labels[] = {"VL", "TSP", "FX", "CMD"};
    constexpr int labelCol[] = {2, 5, 9, 14};
    constexpr int labelOf[FieldCount] = {0, 1, 2, 2, 3, 3};
    for (int i = 0; i < 4; ++i) {
        drawTextAt(fb, labelCol[i], 2, labels[i], labelOf[field_] == i ? Colour::Text : Colour::Label);
    }

    // Rows a track is playing in this table right now.
    bool playing[kTableSteps] = {};
    for (const TrackTelemetry& t : ctx.telemetry.tracks) {
        if (t.playing && t.table == table_ && t.tableRow < kTableSteps) {
            playing[t.tableRow] = true;
        }
    }

    if (sel_.active) {
        drawSelectionBlock(fb, kGroupFrom[sel_.left(kGroupOf[field_])], kGroupTo[sel_.right(kGroupOf[field_])],
                           kFirstRow + sel_.top(row_), kFirstRow + sel_.bottom(row_));
    }

    Hex2 cursorHex{};
    Signed3 cursorSigned{};
    std::string_view cursorText;
    for (int i = 0; i < kTableSteps; ++i) {
        const int r = kFirstRow + i;
        const TableStep& s = table.steps[static_cast<std::size_t>(i)];
        const Colour stepColour = playing[i] ? Colour::Play : (i % 4 == 0 ? Colour::Text : Colour::Label);
        drawTextAt(fb, 0, r, hexDigit(i), stepColour);
        if (playing[i]) {
            drawTextAt(fb, 1, r, screen_util::kPlayMarker, Colour::Play);
        }
        const bool vol = (s.flags & kStepHasVolume) != 0;
        const Hex2 volume = hex2(s.volume);
        const Signed3 tsp = signed3(s.transpose);
        const bool fx = s.fxAddress != kEmpty;
        const Hex2 fxa = hex2(s.fxAddress);
        const Hex2 fxv = hex2(s.fxValue);
        const bool cmd = s.cmd != kCmdNone;
        const Hex2 cmv = hex2(s.cmdValue);
        drawTextAt(fb, kFieldCol[Volume], r, vol ? volume.view() : std::string_view("--"), vol ? Colour::Value : Colour::Empty);
        drawTextAt(fb, kFieldCol[Transpose], r, tsp.view(), s.transpose != 0 ? Colour::Value : Colour::Empty);
        drawTextAt(fb, kFieldCol[FxAddress], r, fx ? fxa.view() : std::string_view("--"), fx ? Colour::Accent : Colour::Empty);
        drawTextAt(fb, kFieldCol[FxValue], r, fx ? fxv.view() : std::string_view("--"), fx ? Colour::Accent2 : Colour::Empty);
        drawTextAt(fb, kFieldCol[CmdId], r, cmd ? commandCode(s.cmd) : std::string_view("--"), cmd ? Colour::Text : Colour::Empty);
        drawTextAt(fb, kFieldCol[CmdValue], r, cmd ? cmv.view() : std::string_view("--"), cmd ? Colour::Text : Colour::Empty);

        if (i == row_) {
            switch (field_) {
            case Volume: cursorHex = volume; cursorText = vol ? cursorHex.view() : "--"; break;
            case Transpose: cursorSigned = tsp; cursorText = cursorSigned.view(); break;
            case FxAddress: cursorHex = fxa; cursorText = fx ? cursorHex.view() : "--"; break;
            case FxValue: cursorHex = fxv; cursorText = fx ? cursorHex.view() : "--"; break;
            case CmdId: cursorText = cmd ? commandCode(s.cmd) : "--"; break;
            default: cursorHex = cmv; cursorText = cmd ? cursorHex.view() : "--"; break;
            }
        }
    }
    if (row_ < 0) {
        drawCursor(fb, kRateCol, 0, rate.view());
    } else {
        drawCursor(fb, kFieldCol[field_], kFirstRow + row_, cursorText.substr(0, static_cast<std::size_t>(kFieldWidth[field_])));
    }

    // What START auditions.
    const int infoRow = kFirstRow + kTableSteps + 1;
    char track[4];
    std::snprintf(track, sizeof(track), "T%d", track_ + 1);
    const Instrument& inst = song.instruments[static_cast<std::size_t>(instrument_)];
    drawTextAt(fb, 0, infoRow, "AUDITION", Colour::Label);
    drawTextAt(fb, 9, infoRow, track, Colour::Value);
    drawTextAt(fb, 12, infoRow, "INS", Colour::Label);
    drawTextAt(fb, 16, infoRow, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);
    drawTextAt(fb, 19, infoRow, screen_util::fixedText(inst.name), Colour::Name);
    drawTextAt(fb, 32, infoRow, noteText(rootNoteOf(song, instrument_)).view(), Colour::Value); // after a 12-letter name

    // Decode line.
    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    char text[40];
    if (row_ < 0) {
        if (ticks == 1) {
            drawTextAt(fb, 0, kDecodeRow, "RATE 01: ONE ROW EVERY TICK", Colour::Label);
        } else {
            std::snprintf(text, sizeof(text), "RATE %02X: ONE ROW EVERY %d TICKS", static_cast<unsigned>(ticks), ticks);
            drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
        }
        return;
    }
    const TableStep& s = table.steps[static_cast<std::size_t>(row_)];
    if (drawSelectionStatus(fb, sel_, sel_.bottom(row_) - sel_.top(row_) + 1)) {
        return;
    }
    if (field_ == CmdId && s.cmd != kCmdNone && isHeld(ctx.held, PadButton::A)) {
        drawCommandChooser(fb, s.cmd, kDecodeRow); // while A is held on the code (M5.D2)
        return;
    }
    switch (field_) {
    case Volume:
        if ((s.flags & kStepHasVolume) == 0) {
            drawTextAt(fb, 0, kDecodeRow, "VOLUME", Colour::Label);
            drawTextAt(fb, 7, kDecodeRow, "-- NO CHANGE", Colour::Empty);
        } else {
            drawParam(fb, 0, kDecodeRow, "VOLUME", 7, s.volume, 10);
        }
        break;
    case Transpose:
        drawTextAt(fb, 0, kDecodeRow, "TRANSPOSE", Colour::Label);
        if (s.transpose == 0) {
            drawTextAt(fb, 10, kDecodeRow, "0: THE NOTE ITSELF", Colour::Empty);
        } else {
            std::snprintf(text, sizeof(text), "%+d SEMITONES", static_cast<int>(s.transpose));
            drawTextAt(fb, 10, kDecodeRow, text, Colour::Value);
        }
        break;
    case FxAddress:
    case FxValue:
        drawFxDecode(fb, kDecodeRow, s.fxAddress, s.fxValue, song.racks[static_cast<std::size_t>(track_)]);
        break;
    default: {
        drawTextAt(fb, 0, kDecodeRow, "CMD", Colour::Label);
        if (s.cmd == kCmdNone) {
            drawTextAt(fb, 4, kDecodeRow, "-- NONE", Colour::Empty);
            break;
        }
        const CommandInfo* info = commandInfo(s.cmd);
        drawTextAt(fb, 4, kDecodeRow, commandCode(s.cmd), Colour::Text);
        drawTextAt(fb, 6, kDecodeRow, hex2(s.cmdValue).view(), Colour::Text);
        const std::string_view name = info != nullptr ? info->name : std::string_view("??");
        drawTextAt(fb, 9, kDecodeRow, name, Colour::Name);
        std::string detail;
        if (s.cmd == kCmdHop) {
            detail = "TO ROW " + std::string(hexDigit(s.cmdValue));
        } else if (s.cmd == kCmdDelay || s.cmd == kCmdChance || s.cmd == kCmdGlide) {
            detail = "NOT IN TABLES";
        } else if (s.cmd == kCmdOffset) {
            detail = "ON NOTES ONLY"; // acts only on a tick where a note starts or retriggers
        } else if (s.cmd == kCmdCut) {
            detail = (s.cmdValue >> 4) == 0 ? std::string("OFF NOW") : "TO " + std::string(hexDigit(s.cmdValue >> 4)) + "/F NOW";
        } else if (s.cmd == kCmdKill) {
            detail = "NOW";
        } else {
            detail = commandDetail(s.cmd, s.cmdValue);
        }
        drawTextAt(fb, 10 + static_cast<int>(name.size()), kDecodeRow, detail, Colour::Value);
        break;
    }
    }
}

} // namespace tracker::ui
