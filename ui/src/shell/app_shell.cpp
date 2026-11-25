#include "tracker/ui/shell/app_shell.hpp"

#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/panels.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <utility>

namespace tracker::ui {

namespace {

// Screen map letters (DESIGN.md §3.3, decisions 0059, 0061).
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

} // namespace

AppShell::AppShell()
{
    auto song = std::make_unique<SongScreen>();
    song_ = song.get();
    screens_[Song] = std::move(song);
    auto chain = std::make_unique<ChainScreen>();
    chain_ = chain.get();
    screens_[Chain] = std::move(chain);
    auto phrase = std::make_unique<PhraseScreen>();
    phrase_ = phrase.get();
    screens_[Phrase] = std::move(phrase);
    auto instrument = std::make_unique<InstrumentScreen>();
    instrument_ = instrument.get();
    screens_[Instrument] = std::move(instrument);
    project_ = std::make_unique<ProjectScreen>();
    groove_ = std::make_unique<GrooveScreen>();
    file_ = std::make_unique<FileScreen>();
    rack_ = std::make_unique<RackScreen>();
    mixer_ = std::make_unique<MixerScreen>();
    sample_ = std::make_unique<SampleScreen>();
    wave_ = std::make_unique<WaveScreen>();
    settings_ = std::make_unique<SettingsScreen>();
    history_ = std::make_unique<HistoryScreen>();
    phraseFx_ = std::make_unique<PhraseFunctionsScreen>();
    auto table = std::make_unique<TableScreen>();
    table_ = table.get();
    screens_[Table] = std::move(table);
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
    rack_->open(mixer_->cell().track >= 0 ? mixer_->cell().track : rack_->track());
    setScreen(Rack);
}

Screen& AppShell::active() noexcept
{
    if (current_ == Project) {
        return *project_;
    }
    if (current_ == Groove) {
        return *groove_;
    }
    if (current_ == File) {
        return *file_;
    }
    if (current_ == Rack) {
        return *rack_;
    }
    if (current_ == Mixer) {
        return *mixer_;
    }
    if (current_ == SampleEdit) {
        return *sample_;
    }
    if (current_ == WaveEdit) {
        return *wave_;
    }
    if (current_ == Settings) {
        return *settings_;
    }
    if (current_ == History) {
        return *history_;
    }
    if (current_ == PhraseFx) {
        return *phraseFx_;
    }
    return *screens_[static_cast<std::size_t>(current_)];
}

const Screen& AppShell::active() const noexcept
{
    return const_cast<AppShell*>(this)->active();
}

// Moving right follows the cursor (LSDJ-style): a song cell opens its chain on
// that track; a chain step opens its phrase, previewing on the chain's track.
// From an empty cell the next screen keeps what it showed, with the new track.
void AppShell::navigateRight(const ScreenContext& ctx) noexcept
{
    const auto& song = ctx.doc.song();
    if (current_ == Song) {
        const std::uint8_t chain = song_->chainAtCursor(song);
        chain_->open(chain < engine::model::kChainCount ? chain : chain_->chain(), song_->track(), song_->row());
    } else if (current_ == Chain) {
        const std::uint8_t phrase = chain_->phraseAtCursor(song);
        phrase_->open(phrase < engine::model::kPhraseCount ? phrase : phrase_->phrase(), chain_->currentTrack());
    } else if (current_ == Phrase) {
        const std::uint8_t inst = phrase_->instrumentAtCursor(song);
        instrument_->open(inst < engine::model::kInstrumentCount ? inst : instrument_->instrument(),
                          phrase_->currentTrack());
    } else if (current_ == Instrument) {
        // The table the phrase step starts (0Z), else the instrument's own (decision 0042), else the one shown last.
        const std::uint8_t t = phrase_->tableAtCursor(song);
        const int own = engine::instrumentTable(song.instruments[static_cast<std::size_t>(instrument_->instrument())]);
        table_->open(t < engine::model::kTableCount ? t : own >= 0 ? own : table_->table(), instrument_->currentTrack(),
                     instrument_->instrument());
    }
    setScreen(std::min(current_ + 1, ScreenCount - 1)); // the main row ends at Table: never step into Project
}

// SELECT+Down from Instrument: the Sample screen for a Sample instrument, the Wave
// screen (its own page) for a WAVE instrument, nothing for other types.
bool AppShell::instrumentIsSample(const ScreenContext& ctx) const noexcept
{
    return ctx.doc.song().instruments[static_cast<std::size_t>(instrument_->instrument())].type == engine::model::InstrumentType::Sample;
}

void AppShell::openInstrumentEditor(const ScreenContext& ctx)
{
    const int id = instrument_->instrument();
    const auto& inst = ctx.doc.song().instruments[static_cast<std::size_t>(id)];
    if (inst.type == engine::model::InstrumentType::Sample) {
        sample_->open(id, instrument_->currentTrack());
        setScreen(SampleEdit);
        return;
    }
    if (inst.type == engine::model::InstrumentType::Wave) {
        wave_->open(id, instrument_->currentTrack()); // the WAVE instrument's own page (decision 0055)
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
            // The top and bottom rows hang off Song (decisions 0059, 0061): Left/Right along the
            // row, and out of it toward Song (Down from the top row, Up from the bottom) straight back.
            if (current_ == Project) {
                if (a.dir == Direction::Down) {
                    setScreen(Song);
                } else if (a.dir == Direction::Right) {
                    setScreen(Settings);
                }
            } else if (current_ == Settings) {
                if (a.dir == Direction::Down) {
                    setScreen(Song);
                } else if (a.dir == Direction::Left) {
                    setScreen(Project);
                } else if (a.dir == Direction::Right) {
                    setScreen(History);
                }
            } else if (current_ == History) {
                if (a.dir == Direction::Down) {
                    setScreen(Song);
                } else if (a.dir == Direction::Left) {
                    setScreen(Settings);
                }
            } else if (current_ == Mixer) {
                if (a.dir == Direction::Up) {
                    setScreen(Song);
                } else if (a.dir == Direction::Right) {
                    openRack();
                }
            } else if (current_ == Rack) {
                if (a.dir == Direction::Up) {
                    setScreen(Song);
                } else if (a.dir == Direction::Left) {
                    setScreen(Mixer);
                }
            } else if (current_ == Groove) {
                if (a.dir == Direction::Up) {
                    setScreen(Phrase); // back above it
                }
            } else if (current_ == File) {
                if (a.dir == Direction::Down) {
                    instrument_->open(file_->instrument(), instrument_->currentTrack()); // L/R may have moved on
                    setScreen(Instrument); // back under it
                }
            } else if (current_ == PhraseFx) {
                if (a.dir == Direction::Down) {
                    phrase_->open(phraseFx_->phrase(), phraseFx_->currentTrack()); // L/R may have moved on
                    setScreen(Phrase); // back under it
                }
            } else if (current_ == SampleEdit || current_ == WaveEdit) {
                if (a.dir == Direction::Up) {
                    if (current_ == SampleEdit) {
                        instrument_->open(sample_->instrument(), sample_->currentTrack()); // L/R may have moved on
                    }
                    setScreen(Instrument);
                }
            } else if (a.dir == Direction::Left) {
                setScreen(current_ - 1);
            } else if (a.dir == Direction::Right) {
                navigateRight(ctx);
            } else if (a.dir == Direction::Up && current_ == Song) {
                setScreen(lastTop_); // the top-row screen you were on last (Project at first)
            } else if (a.dir == Direction::Down && current_ == Song) {
                if (lastBottom_ == Rack) {
                    openRack();
                } else {
                    setScreen(Mixer);
                }
            } else if (a.dir == Direction::Down && current_ == Phrase) {
                setScreen(Groove); // the groove shown last, as before (decision 0062)
            } else if (a.dir == Direction::Up && current_ == Instrument && instrumentIsSample(ctx)) {
                // A Sample instrument's files: above it, loading into it (decision 0054).
                file_->open(instrument_->instrument(), ctx);
                setScreen(File);
            } else if (a.dir == Direction::Up && current_ == Phrase) {
                // The phrase's functions: above it (decision 0060).
                phraseFx_->open(phrase_->phrase(), phrase_->currentTrack());
                setScreen(PhraseFx);
            } else if (a.dir == Direction::Down && current_ == Instrument) {
                openInstrumentEditor(ctx);
            }
            break;
        case ActionType::PlaySong:
            if (ctx.telemetry.mode == engine::PlayMode::Live) {
                ctx.transport.stop(); // live: SELECT + START stops everything at once
                break;
            }
            // From the Song screen's cursor row there; elsewhere from the row
            // the Chain screen was opened from.
            ctx.transport.playSong(current_ == Song ? song_->row() : chain_->songRow());
            break;
        case ActionType::PlayRow:
            if (current_ == Song && song_->live()) {
                song_->queueRow(ctx);
                break;
            }
            [[fallthrough]]; // elsewhere B + START is START
        case ActionType::PlayStop:
            if (current_ == Song && song_->live()) {
                song_->play(ctx); // live: queue, never stop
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
    const auto type = ctx.doc.song().instruments[static_cast<std::size_t>(instrument_->instrument())].type;
    const bool sample = type == engine::model::InstrumentType::Sample;
    const bool wave = type == engine::model::InstrumentType::Wave;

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
        char above = column == Phrase ? 'X' : column == Instrument && sample ? 'F' : 0;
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
