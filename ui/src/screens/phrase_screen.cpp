#include "tracker/ui/screens/phrase_screen.hpp"

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/ui/command_text.hpp"
#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <algorithm>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;

constexpr int kFirstStepRow = 3;
constexpr int kColStep = 0;
constexpr int kColMarker = 1;
constexpr int kDecodeRow = kRows - 1;
constexpr char kHexDigits[] = "0123456789ABCDEF";
constexpr std::string_view kPlay{&glyph::Play, 1};

// Screen column and width of each field.
constexpr int kFieldCol[PhraseScreen::FieldCount] = {2, 6, 9, 12, 14, 17, 19};
constexpr int kFieldWidth[PhraseScreen::FieldCount] = {3, 2, 2, 2, 2, 2, 2};

std::string_view instrumentTypeName(InstrumentType t) noexcept
{
    switch (t) {
    case InstrumentType::None: return "NONE";
    case InstrumentType::Sample: return "SAMPLE";
    case InstrumentType::Pulse: return "PULSE";
    case InstrumentType::Wave: return "WAVE";
    case InstrumentType::Noise: return "NOISE";
    case InstrumentType::MidiOut: return "MIDI";
    }
    return "?";
}

std::string_view effectTypeName(EffectType t) noexcept
{
    switch (t) {
    case EffectType::None: return "EMPTY";
    case EffectType::Filter: return "FILTER";
    case EffectType::Drive: return "DRIVE";
    case EffectType::BitCrush: return "CRUSH";
    case EffectType::Eq: return "EQ";
    case EffectType::Compressor: return "COMP";
    case EffectType::Chorus: return "CHORUS";
    case EffectType::Delay: return "DELAY";
    }
    return "?";
}

std::string_view stripParamName(int p) noexcept
{
    switch (p) {
    case kStripVolume: return "VOLUME";
    case kStripPan: return "PAN";
    case kStripSendA: return "SEND A";
    case kStripSendB: return "SEND B";
    case kStripWidth: return "WIDTH";
    default: return "PARAM";
    }
}

template <std::size_t N>
std::string_view fixedText(const std::array<char, N>& a) noexcept
{
    std::size_t n = 0;
    while (n < N && a[n] != '\0') {
        ++n;
    }
    return {a.data(), n};
}

bool fieldEmpty(const PhraseStep& s, int field) noexcept
{
    switch (field) {
    case PhraseScreen::Note: return s.note == kNoteEmpty;
    case PhraseScreen::Instrument: return s.instrument == kEmpty;
    case PhraseScreen::Volume: return (s.flags & kStepHasVolume) == 0;
    case PhraseScreen::FxAddress:
    case PhraseScreen::FxValue: return s.fxAddress == kEmpty;
    case PhraseScreen::CmdId:
    case PhraseScreen::CmdValue: return s.cmd == kCmdNone;
    default: return true;
    }
}

int clampTo(int v, int lo, int hi) noexcept { return std::clamp(v, lo, hi); }

// Selection groups: note, instrument, volume, FX, CMD.
constexpr int kGroupCount = 5;
constexpr int kGroupOf[PhraseScreen::FieldCount] = {0, 1, 2, 3, 3, 4, 4};
constexpr int kGroupFrom[kGroupCount] = {2, 6, 9, 12, 17};
constexpr int kGroupTo[kGroupCount] = {4, 7, 10, 15, 20};

void copyGroups(const PhraseStep& from, PhraseStep& to, int g0, int g1) noexcept
{
    auto in = [&](int g) { return g >= g0 && g <= g1; };
    if (in(0)) to.note = from.note;
    if (in(1)) to.instrument = from.instrument;
    if (in(2)) {
        to.volume = from.volume;
        to.flags = static_cast<std::uint8_t>((to.flags & ~kStepHasVolume) | (from.flags & kStepHasVolume));
    }
    if (in(3)) {
        to.fxAddress = from.fxAddress;
        to.fxValue = from.fxValue;
    }
    if (in(4)) {
        to.cmd = from.cmd;
        to.cmdValue = from.cmdValue;
    }
}

void clearGroups(PhraseStep& s, int g0, int g1) noexcept { copyGroups(PhraseStep{}, s, g0, g1); }

} // namespace

void PhraseScreen::setPhrase(int phrase) noexcept { phrase_ = std::clamp(phrase, 0, kPhraseCount - 1); }

void PhraseScreen::open(int phrase, int track) noexcept
{
    setPhrase(phrase);
    track_ = std::clamp(track, 0, kTrackCount - 1);
}

namespace {
std::uint8_t instrumentFor(const Phrase& p, int row, std::uint8_t fallback) noexcept;
}

std::uint8_t PhraseScreen::tableAtCursor(const Song& song) const noexcept
{
    const PhraseStep& s = song.phrases[static_cast<std::size_t>(phrase_)].steps[static_cast<std::size_t>(row_)];
    return s.cmd == kCmdTable && s.cmdValue < kTableCount ? s.cmdValue : kEmpty;
}

std::uint8_t PhraseScreen::instrumentAtCursor(const Song& song) const noexcept
{
    return instrumentFor(song.phrases[static_cast<std::size_t>(phrase_)], row_, lastInstrument_);
}

void PhraseScreen::remember(const PhraseStep& s) noexcept
{
    if (s.note < kNoteCount) {
        lastNote_ = s.note;
    }
    if (s.instrument != kEmpty) {
        lastInstrument_ = s.instrument;
    }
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

bool PhraseScreen::commit(ScreenContext& ctx, const PhraseStep& s)
{
    const bool ok = ctx.doc.edit(setPhraseStep(ctx.doc.song(), phrase_, row_, s));
    if (ok) {
        remember(s);
    }
    return ok;
}

void PhraseScreen::insert(ScreenContext& ctx)
{
    PhraseStep s = ctx.doc.song().phrases[static_cast<std::size_t>(phrase_)].steps[static_cast<std::size_t>(row_)];
    if (!fieldEmpty(s, field_)) {
        return; // A on a filled field just "grabs" it for A + D-pad
    }
    switch (field_) {
    case Note:
        s.note = lastNote_;
        if (s.instrument == kEmpty) {
            s.instrument = lastInstrument_;
        }
        break;
    case Instrument: s.instrument = lastInstrument_; break;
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

void PhraseScreen::change(ScreenContext& ctx, int delta)
{
    PhraseStep s = ctx.doc.song().phrases[static_cast<std::size_t>(phrase_)].steps[static_cast<std::size_t>(row_)];
    if (fieldEmpty(s, field_)) {
        return;
    }
    const bool big = delta == 16 || delta == -16;
    switch (field_) {
    case Note: {
        // Semitones, or octaves for the big step. Below C-0 is OFF; up from OFF is C-0.
        if (s.note == kNoteOff) {
            if (delta > 0) {
                s.note = 0;
            }
            break;
        }
        const int n = s.note + (big ? (delta > 0 ? 12 : -12) : delta);
        s.note = n < 0 ? kNoteOff : static_cast<std::uint8_t>(std::min(n, kNoteCount - 1));
        break;
    }
    case Instrument: s.instrument = static_cast<std::uint8_t>(clampTo(s.instrument + delta, 0, kInstrumentCount - 1)); break;
    case Volume: s.volume = static_cast<std::uint8_t>(clampTo(s.volume + delta, 0, 0xFF)); break;
    case FxAddress: s.fxAddress = static_cast<std::uint8_t>(clampTo(s.fxAddress + delta, 0x00, 0x8F)); break;
    case FxValue: s.fxValue = static_cast<std::uint8_t>(clampTo(s.fxValue + delta, 0, 0xFF)); break;
    case CmdId: {
        // Steps through the command table in code order; the big step moves 4 entries.
        const int count = static_cast<int>(kCommands.size());
        const int at = commandIndex(s.cmd);
        const int step = big ? (delta > 0 ? 4 : -4) : delta;
        const int next = at < 0 ? 0 : clampTo(at + step, 0, count - 1);
        s.cmd = kCommands[static_cast<std::size_t>(next)].id;
        break;
    }
    case CmdValue: s.cmdValue = static_cast<std::uint8_t>(clampTo(s.cmdValue + delta, 0, 0xFF)); break;
    default: return;
    }
    commit(ctx, s);
}

void PhraseScreen::clear(ScreenContext& ctx)
{
    PhraseStep s = ctx.doc.song().phrases[static_cast<std::size_t>(phrase_)].steps[static_cast<std::size_t>(row_)];
    switch (field_) {
    case Note:
        s.note = kNoteEmpty;
        s.instrument = kEmpty;
        break;
    case Instrument: s.instrument = kEmpty; break;
    case Volume:
        s.volume = 0;
        s.flags = static_cast<std::uint8_t>(s.flags & ~kStepHasVolume);
        break;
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
    ctx.doc.edit(setPhraseStep(ctx.doc.song(), phrase_, row_, s));
}

void PhraseScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (blockAction(a, sel_, clip_, row_, kGroupOf[field_], kGroupCount,
                    ctx.doc.song().phrases[static_cast<std::size_t>(phrase_)].steps, copyGroups, clearGroups,
                    [&](int r, const PhraseStep& s) { ctx.doc.edit(setPhraseStep(ctx.doc.song(), phrase_, r, s)); })) {
        return;
    }
    switch (a.type) {
    case ActionType::Move:
        switch (a.dir) {
        case Direction::Up: row_ = std::max(0, row_ - 1); break;
        case Direction::Down: row_ = std::min(kPhraseSteps - 1, row_ + 1); break;
        case Direction::Left: field_ = std::max(0, field_ - 1); break;
        case Direction::Right: field_ = std::min(FieldCount - 1, field_ + 1); break;
        }
        break;
    case ActionType::PageJump:
        switch (a.dir) {
        case Direction::Up: row_ = std::max(0, row_ - 4); break;
        case Direction::Down: row_ = std::min(kPhraseSteps - 1, row_ + 4); break;
        case Direction::Left: field_ = 0; break;
        case Direction::Right: field_ = FieldCount - 1; break;
        }
        break;
    case ActionType::PrevItem: setPhrase(phrase_ - 1); break;
    case ActionType::NextItem: setPhrase(phrase_ + 1); break;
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
    default: break; // selections arrive in M2.4
    }
}

void PhraseScreen::play(ScreenContext& ctx) { ctx.transport.playPhrase(track_, phrase_); }

// --- Drawing ------------------------------------------------------------------------

namespace {

void drawField(Framebuffer& fb, int field, int row, const PhraseStep& s)
{
    const int col = kFieldCol[field];
    switch (field) {
    case PhraseScreen::Note: {
        const Colour c = s.note == kNoteEmpty ? Colour::Empty : (s.note == kNoteOff ? Colour::Name : Colour::Value);
        drawTextAt(fb, col, row, noteText(s.note).view(), c);
        break;
    }
    case PhraseScreen::Instrument:
        drawTextAt(fb, col, row, s.instrument == kEmpty ? std::string_view("--") : hex2(s.instrument).view(),
                   s.instrument == kEmpty ? Colour::Empty : Colour::Value);
        break;
    case PhraseScreen::Volume: {
        const bool has = (s.flags & kStepHasVolume) != 0;
        drawTextAt(fb, col, row, has ? hex2(s.volume).view() : std::string_view("--"), has ? Colour::Value : Colour::Empty);
        break;
    }
    case PhraseScreen::FxAddress:
        drawTextAt(fb, col, row, s.fxAddress == kEmpty ? std::string_view("--") : hex2(s.fxAddress).view(),
                   s.fxAddress == kEmpty ? Colour::Empty : Colour::Accent);
        break;
    case PhraseScreen::FxValue:
        drawTextAt(fb, col, row, s.fxAddress == kEmpty ? std::string_view("--") : hex2(s.fxValue).view(),
                   s.fxAddress == kEmpty ? Colour::Empty : Colour::Accent2);
        break;
    case PhraseScreen::CmdId:
        drawTextAt(fb, col, row, s.cmd == kCmdNone ? std::string_view("--") : commandCode(s.cmd),
                   s.cmd == kCmdNone ? Colour::Empty : Colour::Text);
        break;
    case PhraseScreen::CmdValue:
        drawTextAt(fb, col, row, s.cmd == kCmdNone ? std::string_view("--") : hex2(s.cmdValue).view(),
                   s.cmd == kCmdNone ? Colour::Empty : Colour::Text);
        break;
    default: break;
    }
}

std::string_view fieldText(int field, const PhraseStep& s, NoteText& noteBuf, Hex2& hexBuf)
{
    switch (field) {
    case PhraseScreen::Note:
        noteBuf = noteText(s.note);
        return noteBuf.view();
    case PhraseScreen::Instrument:
        if (s.instrument == kEmpty) return "--";
        hexBuf = hex2(s.instrument);
        return hexBuf.view();
    case PhraseScreen::Volume:
        if ((s.flags & kStepHasVolume) == 0) return "--";
        hexBuf = hex2(s.volume);
        return hexBuf.view();
    case PhraseScreen::FxAddress:
        if (s.fxAddress == kEmpty) return "--";
        hexBuf = hex2(s.fxAddress);
        return hexBuf.view();
    case PhraseScreen::FxValue:
        if (s.fxAddress == kEmpty) return "--";
        hexBuf = hex2(s.fxValue);
        return hexBuf.view();
    case PhraseScreen::CmdId:
        if (s.cmd == kCmdNone) return "--";
        return commandCode(s.cmd);
    case PhraseScreen::CmdValue:
        if (s.cmd == kCmdNone) return "--";
        hexBuf = hex2(s.cmdValue);
        return hexBuf.view();
    default: return "";
    }
}

// The instrument a step plays: its own, or the nearest one set above it.
std::uint8_t instrumentFor(const Phrase& p, int row, std::uint8_t fallback) noexcept
{
    for (int r = row; r >= 0; --r) {
        if (p.steps[static_cast<std::size_t>(r)].instrument != kEmpty) {
            return p.steps[static_cast<std::size_t>(r)].instrument;
        }
    }
    return fallback;
}

void drawInstrumentContext(Framebuffer& fb, const Song& song, std::uint8_t id)
{
    const Instrument& inst = song.instruments[id];
    drawTextAt(fb, 0, 20, "INS", Colour::Label);
    drawTextAt(fb, 4, 20, hex2(id).view(), Colour::Value);
    drawTextAt(fb, 7, 20, instrumentTypeName(inst.type), Colour::Name);
    drawTextAt(fb, 14, 20, fixedText(inst.name), Colour::Value);
    if (inst.type != InstrumentType::Sample) {
        return;
    }
    const engine::SampleParams p = engine::readSampleParams(inst);
    drawParam(fb, 0, 21, "VOL", 4, p.volume, 8);
    drawTextAt(fb, 20, 21, "ROOT", Colour::Label);
    drawTextAt(fb, 25, 21, noteText(p.rootNote).view(), Colour::Value);
    drawTextAt(fb, 0, 22, "LOOP", Colour::Label);
    drawTextAt(fb, 5, 22, p.loop == engine::LoopMode::Forward ? "ON" : "OFF", Colour::Name);
    drawTextAt(fb, 20, 22, "SMP", Colour::Label);
    drawTextAt(fb, 24, 22, hex2(p.sampleSlot).view(), Colour::Value);
    if (p.sampleSlot < kSampleSlots) {
        std::string_view file = fixedText(song.samples[p.sampleSlot].file);
        drawTextAt(fb, 27, 22, file.substr(0, 12), Colour::Text);
    }
}

void drawDecode(Framebuffer& fb, const Song& song, int field, const PhraseStep& s, int previewTrack)
{
    const int r = kDecodeRow;
    switch (field) {
    case PhraseScreen::Note:
        if (s.note == kNoteEmpty) {
            drawTextAt(fb, 0, r, "NOTE", Colour::Label);
            drawTextAt(fb, 5, r, "EMPTY", Colour::Empty);
        } else if (s.note == kNoteOff) {
            drawTextAt(fb, 0, r, "NOTE OFF", Colour::Name);
            drawTextAt(fb, 9, r, "RELEASE", Colour::Label);
        } else {
            drawTextAt(fb, 0, r, "NOTE", Colour::Label);
            drawTextAt(fb, 5, r, noteText(s.note).view(), Colour::Value);
        }
        break;
    case PhraseScreen::Instrument:
        drawTextAt(fb, 0, r, "INSTR", Colour::Label);
        if (s.instrument == kEmpty) {
            drawTextAt(fb, 6, r, "-- KEEP CURRENT", Colour::Empty);
        } else {
            const Instrument& inst = song.instruments[s.instrument];
            drawTextAt(fb, 6, r, hex2(s.instrument).view(), Colour::Value);
            drawTextAt(fb, 9, r, instrumentTypeName(inst.type), Colour::Name);
            drawTextAt(fb, 16, r, fixedText(inst.name), Colour::Value);
        }
        break;
    case PhraseScreen::Volume:
        if ((s.flags & kStepHasVolume) == 0) {
            drawTextAt(fb, 0, r, "VOLUME", Colour::Label);
            drawTextAt(fb, 7, r, "-- NO CHANGE", Colour::Empty);
        } else {
            drawParam(fb, 0, r, "VOLUME", 7, s.volume, 10);
        }
        break;
    case PhraseScreen::FxAddress:
    case PhraseScreen::FxValue: {
        if (s.fxAddress == kEmpty) {
            drawTextAt(fb, 0, r, "FX", Colour::Label);
            drawTextAt(fb, 3, r, "-- NONE", Colour::Empty);
            break;
        }
        const int slot = fxSlot(s.fxAddress);
        const int param = fxParam(s.fxAddress);
        if (slot == 0) {
            drawTextAt(fb, 0, r, "STRIP", Colour::Accent);
            drawParam(fb, 6, r, stripParamName(param), 7, s.fxValue, 10);
        } else {
            const char name[2] = {'S', static_cast<char>('0' + slot)};
            drawTextAt(fb, 0, r, std::string_view(name, 2), Colour::Accent);
            const EffectType type = song.racks[static_cast<std::size_t>(previewTrack)]
                                        .slots[static_cast<std::size_t>(slot - 1)]
                                        .type;
            drawTextAt(fb, 3, r, effectTypeName(type), Colour::Name);
            drawTextAt(fb, 10, r, "P", Colour::Label);
            drawTextAt(fb, 11, r, std::string_view(&kHexDigits[param], 1), Colour::Value);
            drawParam(fb, 13, r, "", 0, s.fxValue, 10);
        }
        break;
    }
    case PhraseScreen::CmdId:
    case PhraseScreen::CmdValue:
        drawTextAt(fb, 0, r, "CMD", Colour::Label);
        if (s.cmd == kCmdNone) {
            drawTextAt(fb, 4, r, "-- NONE", Colour::Empty);
        } else {
            const CommandInfo* info = commandInfo(s.cmd);
            drawTextAt(fb, 4, r, commandCode(s.cmd), Colour::Text);
            drawTextAt(fb, 6, r, hex2(s.cmdValue).view(), Colour::Text);
            const std::string_view name = info != nullptr ? info->name : std::string_view("??");
            drawTextAt(fb, 9, r, name, Colour::Name);
            drawTextAt(fb, 10 + static_cast<int>(name.size()), r, commandDetail(s.cmd, s.cmdValue), Colour::Value);
        }
        break;
    default: break;
    }
}

} // namespace

void PhraseScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Phrase& phrase = song.phrases[static_cast<std::size_t>(phrase_)];

    drawTextAt(fb, 0, 0, "PHRASE", Colour::Title);
    drawTextAt(fb, 7, 0, hex2(static_cast<std::uint8_t>(phrase_)).view(), Colour::Value);

    // Column labels; the cursor's column is brighter.
    constexpr std::string_view labels[] = {"NOT", "IN", "VL", "FX", "CMD"};
    constexpr int labelCol[] = {2, 6, 9, 12, 17};
    constexpr int labelOf[FieldCount] = {0, 1, 2, 3, 3, 4, 4};
    for (int i = 0; i < 5; ++i) {
        drawTextAt(fb, labelCol[i], 2, labels[i], labelOf[field_] == i ? Colour::Text : Colour::Label);
    }

    // Steps a track is playing in this phrase right now.
    bool playingStep[kPhraseSteps] = {};
    for (const TrackTelemetry& t : ctx.telemetry.tracks) {
        if (t.playing && t.phrase == phrase_ && t.phraseStep < kPhraseSteps) {
            playingStep[t.phraseStep] = true;
        }
    }

    if (sel_.active) {
        drawSelectionBlock(fb, kGroupFrom[sel_.left(kGroupOf[field_])], kGroupTo[sel_.right(kGroupOf[field_])],
                           kFirstStepRow + sel_.top(row_), kFirstStepRow + sel_.bottom(row_));
    }

    for (int i = 0; i < kPhraseSteps; ++i) {
        const int row = kFirstStepRow + i;
        const PhraseStep& s = phrase.steps[static_cast<std::size_t>(i)];
        const Colour stepColour = playingStep[i] ? Colour::Play : (i % 4 == 0 ? Colour::Text : Colour::Label);
        drawTextAt(fb, kColStep, row, std::string_view(&kHexDigits[i], 1), stepColour);
        if (playingStep[i]) {
            drawTextAt(fb, kColMarker, row, kPlay, Colour::Play);
        }
        for (int f = 0; f < FieldCount; ++f) {
            drawField(fb, f, row, s);
        }
    }

    // Cursor.
    const PhraseStep& cur = phrase.steps[static_cast<std::size_t>(row_)];
    NoteText noteBuf;
    Hex2 hexBuf{};
    const std::string_view text = fieldText(field_, cur, noteBuf, hexBuf);
    drawCursor(fb, kFieldCol[field_], kFirstStepRow + row_, text.substr(0, static_cast<std::size_t>(kFieldWidth[field_])));

    drawInstrumentContext(fb, song, instrumentFor(phrase, row_, lastInstrument_));

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (!drawSelectionStatus(fb, sel_, sel_.bottom(row_) - sel_.top(row_) + 1)) {
        drawDecode(fb, song, field_, cur, track_);
    }
}

} // namespace tracker::ui
