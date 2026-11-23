#include "tracker/ui/shell/app_shell.hpp"

#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/panels.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace tracker::ui {

namespace {

// Screen map letters (DESIGN.md §3.3).
constexpr std::string_view kMainRow = "SCPIT";
constexpr char kAbove[AppShell::ScreenCount] = {'*', 'P', 'F', 0, 0}; // * = Settings (M4.6)
constexpr char kBelow[AppShell::ScreenCount] = {0, 'G', 'R', 'W', 0};

// What an undo or redo changed, short enough for the side panel: "PHR 05", "RACK 3", "MIXER" (M5.C3).
std::size_t describeTarget(const engine::model::EditTarget& t, std::array<char, 8>& out) noexcept
{
    using P = engine::model::Pool;
    const char* name = nullptr;
    int index = t.index;
    bool oneDigit = false;
    switch (t.pool) {
    case P::Project: name = "PROJ"; index = -1; break;
    case P::Rows: name = "ROW"; break;
    case P::Chains: name = "CHN"; break;
    case P::Phrases: name = "PHR"; break;
    case P::Instruments: name = "INS"; break;
    case P::Tables: name = "TBL"; break;
    case P::Grooves: name = "GRV"; break;
    case P::Racks: name = "RACK"; index = t.index + 1; oneDigit = true; break; // tracks 1-8
    case P::Samples: name = "SMP"; break;
    case P::Mixer: name = "MIXER"; index = -1; break;
    case P::Waves: name = "WAVE"; oneDigit = true; break;
    default: return 0;
    }
    const int n = index < 0   ? std::snprintf(out.data(), out.size(), "%s", name)
                  : oneDigit ? std::snprintf(out.data(), out.size(), "%s %X", name, static_cast<unsigned>(index))
                             : std::snprintf(out.data(), out.size(), "%s %02X", name, static_cast<unsigned>(index));
    return n > 0 ? std::min(static_cast<std::size_t>(n), out.size() - 1) : 0;
}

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

// SELECT+Down from Instrument: the Sample screen for a Sample instrument, else
// the Wave screen (on the drawn wave the instrument plays, if it plays one).
void AppShell::openInstrumentEditor(const ScreenContext& ctx)
{
    const int id = instrument_->instrument();
    const auto& inst = ctx.doc.song().instruments[static_cast<std::size_t>(id)];
    if (inst.type == engine::model::InstrumentType::Sample) {
        sample_->open(id, instrument_->currentTrack());
        setScreen(SampleEdit);
        return;
    }
    const engine::ChipParams p = engine::readChipParams(inst);
    const bool drawn = inst.type == engine::model::InstrumentType::Wave && engine::isDrawnWave(p.shape);
    wave_->open(drawn ? p.shape - engine::kWaveDrawnFirst : -1, id, instrument_->currentTrack());
    setScreen(WaveEdit);
}

void AppShell::update(const ActionList& actions, PadBits held, ScreenContext& ctx)
{
    held_ = held;
    ctx.held = held;
    active().tick(ctx);
    if (active().capturingKeys()) {
        return; // rebinding keys: the keys pressed are being captured, not acted on
    }
    if (!isHeld(held, PadButton::A)) {
        valueRun_ = false; // releasing A closes a run of value changes
    }
    for (const Action& a : actions) {
        hasLast_ = true;
        last_ = a.type;
        lastUndoFailed_ = false;
        switch (a.type) {
        case ActionType::Undo:
        case ActionType::Redo:
            active().leave(); // a selection would describe rows that just changed
            lastUndoFailed_ = !(a.type == ActionType::Undo ? ctx.doc.undo() : ctx.doc.redo());
            valueRun_ = false;
            undoWhatLength_ = lastUndoFailed_ ? 0 : describeTarget(ctx.doc.lastStepTarget(), undoWhat_);
            break;
        case ActionType::NavScreen:
            if (current_ == Settings) {
                if (a.dir == Direction::Down) {
                    setScreen(Song); // back under it
                }
            } else if (current_ == Project) {
                if (a.dir == Direction::Down) {
                    setScreen(Chain); // back under it
                }
            } else if (current_ == Groove) {
                if (a.dir == Direction::Up) {
                    setScreen(Chain); // back above it
                }
            } else if (current_ == File) {
                if (a.dir == Direction::Down) {
                    setScreen(Phrase); // back under it
                }
            } else if (current_ == Rack) {
                if (a.dir == Direction::Up) {
                    setScreen(Phrase); // back above it
                } else if (a.dir == Direction::Down) {
                    setScreen(Mixer);
                }
            } else if (current_ == Mixer) {
                if (a.dir == Direction::Up) {
                    setScreen(Rack);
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
                setScreen(Settings);
            } else if (a.dir == Direction::Up && current_ == Chain) {
                setScreen(Project);
            } else if (a.dir == Direction::Down && current_ == Chain) {
                setScreen(Groove);
            } else if (a.dir == Direction::Up && current_ == Phrase) {
                file_->open(phrase_->instrumentAtCursor(ctx.doc.song()), ctx);
                setScreen(File);
            } else if (a.dir == Direction::Down && current_ == Phrase) {
                rack_->open(phrase_->currentTrack(), phrase_->phrase());
                setScreen(Rack);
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

void AppShell::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    PanelState panels;
    const int column = mapColumn();
    const bool below = current_ == Groove || current_ == Rack || current_ == Mixer || current_ == SampleEdit || current_ == WaveEdit;
    panels.map = MiniMap{kMainRow, column, kAbove[column], kBelow[column], (current_ == Project || current_ == File || current_ == Settings) ? -1 : below ? 1 : 0};
    if (column == Instrument) {
        // S or W: the editor SELECT+Down opens for this instrument.
        const bool sample = current_ == SampleEdit ||
                            (current_ != WaveEdit && ctx.doc.song().instruments[static_cast<std::size_t>(instrument_->instrument())].type ==
                                                         engine::model::InstrumentType::Sample);
        panels.map.below = sample ? 'S' : 'W';
    }
    if (current_ == Mixer) {
        panels.map.below = 'M'; // two levels below Phrase: the map shows where you are
    }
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
    drawFrame(fb, panels);
    active().draw(fb, ctx);
}

} // namespace tracker::ui
