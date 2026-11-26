// M4.6: app settings: the file, applying changes, and the Settings screen (decision 0038).

#include "app_settings.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-settings-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

Settings sample()
{
    Settings s;
    s.audioDevice = "Speakers (USB Audio)";
    s.bufferFrames = 512;
    s.midiOut = "loopMIDI Port";
    s.clockOut = false;
    s.midiIn = "loopMIDI Port 2";
    s.midiOffsetMs = -12;
    s.face = FaceSetting::Nintendo;
    s.leftStick = false;
    s.keys[static_cast<std::size_t>(PadButton::A)] = "K";
    s.keys[static_cast<std::size_t>(PadButton::Start)] = "Return, Keypad Enter";
    s.scale = 3;
    s.fullscreen = true;
    s.palette = 1;
    s.font = 1;
    s.autosaveSeconds = 30;
    return s;
}

} // namespace

TEST_CASE("settings file: everything round-trips; bad lines warn and keep the default")
{
    std::vector<std::string> warnings;
    const Settings s = sample();
    CHECK(parseSettings(formatSettings(s), warnings) == s);
    CHECK(warnings.empty());
    CHECK(parseSettings(formatSettings(Settings{}), warnings) == Settings{});
    CHECK(parseSettings("", warnings) == Settings{});
    CHECK(warnings.empty());

    const Settings bad = parseSettings("audio.buffer = 300\n"   // not a choice
                                       "midi.offset_ms = 500\n" // out of range
                                       "controls.face = sega\n"
                                       "display.fullscreen = maybe\n"
                                       "volume = 11\n"
                                       "no equals sign\n"
                                       "  # a comment  \n"
                                       "project.autosave_seconds = 5\n",
                                       warnings);
    CHECK(warnings.size() == 6);
    CHECK(bad.bufferFrames == 256);
    CHECK(bad.midiOffsetMs == 0);
    CHECK(bad.face == FaceSetting::ByLabel);
    CHECK_FALSE(bad.fullscreen);
    CHECK(bad.autosaveSeconds == 5); // good lines still count
}

TEST_CASE("settings file: a missing file gives the defaults; save then load gives the same")
{
    TempDir dir;
    std::vector<std::string> warnings;
    CHECK(app::loadSettingsFile(dir.path / "settings.txt", warnings) == Settings{});
    CHECK(warnings.empty());
    std::string error;
    REQUIRE(app::saveSettingsFile(dir.path / "settings.txt", sample(), error));
    CHECK(app::loadSettingsFile(dir.path / "settings.txt", warnings) == sample());
    CHECK(warnings.empty());
}

TEST_CASE("settings: key bindings replace a button's defaults; face layout and stick carry over")
{
    const platform::InputConfig plain = app::inputConfigFor(Settings{});
    const platform::InputConfig def = platform::defaultInputConfig();
    CHECK(plain.keys.size() == def.keys.size());

    const platform::InputConfig c = app::inputConfigFor(sample());
    std::vector<std::string> startKeys;
    std::vector<std::string> aKeys;
    for (const platform::KeyBinding& k : c.keys) {
        if (k.button == PadButton::Start) {
            startKeys.push_back(k.scancodeName);
        }
        if (k.button == PadButton::A) {
            aKeys.push_back(k.scancodeName);
        }
    }
    CHECK(startKeys == std::vector<std::string>{"Return", "Keypad Enter"});
    CHECK(aKeys == std::vector<std::string>{"K"});
    CHECK(c.faceLayout == platform::FaceLayout::Nintendo);
    CHECK_FALSE(c.leftStickAsDpad);
}

TEST_CASE("settings: a change is saved, but this run's command-line options never are")
{
    TempDir dir;
    const fs::path file = dir.path / "settings.txt";
    Settings fromFile;
    fromFile.palette = 0;
    fromFile.autosaveSeconds = 20;
    Settings session = fromFile;
    session.midiOffsetMs = 40; // as if --midi-offset 40
    session.scale = 2;         // as if --scale 2
    app::AppSettings settings(file, fromFile, session, {});

    Settings next = settings.settings();
    next.palette = 1;
    const StoreResult r = settings.apply(next);
    CHECK(r.ok);
    CHECK(r.message == "SETTINGS SAVED");
    CHECK(settings.settings().palette == 1);
    CHECK(settings.settings().midiOffsetMs == 40); // still in force this run

    std::vector<std::string> warnings;
    const Settings saved = app::loadSettingsFile(file, warnings);
    CHECK(saved.palette == 1);
    CHECK(saved.midiOffsetMs == 0); // the command-line option stayed out of the file
    CHECK(saved.scale == 0);
    CHECK(saved.autosaveSeconds == 20);

    // Changing the overridden setting itself does save it.
    next = settings.settings();
    next.scale = 3;
    REQUIRE(settings.apply(next).ok);
    CHECK(app::loadSettingsFile(file, warnings).scale == 3);
}

TEST_CASE("settings: without an audio device, MIDI or input the app still takes the settings")
{
    TempDir dir;
    app::AppSettings settings(dir.path / "settings.txt", {}, {}, {});
    Settings next;
    next.bufferFrames = 1024;
    const StoreResult r = settings.apply(next);
    CHECK(r.message == "NO AUDIO IN THIS RUN (--NO-AUDIO)");
    CHECK(settings.settings().bufferFrames == 1024);
    CHECK_FALSE(settings.audioInUse().open);
    CHECK_FALSE(settings.midiOutOpen());
}

// --- The screen --------------------------------------------------------------------------

namespace {

struct FakeHost : SettingsHost {
    Settings s;
    int applies = 0;
    int refreshes = 0;
    const Settings& settings() const override { return s; }
    StoreResult apply(const Settings& next) override
    {
        ++applies;
        s = next;
        return {true, "SETTINGS SAVED"};
    }
    void refreshDevices() override { ++refreshes; }
    std::vector<std::string> audioOutputs() const override { return {"Speakers", "Headphones"}; }
    std::vector<std::string> midiOutputs() const override { return {"loopMIDI Port"}; }
    std::vector<std::string> midiInputs() const override { return {"loopMIDI Port"}; }
    int maxScale() const override { return 4; }
    std::vector<std::string> keyPresses; // what takeKeyPress() hands out, oldest first
    std::string takeKeyPress() override
    {
        if (keyPresses.empty()) {
            return {};
        }
        std::string k = keyPresses.front();
        keyPresses.erase(keyPresses.begin());
        return k;
    }
};

struct NoTransport : Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

struct ScreenRig {
    engine::Document doc;
    FakeHost host;
    NoTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, nullptr, nullptr, &host};
    SettingsScreen screen;
    void act(ActionType t, Direction d = Direction::Up) { screen.handle({t, d}, ctx); }
    void to(int field)
    {
        while (screen.field() < field) {
            act(ActionType::Move, Direction::Down);
        }
        while (screen.field() > field) {
            act(ActionType::Move, Direction::Up);
        }
    }
};

} // namespace

TEST_CASE("settings screen: most settings apply at once; B + A restores the default")
{
    ScreenRig r;
    r.to(SettingsScreen::Colours);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.host.s.palette == 1);
    CHECK(r.host.applies == 1);
    r.act(ActionType::ValueChange, Direction::Up); // A + Up: the last theme
    CHECK(r.host.s.palette == kPaletteCount - 1);
    CHECK(r.host.applies == 2);
    r.act(ActionType::ValueChange, Direction::Right); // already the last: nothing to apply
    CHECK(r.host.applies == 2);
    r.act(ActionType::Cut);
    CHECK(r.host.s.palette == 0);

    r.to(SettingsScreen::Autosave);
    r.act(ActionType::ValueChange, Direction::Right); // 10 -> 20
    CHECK(r.host.s.autosaveSeconds == 20);
    r.act(ActionType::ValueChange, Direction::Down); // the first choice: off
    CHECK(r.host.s.autosaveSeconds == 0);

    r.to(SettingsScreen::Offset);
    r.act(ActionType::ValueChange, Direction::Up); // A + Up: 10 ms
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.host.s.midiOffsetMs == 11);

    r.to(SettingsScreen::Scale);
    for (int i = 0; i < 10; ++i) {
        r.act(ActionType::ValueChange, Direction::Right);
    }
    CHECK(r.host.s.scale == 4); // no further than fits

}

TEST_CASE("settings screen: FACE waits for A, so A and B never swap while A is held")
{
    ScreenRig r;
    r.to(SettingsScreen::Face);
    r.act(ActionType::ValueChange, Direction::Right);
    r.act(ActionType::ValueChange, Direction::Right); // still the same held A: BY LABEL -> XBOX -> NINTENDO
    CHECK(r.screen.drafting() == SettingsScreen::Face);
    CHECK(r.screen.draft().face == FaceSetting::Nintendo);
    CHECK(r.host.applies == 0);
    CHECK(r.host.s.face == FaceSetting::ByLabel);
    r.act(ActionType::ValueChange, Direction::Left); // and back, with the same button
    CHECK(r.screen.draft().face == FaceSetting::Xbox);
    r.act(ActionType::Confirm);
    CHECK(r.host.applies == 1);
    CHECK(r.host.s.face == FaceSetting::Xbox);
    CHECK(r.screen.drafting() == -1);

    r.act(ActionType::ValueChange, Direction::Right); // NINTENDO, then away: forgotten
    r.act(ActionType::Move, Direction::Down);
    CHECK(r.screen.drafting() == -1);
    CHECK(r.host.s.face == FaceSetting::Xbox);
}

TEST_CASE("settings screen: A on KEYS asks for each button's key in turn; Escape cancels (M5.D3)")
{
    ScreenRig r;
    r.to(SettingsScreen::Keys);
    r.host.keyPresses = {"X"}; // the key that pressed A: forgotten
    r.act(ActionType::Confirm);
    REQUIRE(r.screen.capturing() == 0);
    CHECK(r.screen.capturingKeys());
    const std::vector<std::string> keys = {"W", "S", "A", "D", "K", "J", "Q", "E", "U", "I"};
    for (std::size_t i = 0; i < keys.size(); ++i) {
        r.host.keyPresses = {keys[i]};
        if (i == 2) {
            r.host.keyPresses = {"W", "A"}; // W is taken (Up): refused, then A
        }
        r.screen.tick(r.ctx);
        if (i == 2) {
            CHECK(r.screen.capturing() == 2); // still asking for Left
            CHECK(r.screen.message() == "ALREADY USED: PRESS ANOTHER KEY");
            r.screen.tick(r.ctx);
        }
    }
    CHECK(r.screen.capturing() == -1);
    CHECK(r.host.applies == 1);
    CHECK(r.host.s.keys[static_cast<std::size_t>(PadButton::Up)] == "W");
    CHECK(r.host.s.keys[static_cast<std::size_t>(PadButton::A)] == "K");
    CHECK(r.host.s.keys[static_cast<std::size_t>(PadButton::R)] == "I");

    // Escape halfway: nothing changes.
    r.act(ActionType::Confirm);
    r.host.keyPresses = {"Z"};
    r.screen.tick(r.ctx);
    r.host.keyPresses = {"Escape"};
    r.screen.tick(r.ctx);
    CHECK(r.screen.capturing() == -1);
    CHECK(r.host.applies == 1);
    CHECK(r.host.s.keys[static_cast<std::size_t>(PadButton::Up)] == "W");

    // With only a pad: any pad button cancels, so no one is stuck without a keyboard.
    r.host.keyPresses = {std::string(kGamepadPressName)}; // the pad's A that started it: forgotten
    r.act(ActionType::Confirm);
    REQUIRE(r.screen.capturingKeys());
    r.host.keyPresses = {std::string(kGamepadPressName)};
    r.screen.tick(r.ctx);
    CHECK_FALSE(r.screen.capturingKeys());
    CHECK(r.screen.message() == "KEYS UNCHANGED");
    CHECK(r.host.applies == 1);
}

TEST_CASE("settings screen: devices wait for A; moving away forgets; reaching them refreshes the lists")
{
    ScreenRig r;
    r.act(ActionType::ValueChange, Direction::Right); // OUTPUT: Speakers
    CHECK(r.screen.drafting() == SettingsScreen::Output);
    CHECK(r.screen.draft().audioDevice == "Speakers");
    CHECK(r.host.applies == 0);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.screen.draft().audioDevice == "Headphones");
    r.act(ActionType::Confirm);
    CHECK(r.host.applies == 1);
    CHECK(r.host.s.audioDevice == "Headphones");
    CHECK(r.screen.drafting() == -1);

    r.act(ActionType::Move, Direction::Down); // BUFFER
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.screen.draft().bufferFrames == 512);
    r.act(ActionType::Move, Direction::Down); // away: forgotten
    CHECK(r.screen.drafting() == -1);
    CHECK(r.host.s.bufferFrames == 256);
    CHECK(r.host.refreshes >= 1); // MIDI OUT is a device setting too

    r.act(ActionType::ValueChange, Direction::Right); // MIDI OUT: loopMIDI Port
    r.act(ActionType::ValueChange, Direction::Left);  // back to NONE: nothing to apply
    CHECK(r.screen.drafting() == -1);
}

TEST_CASE("settings screen: Song, Up to Project, Right to Settings; back the same way (decision 0059)")
{
    engine::Document doc;
    FakeHost host;
    NoTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, nullptr, nullptr, &host};
    AppShell shell;
    shell.setScreen(AppShell::Song);
    auto nav = [&](Direction d) {
        ActionList l;
        l.push({ActionType::NavScreen, d});
        shell.update(l, 0, ctx);
    };
    nav(Direction::Up); // Project, the top row's first screen (decision 0059)
    CHECK(shell.screen() == AppShell::Project);
    nav(Direction::Right);
    CHECK(shell.screen() == AppShell::Settings);
    nav(Direction::Down); // straight back to Song (decision 0061)
    CHECK(shell.screen() == AppShell::Song);
    nav(Direction::Up); // and back to Settings, the last one
    CHECK(shell.screen() == AppShell::Settings);
    nav(Direction::Left);
    CHECK(shell.screen() == AppShell::Project);
    nav(Direction::Down);
    CHECK(shell.screen() == AppShell::Song);
}

TEST_CASE("settings screen: the button that ends KEYS does nothing else on that frame")
{
    struct CountingTransport : NoTransport {
        int plays = 0;
        void playSong(int) override { ++plays; }
    };
    engine::Document doc;
    FakeHost host;
    CountingTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, nullptr, nullptr, &host};
    AppShell shell;
    shell.setScreen(AppShell::Settings);
    auto frame = [&](std::vector<std::string> keys, ActionType t, Direction d = Direction::Up) {
        host.keyPresses = std::move(keys);
        ActionList l;
        l.push({t, d});
        shell.update(l, 0, ctx);
    };
    SettingsScreen& s = shell.settingsScreen();
    for (int i = 0; i < SettingsScreen::FieldCount && s.field() != SettingsScreen::Keys; ++i) {
        frame({}, ActionType::Move, Direction::Down);
    }
    REQUIRE(s.field() == SettingsScreen::Keys);

    // The pad's A cancels: it must not start KEYS again on the same frame.
    frame({std::string(kGamepadPressName)}, ActionType::Confirm);
    REQUIRE(s.capturingKeys());
    frame({std::string(kGamepadPressName)}, ActionType::Confirm);
    CHECK_FALSE(s.capturingKeys());
    CHECK(s.message() == "KEYS UNCHANGED");

    // START cancels without playing; the D-pad cancels without moving.
    frame({}, ActionType::Confirm);
    REQUIRE(s.capturingKeys());
    frame({std::string(kGamepadPressName)}, ActionType::PlayStop);
    CHECK_FALSE(s.capturingKeys());
    CHECK(transport.plays == 0);
    frame({}, ActionType::Confirm);
    frame({std::string(kGamepadPressName)}, ActionType::Move, Direction::Up);
    CHECK_FALSE(s.capturingKeys());
    CHECK(s.field() == SettingsScreen::Keys);

    // The last key captured, if it is also bound to A, does not start KEYS again.
    frame({}, ActionType::Confirm);
    const std::vector<std::string> keys = {"W", "S", "A", "D", "K", "J", "Q", "E", "U", "I"};
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
        frame({keys[i]}, ActionType::Move, Direction::Down); // actions are ignored while capturing
    }
    REQUIRE(s.capturingKeys());
    frame({keys.back()}, ActionType::Confirm);
    CHECK_FALSE(s.capturingKeys());
    CHECK(host.s.keys[static_cast<std::size_t>(PadButton::R)] == "I"); // saved
    CHECK(s.field() == SettingsScreen::Keys);
}

namespace {

std::vector<std::string> keysFor(const platform::InputConfig& c, PadButton b)
{
    std::vector<std::string> out;
    for (const platform::KeyBinding& k : c.keys) {
        if (k.button == b) {
            out.push_back(k.scancodeName);
        }
    }
    return out;
}

} // namespace

TEST_CASE("settings: a button bound to the Comma key keeps it, through the settings file too")
{
    Settings s;
    s.keys[static_cast<std::size_t>(PadButton::A)] = ","; // what KEYS captures for the Comma key
    s.keys[static_cast<std::size_t>(PadButton::B)] = "Z, ,";
    s.keys[static_cast<std::size_t>(PadButton::L)] = ", , Q";
    s.keys[static_cast<std::size_t>(PadButton::R)] = "Q,W";
    const platform::InputConfig c = app::inputConfigFor(s);
    CHECK(keysFor(c, PadButton::A) == std::vector<std::string>{","});
    CHECK(keysFor(c, PadButton::B) == std::vector<std::string>{"Z", ","});
    CHECK(keysFor(c, PadButton::L) == std::vector<std::string>{",", "Q"});
    CHECK(keysFor(c, PadButton::R) == std::vector<std::string>{"Q", "W"});

    std::vector<std::string> warnings;
    const Settings back = parseSettings(formatSettings(s), warnings);
    CHECK(warnings.empty());
    CHECK(keysFor(app::inputConfigFor(back), PadButton::A) == std::vector<std::string>{","});
}

TEST_CASE("settings: MIDI latency counts the device's buffer at the device's own rate")
{
    ui::AudioInUse use;
    use.open = true;
    use.bufferFrames = 441;
    use.sampleRate = 44100; // hardware at 44.1 kHz; we render at 48 kHz
    CHECK(app::outputLatencyNs(use, 48000, 0) == 10'000'000); // 10 ms, not 9.19
    CHECK(app::outputLatencyNs(use, 48000, 5) == 15'000'000);
    use.sampleRate = 0; // unknown: the engine's rate
    CHECK(app::outputLatencyNs(use, 48000, 0) == 9'187'500);
    use.open = false;
    CHECK(app::outputLatencyNs(use, 48000, 3) == 3'000'000);
}

TEST_CASE("settings: F11 or Alt+Enter shows on DISPLAY for this run, without saving it")
{
    TempDir dir;
    app::AppSettings settings(dir.path / "settings.txt", {}, {}, {});
    REQUIRE_FALSE(settings.settings().fullscreen);
    settings.followWindow(true);
    CHECK(settings.settings().fullscreen);
    CHECK_FALSE(settings.fileSettings().fullscreen);
    CHECK_FALSE(fs::exists(dir.path / "settings.txt"));
    settings.followWindow(false);
    CHECK_FALSE(settings.settings().fullscreen);
}

TEST_CASE("input: Return in Alt+Enter is not START until it is let go")
{
    constexpr int kReturn = 40; // any scancode will do
    constexpr int kSpace = 44;
    platform::ShortcutKey s;
    CHECK_FALSE(s.swallows(kReturn, true)); // no shortcut: Return is START
    s.pressed(kReturn);
    CHECK(s.swallows(kReturn, true)); // held after Alt+Enter: not START
    CHECK_FALSE(s.swallows(kSpace, true)); // other keys work
    CHECK(s.swallows(kReturn, true));      // still held, even with Alt let go
    CHECK_FALSE(s.swallows(kReturn, false)); // let go
    CHECK_FALSE(s.swallows(kReturn, true));  // the next press is START again
}

TEST_CASE("settings screen: arriving on OUTPUT lists the devices; its decode line uses the whole width")
{
    struct Host : FakeHost {
        std::string device = "SPEAKERS (REALTEK HIGH DEFIN"; // 11 + 28 = the 39-cell line
        ui::AudioInUse audioInUse() const override
        {
            ui::AudioInUse u;
            u.open = true;
            u.device = device;
            return u;
        }
    };
    engine::Document doc;
    Host host;
    NoTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, nullptr, nullptr, &host};
    AppShell shell;
    shell.setScreen(AppShell::Song);
    for (Direction d : {Direction::Up, Direction::Right}) { // Project, then Settings
        ActionList l;
        l.push({ActionType::NavScreen, d});
        shell.update(l, 0, ctx);
    }
    REQUIRE(shell.screen() == AppShell::Settings);
    REQUIRE(shell.settingsScreen().field() == SettingsScreen::Output);
    shell.update({}, 0, ctx); // the first frame on the screen
    CHECK(host.refreshes == 1);
    shell.update({}, 0, ctx);
    CHECK(host.refreshes == 1); // once per arrival, not every frame

    // "PLAYING ON " and a 28-character name fill the 39-cell line: its last letter shows.
    Framebuffer full;
    shell.draw(full, ctx);
    host.device.pop_back();
    Framebuffer shorter;
    shell.draw(shorter, ctx);
    CHECK_FALSE(std::equal(full.pixels().begin(), full.pixels().end(), shorter.pixels().begin()));
}

TEST_CASE("settings file: device names with spaces at either end, and quotes, come back the same")
{
    Settings s;
    s.audioDevice = "Speakers ";              // a driver's name with a trailing space
    s.midiOut = "  loopMIDI Port";            // and leading ones
    s.midiIn = "\"Quoted\" In";               // quotes inside, as they are
    s.exportFolder = "\"C:/Music/\"";          // a name that starts and ends with a quote
    std::vector<std::string> warnings;
    const Settings back = parseSettings(formatSettings(s), warnings);
    CHECK(warnings.empty());
    CHECK(back.audioDevice == s.audioDevice);
    CHECK(back.midiOut == s.midiOut);
    CHECK(back.midiIn == s.midiIn);
    CHECK(back.exportFolder == s.exportFolder);

    // A file written by hand without quotes reads as before.
    const Settings plain = parseSettings("audio.device = USB Audio  \nmidi.out=\n", warnings);
    CHECK(plain.audioDevice == "USB Audio");
    CHECK(plain.midiOut.empty());
}

TEST_CASE("settings file: a UTF-8 byte order mark (Notepad) does not hide the first setting")
{
    std::vector<std::string> warnings;
    const Settings s = parseSettings("\xEF\xBB\xBF" "audio.buffer = 512\r\ndisplay.scale = 3\r\n", warnings);
    CHECK(warnings.empty());
    CHECK(s.bufferFrames == 512);
    CHECK(s.scale == 3);
}

TEST_CASE("settings screen: keys that work the screenshot menu during KEYS are not bound")
{
    engine::Document doc;
    FakeHost host;
    NoTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, nullptr, nullptr, &host};
    AppShell shell;
    shell.setScreen(AppShell::Settings);
    auto frame = [&](std::vector<std::string> keys, ActionType t, Direction d = Direction::Up) {
        host.keyPresses = std::move(keys);
        ActionList l;
        l.push({t, d});
        shell.update(l, 0, ctx);
    };
    SettingsScreen& s = shell.settingsScreen();
    for (int i = 0; i < SettingsScreen::FieldCount && s.field() != SettingsScreen::Keys; ++i) {
        frame({}, ActionType::Move, Direction::Down);
    }
    frame({}, ActionType::Confirm);
    REQUIRE(s.capturing() == 0);
    CHECK(shell.capturingKeys());
    // Say the menu was open anyway: Return closes it, and is not taken as the key for Up.
    shell.openShotMenu();
    frame({"Return"}, ActionType::Confirm);
    CHECK_FALSE(shell.shotMenuOpen());
    {
        // The next frame: the input still holds whatever was pressed last until it is read.
        ActionList l;
        l.push({ActionType::Move, Direction::Down});
        shell.update(l, 0, ctx);
    }
    CHECK(s.capturing() == 0); // still asking for Up
    frame({"W"}, ActionType::Move, Direction::Down);
    CHECK(s.capturing() == 1); // W for Up, from the keys pressed after the menu
}
