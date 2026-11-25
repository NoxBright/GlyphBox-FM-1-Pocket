#include "tracker/ui/screens/phrase_functions_screen.hpp"

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/ui/command_text.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/sample_kit.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;

constexpr int kLabelCol = 0;
constexpr int kValueCol = 11;
constexpr int kDecodeRow = kRows - 1;
constexpr int kRowOf[PhraseFunctionsScreen::FieldCount] = {2, 3, 5, 5, 7, 8};
constexpr int kColOf[PhraseFunctionsScreen::FieldCount] = {kValueCol, kValueCol, kValueCol, kValueCol + 3, kValueCol, kValueCol};
constexpr std::string_view kBounceText = "TO A KIT";

std::string twoDigits(int n)
{
    return std::string(1, static_cast<char>('0' + n / 10)) + static_cast<char>('0' + n % 10);
}

// The lowest and highest note in the phrase, or -1 when it has none.
std::pair<int, int> noteRange(const Phrase& p) noexcept
{
    int lo = -1;
    int hi = -1;
    for (const PhraseStep& s : p.steps) {
        if (s.note < kNoteCount) {
            lo = lo < 0 ? s.note : std::min(lo, static_cast<int>(s.note));
            hi = std::max(hi, static_cast<int>(s.note));
        }
    }
    return {lo, hi};
}

} // namespace

void PhraseFunctionsScreen::open(int phrase, int track) noexcept
{
    phrase_ = std::clamp(phrase, 0, kPhraseCount - 1);
    track_ = track;
    message_.clear();
}

void PhraseFunctionsScreen::transpose(ScreenContext& ctx, int semitones)
{
    const Phrase p = ctx.doc.song().phrases[static_cast<std::size_t>(phrase_)];
    const auto [lo, hi] = noteRange(p);
    if (lo < 0) {
        message_ = "NO NOTES TO MOVE";
        return;
    }
    if (lo + semitones < 0 || hi + semitones >= kNoteCount) {
        message_ = "A NOTE WOULD LEAVE C-0..B-9";
        return;
    }
    for (int i = 0; i < kPhraseSteps; ++i) {
        PhraseStep s = p.steps[static_cast<std::size_t>(i)];
        if (s.note < kNoteCount) {
            s.note = static_cast<std::uint8_t>(s.note + semitones);
            ctx.doc.edit(setPhraseStep(ctx.doc.song(), phrase_, i, s));
        }
    }
}

// BOUNCE (decision 0063): the phrase to a WAV, then a new Sample instrument playing it,
// sliced at its notes. One undo step (the shell groups the action) takes the instrument
// and the sample slot back; the file stays.
void PhraseFunctionsScreen::bounce(ScreenContext& ctx)
{
    const Song& song = ctx.doc.song();
    if (noteRange(song.phrases[static_cast<std::size_t>(phrase_)]).first < 0) {
        message_ = "NO NOTES TO BOUNCE";
        return;
    }
    int instrument = -1;
    for (int i = 0; i < kInstrumentCount && instrument < 0; ++i) {
        const Instrument& in = song.instruments[static_cast<std::size_t>(i)];
        if (in.type == InstrumentType::None && in.name[0] == '\0') {
            instrument = i;
        }
    }
    int slot = -1;
    for (int i = 0; i < kSampleSlots && slot < 0; ++i) {
        slot = song.samples[static_cast<std::size_t>(i)].file[0] == '\0' ? i : -1;
    }
    if (instrument < 0 || slot < 0) {
        message_ = instrument < 0 ? "NO FREE INSTRUMENT" : "NO FREE SAMPLE SLOT";
        return;
    }
    if (ctx.store == nullptr) {
        message_ = "NO STORAGE";
        return;
    }
    const Bounced b = ctx.store->bouncePhrase(track_, phrase_);
    if (!b.result.ok) {
        message_ = b.result.message;
        return;
    }
    const StoreResult imported = ctx.store->importSample(b.folder, b.file, slot);
    if (!imported.ok) {
        message_ = imported.message;
        return;
    }
    const std::string name = "P" + std::string(hex2(static_cast<std::uint8_t>(phrase_)).view()) + " KIT";
    ctx.doc.edit(setInstrument(ctx.doc.song(), instrument, engine::makeSampleInstrument(static_cast<std::uint8_t>(slot), name)));
    const int slices = sliceAtMarkers(ctx, instrument, slot);
    const int hits = slices > 0 ? slices : 1;
    message_ = std::to_string(hits) + (hits == 1 ? " HIT" : " HITS") + " TO INSTRUMENT " +
               std::string(hex2(static_cast<std::uint8_t>(instrument)).view());
    messageOk_ = true;
}

void PhraseFunctionsScreen::change(ScreenContext& ctx, Direction d)
{
    const PhraseSettings set = ctx.doc.song().phraseSettings[static_cast<std::size_t>(phrase_)];
    const bool big = d == Direction::Up || d == Direction::Down;
    const int sign = d == Direction::Right || d == Direction::Up ? 1 : -1;
    switch (field_) {
    case Length:
        ctx.doc.edit(setPhraseLength(ctx.doc.song(), phrase_, std::clamp(set.steps() + sign * (big ? 4 : 1), 1, kPhraseSteps)));
        break;
    case Beat:
        ctx.doc.edit(setPhraseBeat(ctx.doc.song(), phrase_, std::clamp(set.beatRows() + sign * (big ? 4 : 1), 1, kPhraseSteps)));
        break;
    case CmdId: {
        if (set.cmd == kCmdNone) {
            break; // A inserts one first
        }
        const int count = static_cast<int>(kCommands.size());
        const int at = commandIndex(set.cmd);
        const int next = at < 0 ? 0 : std::clamp(at + sign * (big ? 4 : 1), 0, count - 1);
        lastCmd_ = kCommands[static_cast<std::size_t>(next)].id;
        ctx.doc.edit(setPhraseCommand(ctx.doc.song(), phrase_, lastCmd_, set.cmdValue));
        break;
    }
    case CmdValue: {
        if (set.cmd == kCmdNone) {
            break;
        }
        lastCmdValue_ = static_cast<std::uint8_t>(std::clamp(set.cmdValue + sign * (big ? 16 : 1), 0, 0xFF));
        ctx.doc.edit(setPhraseCommand(ctx.doc.song(), phrase_, set.cmd, lastCmdValue_));
        break;
    }
    case Transpose: transpose(ctx, sign * (big ? 12 : 1)); break;
    default: break;
    }
}

void PhraseFunctionsScreen::handle(const Action& a, ScreenContext& ctx)
{
    message_.clear();
    messageOk_ = false;
    const PhraseSettings set = ctx.doc.song().phraseSettings[static_cast<std::size_t>(phrase_)];
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up || a.dir == Direction::Down) {
            // Rows: LENGTH, BEATS, CMD (two fields), TRANSPOSE, BOUNCE.
            constexpr int kRowField[] = {Length, Beat, CmdId, Transpose, Bounce};
            int row = field_ <= Beat ? field_ : field_ <= CmdValue ? 2 : field_ - 1;
            row = std::clamp(row + (a.dir == Direction::Down ? 1 : -1), 0, 4);
            field_ = kRowField[row];
        } else if (field_ == CmdId && a.dir == Direction::Right) {
            field_ = CmdValue;
        } else if (field_ == CmdValue && a.dir == Direction::Left) {
            field_ = CmdId;
        }
        break;
    case ActionType::PageJump:
        field_ = a.dir == Direction::Up ? Length : a.dir == Direction::Down ? Bounce : field_;
        break;
    case ActionType::PrevItem: phrase_ = std::max(0, phrase_ - 1); break;
    case ActionType::NextItem: phrase_ = std::min(kPhraseCount - 1, phrase_ + 1); break;
    case ActionType::Confirm:
        if (field_ == Bounce) {
            bounce(ctx);
        } else if ((field_ == CmdId || field_ == CmdValue) && set.cmd == kCmdNone) {
            const std::uint8_t cmd = lastCmd_ != kCmdNone ? lastCmd_ : kCommands[0].id;
            ctx.doc.edit(setPhraseCommand(ctx.doc.song(), phrase_, cmd, lastCmdValue_));
        }
        break;
    case ActionType::ValueChange: change(ctx, a.dir); break;
    case ActionType::Cut:
        switch (field_) {
        case Length: ctx.doc.edit(setPhraseLength(ctx.doc.song(), phrase_, kPhraseSteps)); break;
        case Beat: ctx.doc.edit(setPhraseBeat(ctx.doc.song(), phrase_, 4)); break;
        case CmdId: ctx.doc.edit(setPhraseCommand(ctx.doc.song(), phrase_, kCmdNone, 0)); break;
        case CmdValue:
            if (set.cmd != kCmdNone) {
                ctx.doc.edit(setPhraseCommand(ctx.doc.song(), phrase_, set.cmd, 0));
            }
            break;
        default: break;
        }
        break;
    default: break;
    }
}

void PhraseFunctionsScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const PhraseSettings& set = song.phraseSettings[static_cast<std::size_t>(phrase_)];
    const Phrase& phrase = song.phrases[static_cast<std::size_t>(phrase_)];

    drawTextAt(fb, 0, 0, "PHRASE", Colour::Title);
    drawTextAt(fb, 7, 0, hex2(static_cast<std::uint8_t>(phrase_)).view(), Colour::Value);
    drawTextAt(fb, 10, 0, "FUNCTIONS", Colour::Title);

    auto label = [&](int f, std::string_view text) {
        const bool here = field_ == f || (f == CmdId && field_ == CmdValue);
        drawTextAt(fb, kLabelCol, kRowOf[f], text, here ? Colour::Text : Colour::Label);
    };
    label(Length, "LENGTH");
    label(Beat, "BEATS");
    label(CmdId, "CMD");
    label(Transpose, "TRANSPOSE");
    label(Bounce, "BOUNCE");
    drawTextAt(fb, kValueCol, kRowOf[Bounce], kBounceText, Colour::Value);

    // Values, and the cursor on the current one.
    const std::string length = twoDigits(set.steps());
    const std::string beat = twoDigits(set.beatRows());
    drawTextAt(fb, kValueCol, kRowOf[Length], length, Colour::Value);
    drawTextAt(fb, kValueCol + 3, kRowOf[Length], "STEPS", Colour::Label);
    drawTextAt(fb, kValueCol, kRowOf[Beat], beat, Colour::Value);
    drawTextAt(fb, kValueCol + 3, kRowOf[Beat], "ROWS A BEAT", Colour::Label);

    const bool hasCmd = set.cmd != kCmdNone;
    const std::string cmdCode = hasCmd ? std::string(commandCode(set.cmd)) : std::string("--");
    const std::string cmdValue = hasCmd ? std::string(hex2(set.cmdValue).view()) : std::string("--");
    drawTextAt(fb, kColOf[CmdId], kRowOf[CmdId], cmdCode, hasCmd ? Colour::Accent : Colour::Empty);
    drawTextAt(fb, kColOf[CmdValue], kRowOf[CmdValue], cmdValue, hasCmd ? Colour::Accent2 : Colour::Empty);
    if (hasCmd) {
        drawTextAt(fb, kValueCol + 6, kRowOf[CmdId], commandDetail(set.cmd, set.cmdValue), Colour::Text);
    }

    const auto [lo, hi] = noteRange(phrase);
    if (lo < 0) {
        drawTextAt(fb, kValueCol, kRowOf[Transpose], "NO NOTES", Colour::Empty);
    } else {
        drawTextAt(fb, kValueCol, kRowOf[Transpose], noteText(static_cast<std::uint8_t>(lo)).view(), Colour::Value);
        drawTextAt(fb, kValueCol + 4, kRowOf[Transpose], "TO", Colour::Label);
        drawTextAt(fb, kValueCol + 7, kRowOf[Transpose], noteText(static_cast<std::uint8_t>(hi)).view(), Colour::Value);
    }

    std::string cursor;
    switch (field_) {
    case Length: cursor = length; break;
    case Beat: cursor = beat; break;
    case CmdId: cursor = cmdCode; break;
    case CmdValue: cursor = cmdValue; break;
    case Transpose: cursor = lo < 0 ? "NO NOTES" : std::string(noteText(static_cast<std::uint8_t>(lo)).view()); break;
    case Bounce: cursor = kBounceText; break;
    default: break;
    }
    drawCursor(fb, kColOf[field_], kRowOf[field_], cursor);

    // The phrase as it plays: one cell per step, beat starts bright, the steps after LENGTH dim.
    constexpr int kStripRow = 10;
    drawTextAt(fb, 0, kStripRow, "STEPS", Colour::Label);
    for (int i = 0; i < kPhraseSteps; ++i) {
        const char digit = "0123456789ABCDEF"[i];
        const Colour c = i >= set.steps() ? Colour::Empty : i % set.beatRows() == 0 ? Colour::Title : Colour::Text;
        drawTextAt(fb, kValueCol + i, kStripRow, std::string_view(&digit, 1), c);
    }
    const int beats = (set.steps() + set.beatRows() - 1) / set.beatRows();
    const std::string summary = std::to_string(set.steps()) + " STEPS, " + std::to_string(beats) +
                                (beats == 1 ? " BEAT" : " BEATS") + " OF " + std::to_string(set.beatRows());
    drawTextAt(fb, kValueCol, kStripRow + 1, summary, Colour::Label);

    // The decode line: what the field does, or what just happened.
    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    std::string_view help;
    switch (field_) {
    case Length: help = "STEPS PLAYED; THE CHAIN MOVES ON AFTER"; break;
    case Beat: help = "ROWS PER BEAT LINE ON THE PHRASE"; break;
    case CmdId: help = hasCmd ? commandHelp(set.cmd) : std::string_view("EVERY NOTE WITHOUT A CMD PLAYS IT"); break;
    case CmdValue: help = hasCmd ? std::string_view("ITS VALUE") : std::string_view("A: INSERT A CMD FIRST"); break;
    case Transpose: help = "A+L/R A SEMITONE, A+U/D AN OCTAVE"; break;
    case Bounce: help = "A: RENDER IT, SLICED AT EACH NOTE"; break;
    default: break;
    }
    if (!message_.empty()) {
        drawTextAt(fb, 0, kDecodeRow, message_, messageOk_ ? Colour::Text : Colour::Warn);
    } else {
        drawTextAt(fb, 0, kDecodeRow, help, Colour::Label);
    }
    if (field_ == CmdId && hasCmd && isHeld(ctx.held, PadButton::A)) {
        drawCommandChooser(fb, set.cmd, kDecodeRow); // while A is held on the code, as on the Phrase screen
    }
}

} // namespace tracker::ui
