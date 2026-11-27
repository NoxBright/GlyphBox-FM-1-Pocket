#pragma once

// The tracker's screen shell (DESIGN.md §3.3): owns the screens, moves between
// them on the screen map (SELECT + D-pad), turns START into play/stop, routes
// every other action to the current screen, and draws the frame around it.
// Replaces the M0 demo shell.

#include "tracker/common/pad.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/screens/chain_screen.hpp"
#include "tracker/ui/screens/file_screen.hpp"
#include "tracker/ui/screens/groove_screen.hpp"
#include "tracker/ui/screens/history_screen.hpp"
#include "tracker/ui/screens/instrument_screen.hpp"
#include "tracker/ui/screens/mixer_screen.hpp"
#include "tracker/ui/screens/project_screen.hpp"
#include "tracker/ui/screens/rack_screen.hpp"
#include "tracker/ui/screens/sample_screen.hpp"
#include "tracker/ui/screens/settings_screen.hpp"
#include "tracker/ui/screens/phrase_functions_screen.hpp"
#include "tracker/ui/screens/phrase_screen.hpp"
#include "tracker/ui/screens/song_screen.hpp"
#include "tracker/ui/screens/table_screen.hpp"
#include "tracker/ui/screens/voice_screen.hpp"
#include "tracker/ui/screens/wave_screen.hpp"
#include "tracker/ui/shell/screen.hpp"
#include "tracker/ui/widgets.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace tracker::ui {

class AppShell {
public:
    // Main row of the screen map, then the screens off it (decisions 0059-0061):
    //   top row, from Song only:     PROJECT - SETTINGS - HISTORY (Up from Song, then Right)
    //   bottom row, from Song only:  MIXER - RACK (Down from Song, then Right)
    //   above Phrase its FUNCTIONS, below Phrase GROOVE (decision 0062), below Instrument
    //   the Sample or Wave screen (by the instrument's type), above a Sample instrument FILE.
    // Out of Song's rows toward Song goes straight to Song, which returns to the screen of
    // each row you left; the other screens go back to the one they hang from.
    enum ScreenId : int {
        Song = 0, Chain, Phrase, Instrument, Table, ScreenCount,
        Project = ScreenCount, Groove, File, Rack, Mixer, SampleEdit, WaveEdit, Settings, History, PhraseFx, Voice,
        LastScreen = Voice
    };
    static constexpr int kScreenTotal = LastScreen + 1; // every screen, main row and off it

    AppShell();

    void update(const ActionList& actions, PadBits held, ScreenContext& ctx);
    void draw(Framebuffer& fb, const ScreenContext& ctx) const;

    // Screenshots (decision 0058). SELECT+B+A asks for one; the app (which also takes the
    // gamepad's Share button and F12) captures the frame just drawn, then opens the menu,
    // SAVE or COPY. While it is open the shell takes every action: Up/Down choose, A picks,
    // B cancels. The app carries out the choice and reports it back for the panel.
    enum class ShotChoice { None, Save, Copy };
    bool takeShotRequest() noexcept
    {
        const bool r = shotRequest_;
        shotRequest_ = false;
        return r;
    }
    void openShotMenu() noexcept;
    bool shotMenuOpen() const noexcept { return shotMenu_; }
    // The Settings screen is taking key presses as new bindings (KEYS): a screenshot key or
    // button is then just another key, not a screenshot.
    bool capturingKeys() const { return active().capturingKeys(); }
    int shotCursor() const noexcept { return shotCursor_; }
    ShotChoice takeShotChoice() noexcept
    {
        const ShotChoice c = shotChoice_;
        shotChoice_ = ShotChoice::None;
        return c;
    }
    // What happened, for the panel's LAST: `result` a fixed word (SAVED, COPIED, FAILED), `detail` a second line.
    void shotDone(std::string_view result, std::string detail = {});

    int screen() const noexcept { return current_; }
    void setScreen(int id) noexcept;
    // The mini-map for where you are: the path from the main row lit, the rest dim (decision 0059).
    MiniMap miniMap(const ScreenContext& ctx) const;

    SongScreen& songScreen() noexcept { return as<SongScreen>(Song); }
    ChainScreen& chainScreen() noexcept { return as<ChainScreen>(Chain); }
    PhraseScreen& phraseScreen() noexcept { return as<PhraseScreen>(Phrase); }
    InstrumentScreen& instrumentScreen() noexcept { return as<InstrumentScreen>(Instrument); }
    ProjectScreen& projectScreen() noexcept { return as<ProjectScreen>(Project); }
    GrooveScreen& grooveScreen() noexcept { return as<GrooveScreen>(Groove); }
    FileScreen& fileScreen() noexcept { return as<FileScreen>(File); }
    RackScreen& rackScreen() noexcept { return as<RackScreen>(Rack); }
    MixerScreen& mixerScreen() noexcept { return as<MixerScreen>(Mixer); }
    SampleScreen& sampleScreen() noexcept { return as<SampleScreen>(SampleEdit); }
    WaveScreen& waveScreen() noexcept { return as<WaveScreen>(WaveEdit); }
    TableScreen& tableScreen() noexcept { return as<TableScreen>(Table); }
    SettingsScreen& settingsScreen() noexcept { return as<SettingsScreen>(Settings); }
    HistoryScreen& historyScreen() noexcept { return as<HistoryScreen>(History); }
    PhraseFunctionsScreen& phraseFunctionsScreen() noexcept { return as<PhraseFunctionsScreen>(PhraseFx); }
    VoiceScreen& voiceScreen() noexcept { return as<VoiceScreen>(Voice); }

private:
    // Every screen, by its ScreenId; each is made once, in the constructor, as its own type.
    std::array<std::unique_ptr<Screen>, kScreenTotal> screens_;
    template <class T>
    T& as(int id) noexcept
    {
        return static_cast<T&>(*screens_[static_cast<std::size_t>(id)]);
    }
    template <class T>
    const T& as(int id) const noexcept
    {
        return static_cast<const T&>(*screens_[static_cast<std::size_t>(id)]);
    }
    void navigate(Direction d, ScreenContext& ctx);
    void navigateRight(const ScreenContext& ctx) noexcept;
    Screen& active() noexcept;
    const Screen& active() const noexcept;
    bool offRow() const noexcept { return current_ >= ScreenCount; }
    bool instrumentIsSample(const ScreenContext& ctx) const noexcept;
    bool instrumentIsSynth(const ScreenContext& ctx) const noexcept;
    int mapColumn() const noexcept
    {
        return current_ == PhraseFx || current_ == Groove                             ? Phrase
               : (current_ == File || current_ == SampleEdit || current_ == WaveEdit || current_ == Voice) ? Instrument
               : offRow()                                                             ? Song // the top and bottom rows
                                                                                      : current_;
    }

    void openInstrumentEditor(const ScreenContext& ctx);
    void openRack() noexcept;
    int lastTop_ = Project;   // the top-row screen Song's SELECT+Up returns to
    int lastBottom_ = Mixer;  // the bottom-row screen Song's SELECT+Down returns to
    int current_ = Phrase;
    PadBits held_ = 0;
    bool hasLast_ = false;
    ActionType last_ = ActionType::Move;
    bool valueRun_ = false; // the last step was an A + D-pad change and A is still held
    bool lastUndoFailed_ = false;
    std::string undoWhat_; // what the last undo / redo changed, e.g. "PHR 05" (M5.C3)
    bool shotRequest_ = false;
    bool shotMenu_ = false;
    int shotCursor_ = 0; // 0 SAVE, 1 COPY
    ShotChoice shotChoice_ = ShotChoice::None;
    std::string_view shotResult_; // shown as LAST after a screenshot
    std::string shotDetail_;
    bool updateShotMenu(const ActionList& actions);

public:
    // What the HUD shows under UNDO / REDO, or empty (tests).
    std::string_view undoWhat() const noexcept { return undoWhat_; }
};

} // namespace tracker::ui
