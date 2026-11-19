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
    screens_[Song] = std::make_unique<PlaceholderScreen>("SONG", "M1.6B");
    screens_[Chain] = std::make_unique<PlaceholderScreen>("CHAIN", "M1.6B");
    auto phrase = std::make_unique<PhraseScreen>();
    phrase_ = phrase.get();
    screens_[Phrase] = std::move(phrase);
    screens_[Instrument] = std::make_unique<PlaceholderScreen>("INSTRUMENT", "M1.6C");
    screens_[Table] = std::make_unique<PlaceholderScreen>("TABLE", "M2.2");
}

void AppShell::setScreen(int id) noexcept { current_ = std::clamp(id, 0, ScreenCount - 1); }

void AppShell::update(const ActionList& actions, PadBits held, ScreenContext& ctx)
{
    held_ = held;
    for (const Action& a : actions) {
        hasLast_ = true;
        last_ = a.type;
        switch (a.type) {
        case ActionType::NavScreen:
            if (a.dir == Direction::Left) {
                setScreen(current_ - 1);
            } else if (a.dir == Direction::Right) {
                setScreen(current_ + 1);
            }
            // Up/Down: the screens above and below arrive with them (Project, Groove, Rack, ...).
            break;
        case ActionType::PlayStop:
            if (ctx.telemetry.anyPlaying()) {
                ctx.transport.stop();
            } else {
                screens_[static_cast<std::size_t>(current_)]->play(ctx);
            }
            break;
        default: screens_[static_cast<std::size_t>(current_)]->handle(a, ctx); break;
        }
    }
}

void AppShell::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    PanelState panels;
    panels.map = MiniMap{kMainRow, current_, kAbove[current_], kBelow[current_]};
    panels.currentTrack = screens_[static_cast<std::size_t>(current_)]->currentTrack();
    panels.tempo = ctx.doc.song().project.tempo;
    panels.telemetry = &ctx.telemetry;
    panels.held = held_;
    panels.lastAction = hasLast_ ? actionShortName(last_) : std::string_view{};
    drawFrame(fb, panels);
    screens_[static_cast<std::size_t>(current_)]->draw(fb, ctx);
}

} // namespace tracker::ui
