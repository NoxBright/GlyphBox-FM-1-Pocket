#include "tracker/ui/shell/app_shell.hpp"

#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/panels.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <utility>

namespace tracker::ui {

namespace {

// Screen map letters (DESIGN.md Â§3.3, decisions 0059, 0061).
constexpr std::string_view kMainRow = "SCPIT";
// The top row, reached from Song: PROJECT, SETTINGS (the glyph set's MENU mark, three bars), HISTORY.
constexpr char kTopRow[3] = {'P', glyph::Menu, 'H'};
// The bottom row, reached from Song: MIXER, RACK (in the cell under Chain).
constexpr char kBottomRow[2] = {'M', 'R'};
// Below the other main-row screens (Instrument's depends on its type).
constexpr char kBelow[AppShell::ScreenCount] = {0, 0, 'G', 0, 0}; // GROOVE below Phrase (decision 0062)

int topIndex(int screen) noexcept
{
    return screen == AppShell::Project ? 0 : screen == AppShell::Settings ? 1 : screen == AppShell::History ? 2 : -1;
}

int bottomIndex(int screen) noexcept
{
    return screen == AppShell::Mixer ? 0 : screen == AppShell::Rack ? 1 : -1;
}

// Mini-map colours: how a screen relates to where you are.
constexpr Colour kMapReach = Colour::Label;  // reachable from here
constexpr Colour kMapDark = Colour::Empty;   // not reachable from here
constexpr Colour kMapOrigin = Colour::Text;  // the main-row screen the path started from
constexpr Colour kMapHere = Colour::Value;   // where you are, off the main row

// Where SELECT + a direction goes from each screen (decisions 0059-0062): a screen, or a step
// that opens one with what it needs from where you are.
enum class Go : std::uint8_t {
    Stay,             // nothing that way
    To,               // the screen `to`, as it was
    MainLeft,         // the main row, one to the left
    MainRight,        // the main row, one to the right, following the cursor
    LastTop,          // Song's top row: the screen of it you were on last
    LastBottom,       // Song's bottom row: the same
    Rack,             // the Rack of the track under the Mixer's cursor
    File,             // a Sample instrument's files; a synth's VOICE screen (decision 0072)
    Functions,        // the phrase's functions
    Editor,           // the instrument's own page: Sample or Wave screen
    BackToInstrument, // from File or the Sample screen, to the instrument L/R chose there
    BackToPhrase,     // from Functions, to the phrase L/R chose there
};
struct Route {
    Go go = Go::Stay;
    int to = 0;
};
using Routes = std::array<Route, 4>; // by Direction: Up, Down, Left, Right

constexpr std::array<Routes, AppShell::kScreenTotal> kRoutes = [] {
    using S = AppShell;
    std::array<Routes, S::kScreenTotal> r{};
    auto set = [&r](int from, Direction d, Go go, int to = 0) {
        r[static_cast<std::size_t>(from)][static_cast<std::size_t>(d)] = Route{go, to};
    };
    for (int c = S::Song; c < S::ScreenCount; ++c) {
        set(c, Direction::Right, Go::MainRight);
        if (c > S::Song) {
            set(c, Direction::Left, Go::MainLeft);
        }
    }
    set(S::Song, Direction::Up, Go::LastTop);
    set(S::Song, Direction::Down, Go::LastBottom);
    set(S::Phrase, Direction::Up, Go::Functions);
    set(S::Phrase, Direction::Down, Go::To, S::Groove);
    set(S::Instrument, Direction::Up, Go::File);
    set(S::Instrument, Direction::Down, Go::Editor);
    // Song's top row: along it, and Down straight back to Song.
    set(S::Project, Direction::Right, Go::To, S::Settings);
    set(S::Settings, Direction::Left, Go::To, S::Project);
    set(S::Settings, Direction::Right, Go::To, S::History);
    set(S::History, Direction::Left, Go::To, S::Settings);
    for (int top : {S::Project, S::Settings, S::History}) {
        set(top, Direction::Down, Go::To, S::Song);
    }
    // Song's bottom row: along it, and Up straight back to Song.
    set(S::Mixer, Direction::Right, Go::Rack);
    set(S::Rack, Direction::Left, Go::To, S::Mixer);
    set(S::Mixer, Direction::Up, Go::To, S::Song);
    set(S::Rack, Direction::Up, Go::To, S::Song);
    // The rest go back to the screen they hang from.
    set(S::Groove, Direction::Up, Go::To, S::Phrase);
    set(S::PhraseFx, Direction::Down, Go::BackToPhrase);
    set(S::File, Direction::Down, Go::BackToInstrument);
    set(S::Voice, Direction::Down, Go::BackToInstrument);
    set(S::SampleEdit, Direction::Up, Go::BackToInstrument);
    set(S::WaveEdit, Direction::Up, Go::To, S::Instrument);
    return r;
}();

} // namespace

AppShell::AppShell()
{
    screens_[Song] = std::make_unique<SongScreen>();
    screens_[Chain] = std::make_unique<ChainScreen>();
    screens_[Phrase] = std::make_unique<PhraseScreen>();
    screens_[Instrument] = std::make_unique<InstrumentScreen>();
    screens_[Table] = std::make_unique<TableScreen>();
    screens_[Project] = std::make_unique<ProjectScreen>();
    screens_[Groove] = std::make_unique<GrooveScreen>();
    screens_[File] = std::make_unique<FileScreen>();
    screens_[Rack] = std::make_unique<RackScreen>();
    screens_[Mixer] = std::make_unique<MixerScreen>();
    screens_[SampleEdit] = std::make_unique<SampleScreen>();
    screens_[WaveEdit] = std::make_unique<WaveScreen>();
    screens_[Settings] = std::make_unique<SettingsScreen>();
    screens_[History] = std::make_unique<HistoryScreen>();
    screens_[PhraseFx] = std::make_unique<PhraseFunctionsScreen>();
    screens_[Voice] = std::make_unique<VoiceScreen>();
}

void AppShell::setScreen(int id) noexcept
{
    const int next = id >= ScreenCount && id <= LastScreen ? id : std::clamp(id, 0, ScreenCount - 1);
    if (next != current_) {
        active().leave();
    }
    current_ = next;
    // Song's SELECT+Up and SELECT+Down return to the screen of each row you were on last (decision 0061).
    if (topIndex(current_) >= 0) {
        lastTop_ = current_;
    } else if (bottomIndex(current_) >= 0) {
        lastBottom_ = current_;
    }
}

// The Rack for the track under the Mixer's cursor; on a bus or the master, the track it showed last.
void AppShell::openRack() noexcept
{
    rackScreen().open(mixerScreen().cell().track >= 0 ? mixerScreen().cell().track : rackScreen().track());
    setScreen(Rack);
}

Screen& AppShell::active() noexcept
{
    return *screens_[static_cast<std::size_t>(current_)];
}

const Screen& AppShell::active() const noexcept
{
    return const_cast<AppShell*>(this)->active();
}

void AppShell::navigate(Direction d, ScreenContext& ctx)
{
    const Route r = kRoutes[static_cast<std::size_t>(current_)][static_cast<std::size_t>(d)];
    switch (r.go) {
    case Go::Stay: break;
    case Go::To: setScreen(r.to); break;
    case Go::MainLeft: setScreen(current_ - 1); break;
    case Go::MainRight: navigateRight(ctx); break;
    case Go::LastTop: setScreen(lastTop_); break; // Project at first
    case Go::LastBottom:
        if (lastBottom_ == Rack) {
            openRack();
        } else {
            setScreen(Mixer);
        }
        break;
    case Go::Rack: openRack(); break;
    case Go::File:
        if (instrumentIsSample(ctx)) { // only a Sample instrument has files above it (decision 0054)
            fileScreen().open(instrumentScreen().instrument(), instrumentScreen().currentTrack(), ctx);
            setScreen(File);
        } else if (instrumentIsSynth(ctx)) { // a synth has its VOICE screen there (decision 0072)
            voiceScreen().open(instrumentScreen().instrument(), instrumentScreen().currentTrack());
            setScreen(Voice);
        }
        break;
    case Go::Functions:
        phraseFunctionsScreen().open(phraseScreen().phrase(), phraseScreen().currentTrack());
        setScreen(PhraseFx);
        break;
    case Go::Editor: openInstrumentEditor(ctx); break;
    case Go::BackToInstrument:
        // L/R may have moved on to another instrument there.
        if (current_ == File) {
            instrumentScreen().open(fileScreen().instrument(), instrumentScreen().currentTrack());
        } else if (current_ == Voice) {
            instrumentScreen().open(voiceScreen().instrument(), voiceScreen().currentTrack());
        } else {
            instrumentScreen().open(sampleScreen().instrument(), sampleScreen().currentTrack());
        }
        setScreen(Instrument);
        break;
    case Go::BackToPhrase:
        phraseScreen().open(phraseFunctionsScreen().phrase(), phraseFunctionsScreen().currentTrack()); // L/R may have moved on
        setScreen(Phrase);
        break;
    }
}

// Moving right follows the cursor: a song cell opens its chain on
// that track; a chain step opens its phrase, previewing on the chain's track.
// From an empty cell the next screen keeps what it showed, with the new track.
void AppShell::navigateRight(const ScreenContext& ctx) noexcept
{
    const auto& song = ctx.doc.song();
    if (current_ == Song) {
        const std::uint8_t chain = songScreen().chainAtCursor(song);
        chainScreen().open(chain < engine::model::kChainCount ? chain : chainScreen().chain(), songScreen().track(), songScreen().row());
    } else if (current_ == Chain) {
        const std::uint8_t phrase = chainScreen().phraseAtCursor(song);
        phraseScreen().open(phrase < engine::model::kPhraseCount ? phrase : phraseScreen().phrase(), chainScreen().currentTrack());
    } else if (current_ == Phrase) {
        const std::uint8_t inst = phraseScreen().instrumentAtCursor(song);
        instrumentScreen().open(inst < engine::model::kInstrumentCount ? inst : instrumentScreen().instrument(),
                          phraseScreen().currentTrack());
    } else if (current_ == Instrument) {
        // The table the phrase step starts (0Z), else the instrument's own (decision 0042), else the one shown last.
        const std::uint8_t t = phraseScreen().tableAtCursor(song);
        const int own = engine::instrumentTable(song.instruments[static_cast<std::size_t>(instrumentScreen().instrument())]);
        tableScreen().open(t < engine::model::kTableCount ? t : own >= 0 ? own : tableScreen().table(), instrumentScreen().currentTrack(),
                     instrumentScreen().instrument());
    }
    setScreen(std::min(current_ + 1, ScreenCount - 1)); // the main row ends at Table: never step into Project
}

// SELECT+Down from Instrument: the Sample screen for a Sample instrument, the Wave
// screen (its own page) for a WAVE instrument, nothing for other types.
bool AppShell::instrumentIsSynth(const ScreenContext& ctx) const noexcept
{
    using engine::model::InstrumentType;
    const InstrumentType t = ctx.doc.song().instruments[static_cast<std::size_t>(as<InstrumentScreen>(Instrument).instrument())].type;
    return t == InstrumentType::Pulse || t == InstrumentType::Wave || t == InstrumentType::Noise || t == InstrumentType::Ceph ||
           t == InstrumentType::Shark;
}

bool AppShell::instrumentIsSample(const ScreenContext& ctx) const noexcept
{
    return ctx.doc.song().instruments[static_cast<std::size_t>(as<InstrumentScreen>(Instrument).instrument())].type == engine::model::InstrumentType::Sample;
}

void AppShell::openInstrumentEditor(const ScreenContext& ctx)
{
    const int id = instrumentScreen().instrument();
    const auto& inst = ctx.doc.song().instruments[static_cast<std::size_t>(id)];
    if (inst.type == engine::model::InstrumentType::Sample) {
        sampleScreen().open(id, instrumentScreen().currentTrack());
        setScreen(SampleEdit);
        return;
    }
    if (inst.type == engine::model::InstrumentType::Wave) {
        waveScreen().open(id, instrumentScreen().currentTrack()); // the WAVE instrument's own page (decision 0055)
        setScreen(WaveEdit);
    }
    // Other types have nothing below them.
}

void AppShell::openShotMenu() noexcept
{
    shotMenu_ = true;
    shotCursor_ = 0;
    shotChoice_ = ShotChoice::None;
}

void AppShell::shotDone(std::string_view result, std::string detail)
{
    hasLast_ = true;
    last_ = ActionType::Screenshot;
    shotResult_ = result;
    shotDetail_ = std::move(detail);
}

// The screenshot menu takes every action while it is open: Up/Down choose, A picks, B cancels.
bool AppShell::updateShotMenu(const ActionList& actions)
{
    if (!shotMenu_) {
        return false;
    }
    for (const Action& a : actions) {
        if (a.type == ActionType::Move && (a.dir == Direction::Up || a.dir == Direction::Down)) {
            shotCursor_ = a.dir == Direction::Up ? 0 : 1;
        } else if (a.type == ActionType::Confirm) {
            shotChoice_ = shotCursor_ == 0 ? ShotChoice::Save : ShotChoice::Copy;
            shotMenu_ = false;
            break;
        } else if (a.type == ActionType::Back) {
            shotMenu_ = false;
            shotDone("NO SHOT");
            break;
        }
    }
    return true;
}

void AppShell::update(const ActionList& actions, PadBits held, ScreenContext& ctx)
{
    held_ = held;
    ctx.held = held;
    if (updateShotMenu(actions)) {
        if (ctx.settings != nullptr && active().capturingKeys()) {
            ctx.settings->takeKeyPress(); // the keys that work the menu are not new bindings
        }
        return;
    }
    // Rebinding keys: the keys pressed are captured, not acted on. That includes the
    // frame whose key ends the capture (a pad button cancelling, or the last key),
    // or the same press would also act: A would start KEYS again, START would play.
    const bool wasCapturing = active().capturingKeys();
    active().tick(ctx);
    if (wasCapturing || active().capturingKeys()) {
        return;
    }
    if (!isHeld(held, PadButton::A)) {
        valueRun_ = false; // releasing A closes a run of value changes
    }
    for (const Action& a : actions) {
        const ActionType previous = hasLast_ ? last_ : ActionType::Move;
        hasLast_ = true;
        last_ = a.type;
        lastUndoFailed_ = false;
        switch (a.type) {
        case ActionType::Screenshot:
            // SELECT+B began a selection on the way to the chord: drop it, so the shot shows the screen as it was.
            if (previous == ActionType::SelectionStart &&
                (current_ == Song || current_ == Chain || current_ == Phrase || current_ == Table)) {
                active().leave();
            }
            shotRequest_ = true;
            shotResult_ = {};
            shotDetail_.clear();
            break;
        case ActionType::Undo:
        case ActionType::Redo:
            active().leave(); // a selection would describe rows that just changed
            lastUndoFailed_ = !(a.type == ActionType::Undo ? ctx.doc.undo() : ctx.doc.redo());
            valueRun_ = false;
            undoWhat_ = lastUndoFailed_ ? std::string() : editTargetText(ctx.doc.lastStepTarget());
            break;
        case ActionType::NavScreen:
            navigate(a.dir, ctx);
            break;
        case ActionType::PlaySong:
            if (ctx.telemetry.mode == engine::PlayMode::Live) {
                ctx.transport.stop(); // live: SELECT + START stops everything at once
                break;
            }
            // From the Song screen's cursor row there; elsewhere from the row
            // the Chain screen was opened from.
            ctx.transport.playSong(current_ == Song ? songScreen().row() : chainScreen().songRow());
            break;
        case ActionType::PlayRow:
            if (current_ == Song && songScreen().live()) {
                songScreen().queueRow(ctx);
                break;
            }
            [[fallthrough]]; // elsewhere B + START is START
        case ActionType::PlayStop:
            if (current_ == Song && songScreen().live()) {
                songScreen().play(ctx); // live: queue, never stop
            } else if (ctx.telemetry.anySound()) {
                ctx.transport.stop(); // also ends an instrument preview that is still ringing
            } else {
                active().play(ctx);
            }
            break;
        default: {
            // One user action = one undo step; a held A + D-pad run is one step too.
            const bool isValue = a.type == ActionType::ValueChange;
            ctx.doc.beginGroup(isValue && valueRun_);
            active().handle(a, ctx);
            ctx.doc.endGroup();
            valueRun_ = isValue;
            break;
        }
        }
        if (a.type != ActionType::ValueChange) {
            valueRun_ = false;
        }
    }
}

// On the main row: every main screen reachable, the current one lit, and what SELECT+Up/Down
// opens from it; on Song that is the screen of each row it returns to. Off it: where the path
// began in grey, where you are in white, the rest of your row reachable, everything else dim
// (decisions 0059, 0061).
MiniMap AppShell::miniMap(const ScreenContext& ctx) const
{
    MiniMap map;
    auto cell = [&](int row, int col) -> MiniMap::Cell& {
        return map.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
    };
    const int column = mapColumn();
    const auto type = ctx.doc.song().instruments[static_cast<std::size_t>(as<InstrumentScreen>(Instrument).instrument())].type;
    const bool sample = type == engine::model::InstrumentType::Sample;
    const bool wave = type == engine::model::InstrumentType::Wave;
    const bool synth = wave || type == engine::model::InstrumentType::Pulse || type == engine::model::InstrumentType::Noise ||
                       type == engine::model::InstrumentType::Ceph || type == engine::model::InstrumentType::Shark;

    if (!offRow()) {
        for (int c = 0; c < MiniMap::kCols; ++c) {
            cell(1, c) = {kMainRow[static_cast<std::size_t>(c)], c == column ? Colour::Title : kMapReach};
        }
        if (column == Song) {
            const int top = topIndex(lastTop_);
            const int bottom = bottomIndex(lastBottom_);
            cell(0, top) = {kTopRow[top], kMapReach};
            cell(2, bottom) = {kBottomRow[bottom], kMapReach};
            return map;
        }
        char above = column == Phrase ? 'X' : column != Instrument ? 0 : sample ? 'F' : synth ? 'V' : 0;
        char below = column == Instrument ? (sample ? 'S' : wave ? 'W' : 0) : kBelow[column];
        cell(0, column) = {above, kMapReach};
        cell(2, column) = {below, kMapReach};
        return map;
    }

    for (int c = 0; c < MiniMap::kCols; ++c) {
        cell(1, c) = {kMainRow[static_cast<std::size_t>(c)], c == column ? kMapOrigin : kMapDark};
    }
    const int top = topIndex(current_);
    const int bottom = bottomIndex(current_);
    if (top >= 0) {
        for (int c = 0; c < 3; ++c) {
            cell(0, c) = {kTopRow[c], c == top ? kMapHere : kMapReach};
        }
    } else if (bottom >= 0) {
        for (int c = 0; c < 2; ++c) {
            cell(2, c) = {kBottomRow[c], c == bottom ? kMapHere : kMapReach};
        }
    } else if (current_ == File) {
        cell(0, column) = {'F', kMapHere};
    } else if (current_ == Voice) {
        cell(0, column) = {'V', kMapHere};
    } else if (current_ == PhraseFx) {
        cell(0, column) = {'X', kMapHere};
    } else {
        const char below = current_ == SampleEdit ? 'S' : current_ == WaveEdit ? 'W' : kBelow[column];
        cell(2, column) = {below, kMapHere};
    }
    return map;
}

void AppShell::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    PanelState panels;
    panels.map = miniMap(ctx);
    panels.currentTrack = active().currentTrack();
    panels.tempo = ctx.doc.song().project.tempo;
    panels.telemetry = &ctx.telemetry;
    panels.held = held_;
    panels.lastAction = !hasLast_          ? std::string_view{}
                        : lastUndoFailed_ ? std::string_view(last_ == ActionType::Undo ? "NO UNDO" : "NO REDO")
                                          : actionShortName(last_);
    if (hasLast_ && !lastUndoFailed_ && (last_ == ActionType::Undo || last_ == ActionType::Redo)) {
        panels.lastDetail = undoWhat();
    }
    if (hasLast_ && last_ == ActionType::Screenshot && !shotResult_.empty()) {
        panels.lastAction = shotResult_;
        panels.lastDetail = shotDetail_;
    }
    drawFrame(fb, panels);
    active().draw(fb, ctx);

    if (shotMenu_) {
        // A box on the centre grid, columns 12-26, rows 9-14.
        using namespace layout;
        const Rect box{cellX(12), cellY(9), 15 * kCellW, 6 * kCellH};
        fb.fillRect(box, Colour::Panel);
        fb.rectOutline(box, Colour::Label);
        drawTextAt(fb, 14, 10, "SCREENSHOT", Colour::Title);
        constexpr std::string_view kItems[2] = {"SAVE", "COPY"};
        for (int i = 0; i < 2; ++i) {
            if (i == shotCursor_) {
                drawCursor(fb, 17, 12 + i, kItems[i]);
            } else {
                drawTextAt(fb, 17, 12 + i, kItems[i], Colour::Text);
            }
        }
    }
}

} // namespace tracker::ui
