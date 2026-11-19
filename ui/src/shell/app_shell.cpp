#include "tracker/ui/shell/app_shell.hpp"

#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/panels.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <string_view>

namespace tracker::ui {

namespace {

// A screen that is not built yet: its title and when it arrives.
class PlaceholderScreen : public Screen {
public:
    PlaceholderScreen(std::string_view title, std::string_view arrives) : title_(title), arrives_(arrives) {}

    void handle(const Action&, ScreenContext&) override {}
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }

    void draw(Framebuffer& fb, const ScreenContext&) const override
    {
        drawTextAt(fb, 0, 0, title_, Colour::Title);
        drawTextAt(fb, 0, 3, "THIS SCREEN ARRIVES IN", Colour::Label);
        drawTextAt(fb, 23, 3, arrives_, Colour::Value);
        drawTextAt(fb, 0, 5, "SELECT+LEFT/RIGHT: OTHER SCREENS", Colour::Empty);
    }

private:
    std::string_view title_;
    std::string_view arrives_;
};

// Screen map letters (DESIGN.md §3.3).
constexpr std::string_view kMainRow = "SCPIT";
constexpr char kAbove[AppShell::ScreenCount] = {0, 'P', 'F', 0, 0};
constexpr char kBelow[AppShell::ScreenCount] = {0, 'G', 'R', 'W', 0};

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
    screens_[Table] = std::make_unique<PlaceholderScreen>("TABLE", "M2.2");
}

void AppShell::setScreen(int id) noexcept { current_ = id == Project ? Project : std::clamp(id, 0, ScreenCount - 1); }

Screen& AppShell::active() noexcept
{
    return current_ == Project ? *project_ : *screens_[static_cast<std::size_t>(current_)];
}

const Screen& AppShell::active() const noexcept
{
    return current_ == Project ? *project_ : *screens_[static_cast<std::size_t>(current_)];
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
    }
    setScreen(std::min(current_ + 1, ScreenCount - 1)); // the main row ends at Table: never step into Project
}

void AppShell::update(const ActionList& actions, PadBits held, ScreenContext& ctx)
{
    held_ = held;
    for (const Action& a : actions) {
        hasLast_ = true;
        last_ = a.type;
        switch (a.type) {
        case ActionType::NavScreen:
            if (current_ == Project) {
                if (a.dir == Direction::Down) {
                    setScreen(Chain); // back under it
                }
            } else if (a.dir == Direction::Left) {
                setScreen(current_ - 1);
            } else if (a.dir == Direction::Right) {
                navigateRight(ctx);
            } else if (a.dir == Direction::Up && current_ == Chain) {
                setScreen(Project);
            }
            // Other Up/Down neighbours (File, Groove, Rack, Wave) arrive with their screens.
            break;
        case ActionType::PlayStop:
            if (ctx.telemetry.anySound()) {
                ctx.transport.stop(); // also ends an instrument preview that is still ringing
            } else {
                active().play(ctx);
            }
            break;
        default: active().handle(a, ctx); break;
        }
    }
}

void AppShell::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    PanelState panels;
    const int column = mapColumn();
    panels.map = MiniMap{kMainRow, column, kAbove[column], kBelow[column], current_ == Project ? -1 : 0};
    panels.currentTrack = active().currentTrack();
    panels.tempo = ctx.doc.song().project.tempo;
    panels.telemetry = &ctx.telemetry;
    panels.held = held_;
    panels.lastAction = hasLast_ ? actionShortName(last_) : std::string_view{};
    drawFrame(fb, panels);
    active().draw(fb, ctx);
}

} // namespace tracker::ui
