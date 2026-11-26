// GlyphBox entry point.
// M1.7: a new project with the built-in starter kit opens on the Phrase screen.
// Song, Chain, Phrase, Instrument and Project screens, edited with a controller
// or keyboard, played through the audio engine; projects are saved to and loaded
// from numbered slots on the Project screen.
//
// Options:
//   --screen NAME       start on: phrase (default), song, or layout (diagnostic, no input)
//   --scale N           start at N x scale (default: largest that fits the display)
//   --fullscreen        start in borderless fullscreen (toggle any time: F11 or Alt+Enter)
//   --no-vsync          disable vsync
//   --frames N          quit after N frames
//   --screenshot FILE   save the first frame as a PNG (with --shot-scale N, default 1)
//   --final-shot FILE   save the last frame as a PNG (same scale)
//   --record FILE       record the virtual pad to an input log
//   --replay FILE       drive the pad from an input log instead of devices; quits at its end
//   --realtime          pace a replay at 60 frames per second (default: as fast as possible)
//   --tone              start with the M0 test tone playing (diagnostic)
//   --no-audio          do not open an audio device
//   --projects DIR      where project slots live (default: projects/ beside the app, decision 0049)
//   --samples DIR       where the File screen opens (default: the home folder)
//   --open-slot N       load project slot N at start
//   --list-midi         print the MIDI ports and quit
//   --midi-out PORT     send MIDI clock and MIDI instruments' notes to PORT (a number, or part of its name)
//   --no-midi-clock     with --midi-out: send the notes only
//   --midi-in PORT      follow MIDI clock from PORT (start, stop and tempo)
//   --midi-offset MS    send clock MS milliseconds later (negative: earlier) than the audio it marks
//   --settings FILE     the settings file (default: settings.txt beside the app, or
//                       $TRACKER_SETTINGS). Options below override it for this run only.
//   --autosave-seconds S  autosave unsaved work every S seconds (default 10; 0 = off; replays
//                       count 60 frames as a second)
//   --recover           open the unsaved work an earlier run left, if any (tests)
//   --crash-at-frame N  end abruptly after frame N, as a crash would (tests)
//   --capture FILE S    record the first S seconds of live output from the first
//                       play start to a 32-bit float WAV (compared with exports, M4.1)
// Quit: close the window, or hold L + R + SELECT + START for a second (handhelds, decision 0071).
// Keys: F12 saves screenshots/screenshot-NNN.png (4x) in the data folder. Default pad keys: arrows, X = A, Z = B,
// A = L, S = R, Shift = SELECT, Return/Space = START.
#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/synth/drawn_waves.hpp"
#include "tracker/engine/version.hpp"
#include "tracker/platform/audio.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/platform/input.hpp"
#include "tracker/platform/midi.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/platform/window.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/input_log.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/palette.hpp"
#include "tracker/ui/png.hpp"
#include "tracker/ui/shell/app_shell.hpp"
#include "tracker/ui/test_screen.hpp"

#include "app_settings.hpp"
#include "midi_sync.hpp"
#include "quit_chord.hpp"
#include "screenshots.hpp"
#include "glyphbox_icon.h"
#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

enum class StartScreen { Phrase, Song, Layout };

struct Options {
    tracker::platform::WindowConfig window;
    StartScreen screen = StartScreen::Phrase;
    long maxFrames = -1; // -1 = run until the window is closed
    std::string screenshotPath;
    std::string finalShotPath;
    int screenshotScale = 1;
    std::string recordPath;
    std::string replayPath;
    bool tone = false;
    bool audio = true;
    bool realtime = false;
    std::string projectsDir;
    std::string samplesDir;
    int openSlot = -1;
    bool listMidi = false;
    std::string midiOut;
    bool noMidiClock = false;
    std::string midiIn;
    double midiOffsetMs = 0.0;
    std::string capturePath;
    double captureSeconds = 0.0;
    double autosaveSeconds = 10.0;
    bool autosaveGiven = false;
    bool midiOffsetGiven = false;
    std::string settingsPath;
    bool recover = false;
    long crashAtFrame = -1;
};

// An environment variable, or "" (getenv is deprecated on MSVC).
std::string environment(const char* name)
{
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    std::string out;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        out = value;
    }
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

bool parseOptions(int argc, char** argv, Options& out)
{
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (std::strcmp(a, "--scale") == 0 && hasValue) {
            out.window.scale = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--frames") == 0 && hasValue) {
            out.maxFrames = std::atol(argv[++i]);
        } else if (std::strcmp(a, "--autosave-seconds") == 0 && hasValue) {
            out.autosaveSeconds = std::atof(argv[++i]);
            out.autosaveGiven = true;
        } else if (std::strcmp(a, "--settings") == 0 && hasValue) {
            out.settingsPath = argv[++i];
        } else if (std::strcmp(a, "--recover") == 0) {
            out.recover = true;
        } else if (std::strcmp(a, "--crash-at-frame") == 0 && hasValue) {
            out.crashAtFrame = std::atol(argv[++i]);
        } else if (std::strcmp(a, "--screenshot") == 0 && hasValue) {
            out.screenshotPath = argv[++i];
        } else if (std::strcmp(a, "--final-shot") == 0 && hasValue) {
            out.finalShotPath = argv[++i];
        } else if (std::strcmp(a, "--shot-scale") == 0 && hasValue) {
            out.screenshotScale = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--record") == 0 && hasValue) {
            out.recordPath = argv[++i];
        } else if (std::strcmp(a, "--replay") == 0 && hasValue) {
            out.replayPath = argv[++i];
        } else if (std::strcmp(a, "--projects") == 0 && hasValue) {
            out.projectsDir = argv[++i];
        } else if (std::strcmp(a, "--samples") == 0 && hasValue) {
            out.samplesDir = argv[++i];
        } else if (std::strcmp(a, "--screen") == 0 && hasValue) {
            const char* name = argv[++i];
            if (std::strcmp(name, "phrase") == 0) {
                out.screen = StartScreen::Phrase;
            } else if (std::strcmp(name, "song") == 0) {
                out.screen = StartScreen::Song;
            } else if (std::strcmp(name, "layout") == 0) {
                out.screen = StartScreen::Layout;
            } else {
                std::fprintf(stderr, "unknown screen: %s (use phrase, song or layout)\n", name);
                return false;
            }
        } else if (std::strcmp(a, "--list-midi") == 0) {
            out.listMidi = true;
        } else if (std::strcmp(a, "--midi-out") == 0 && hasValue) {
            out.midiOut = argv[++i];
        } else if (std::strcmp(a, "--no-midi-clock") == 0) {
            out.noMidiClock = true;
        } else if (std::strcmp(a, "--midi-in") == 0 && hasValue) {
            out.midiIn = argv[++i];
        } else if (std::strcmp(a, "--midi-offset") == 0 && hasValue) {
            out.midiOffsetMs = std::atof(argv[++i]);
            out.midiOffsetGiven = true;
        } else if (std::strcmp(a, "--open-slot") == 0 && hasValue) {
            out.openSlot = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--capture") == 0 && i + 2 < argc) {
            out.capturePath = argv[++i];
            out.captureSeconds = std::atof(argv[++i]);
        } else if (std::strcmp(a, "--realtime") == 0) {
            out.realtime = true;
        } else if (std::strcmp(a, "--tone") == 0) {
            out.tone = true;
        } else if (std::strcmp(a, "--no-audio") == 0) {
            out.audio = false;
        } else if (std::strcmp(a, "--fullscreen") == 0) {
            out.window.fullscreen = true;
        } else if (std::strcmp(a, "--no-vsync") == 0) {
            out.window.vsync = false;
        } else {
            std::fprintf(stderr, "unknown option: %s\n", a);
            return false;
        }
    }
    if (out.recover && out.openSlot >= 0) {
        // Loading the slot would replace the recovered work and clear it from disk.
        std::fprintf(stderr, "--recover and --open-slot cannot be used together\n");
        return false;
    }
    return true;
}

bool writeFile(const std::filesystem::path& path, const void* data, std::size_t size)
{
    std::ofstream f(path, std::ios::binary);
    f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    return static_cast<bool>(f);
}

bool readFile(const std::filesystem::path& path, std::string& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool saveScreenshot(const std::filesystem::path& path, const tracker::ui::Framebuffer& fb,
                    const tracker::ui::Palette& palette, int scale)
{
    const std::vector<std::uint8_t> png = tracker::ui::encodePng(fb, palette, scale);
    std::string error = "nothing to encode";
    const bool ok = !png.empty() && tracker::platform::writeFileAtomic(path, png, error); // never half a file
    std::printf("  screenshot %s: %s%s%s\n", ok ? "saved" : "FAILED", tracker::platform::pathText(path).c_str(),
                ok ? "" : ": ", ok ? "" : error.c_str());
    return ok;
}


void printGamepads(const std::vector<std::string>& names)
{
    if (names.empty()) {
        std::printf("  no gamepad connected (keyboard active)\n");
    }
    for (const std::string& n : names) {
        std::printf("  gamepad: %s\n", n.c_str());
    }
}

// What the audio callback works with: the engine and an optional capture of
// its output from the first play start (--capture). The capture buffer is
// allocated up front; the callback only copies into it.
struct AudioUser {
    tracker::engine::Engine* engine = nullptr;
    tracker::app::AudioClock clock; // where the output is in time (MIDI clock)
    std::vector<float> capture;
    std::size_t captured = 0; // audio thread only, read after the device stops
    bool capturing = false;
};

// Runs on the audio thread.
void renderAudio(void* user, float* out, int frames)
{
    auto* a = static_cast<AudioUser*>(user);
    a->clock.publish(a->engine->framesOut(), tracker::platform::nowNs());
    a->engine->process(out, frames);
    if (a->captured >= a->capture.size()) {
        return; // no capture, or full
    }
    int from = 0;
    if (!a->capturing) {
        from = a->engine->playStartedAt(); // the play's first frame in this block
        if (from < 0) {
            return;
        }
        a->capturing = true;
    }
    const std::size_t n = std::min(a->capture.size() - a->captured, static_cast<std::size_t>(frames - from) * 2);
    std::copy_n(out + static_cast<std::ptrdiff_t>(from) * 2, n, a->capture.data() + a->captured);
    a->captured += n;
}

// Playback requests from the screens, as engine commands.
class EngineTransport : public tracker::ui::Transport {
public:
    explicit EngineTransport(tracker::engine::Engine& engine) : engine_(engine) {}
    void playSong(int row) override { engine_.post({tracker::engine::Command::Type::Play, static_cast<float>(row)}); }
    void playPhrase(int track, int phrase) override
    {
        tracker::engine::Command c{tracker::engine::Command::Type::PlayPhrase, static_cast<float>(phrase)};
        c.track = static_cast<std::uint8_t>(track);
        engine_.post(c);
    }
    void stop() override { engine_.post({tracker::engine::Command::Type::Stop}); }
    void playChain(int track, int chain) override
    {
        tracker::engine::Command c{tracker::engine::Command::Type::PlayChain, static_cast<float>(chain)};
        c.track = static_cast<std::uint8_t>(track);
        engine_.post(c);
    }
    void auditionSample(int track) override
    {
        tracker::engine::Command c{tracker::engine::Command::Type::AuditionSample, 0.0f};
        c.track = static_cast<std::uint8_t>(track);
        engine_.post(c);
    }

    void previewNote(int track, int instrument, int note) override
    {
        tracker::engine::Command c{tracker::engine::Command::Type::PreviewNote, static_cast<float>(note)};
        c.track = static_cast<std::uint8_t>(track);
        c.instrument = static_cast<std::uint8_t>(instrument);
        engine_.post(c);
    }

    void queueLive(int track, int row, bool atPhrase) override
    {
        tracker::engine::Command c{tracker::engine::Command::Type::LiveQueue, static_cast<float>(row)};
        c.track = static_cast<std::uint8_t>(track);
        c.atPhrase = atPhrase;
        engine_.post(c);
    }
    void queueLiveRow(int row) override
    {
        engine_.post({tracker::engine::Command::Type::LiveQueueRow, static_cast<float>(row)});
    }
    void playTable(int track, int instrument, int note, int table) override
    {
        tracker::engine::Command c{tracker::engine::Command::Type::PlayTable, static_cast<float>(note)};
        c.track = static_cast<std::uint8_t>(track);
        c.instrument = static_cast<std::uint8_t>(instrument);
        c.table = static_cast<std::uint8_t>(table);
        engine_.post(c);
    }

private:
    tracker::engine::Engine& engine_;
};

} // namespace

int main(int argc, char** argv)
{
    using namespace tracker;
    // Line by line even into a file (the R36S launcher's log.txt, decision 0071): a file is
    // otherwise written in 4 KB blocks, and a crash or a kill loses the last of them, which is
    // the part that says what went wrong.
    // (Windows has no line buffering: _IOLBF there means whole blocks, so it is left alone.)
#ifndef _WIN32
    std::setvbuf(stdout, nullptr, _IOLBF, 1024);
#endif

    Options opts;
    if (!parseOptions(argc, argv, opts)) {
        return 2;
    }
    if (opts.listMidi) {
        const auto outs = platform::midiOutputNames();
        const auto ins = platform::midiInputNames();
        std::printf("MIDI outputs:%s\n", outs.empty() ? " none" : "");
        for (std::size_t p = 0; p < outs.size(); ++p) {
            std::printf("  %zu: %s\n", p, outs[p].c_str());
        }
        std::printf("MIDI inputs:%s\n", ins.empty() ? " none" : "");
        for (std::size_t p = 0; p < ins.size(); ++p) {
            std::printf("  %zu: %s\n", p, ins[p].c_str());
        }
        return 0;
    }

    const std::string version(engine::versionString());
    std::printf("GlyphBox %s (SDL %s)\n", version.c_str(), platform::sdlVersion().c_str());

    platform::Runtime runtime;
    if (!runtime.ok()) {
        std::fprintf(stderr, "SDL init failed: %s\n", runtime.error().c_str());
        return 1;
    }

    opts.window.title = "GlyphBox " + version;
    opts.window.icon32 = kGlyphBoxIcon32; // the designer's icon (decision 0060)
    opts.window.icon16 = kGlyphBoxIcon16;
    opts.window.logicalWidth = ui::layout::kScreenW;
    opts.window.logicalHeight = ui::layout::kScreenH;

    // The app's data folder (decision 0049): beside the app, so a copy of the app keeps its
    // settings, projects and exports with it; the per-user folder only when the app's own
    // folder can't be written (Program Files, a read-only volume, a translocated macOS app).
    // Asked for only when an option doesn't already say where things go.
    std::filesystem::path dataRoot;
    bool dataKnown = false;
    auto dataFolder = [&]() -> const std::filesystem::path& {
        if (!dataKnown) {
            dataKnown = true;
            const std::filesystem::path beside = platform::appFolder();
            if (platform::isWritableFolder(beside)) {
                dataRoot = beside;
                std::printf("  data: %s (beside the app)\n", platform::pathText(dataRoot).c_str());
            } else {
                dataRoot = platform::userDataDir();
                std::printf("  data: %s (the app's folder can't be written)\n", platform::pathText(dataRoot).c_str());
            }
        }
        return dataRoot;
    };

    // Settings (M4.6): the file, then this run's command-line options on top.
    std::filesystem::path settingsFile = opts.settingsPath;
    if (settingsFile.empty()) {
        if (const std::string env = environment("TRACKER_SETTINGS"); !env.empty()) {
            settingsFile = env;
        } else if (const std::filesystem::path& data = dataFolder(); !data.empty()) {
            settingsFile = data / "settings.txt";
        }
    }
    std::vector<std::string> settingsWarnings;
    const ui::Settings fileSettings = app::loadSettingsFile(settingsFile, settingsWarnings);
    ui::Settings sessionSettings = fileSettings;
    if (opts.window.scale > 0) {
        sessionSettings.scale = opts.window.scale;
    }
    opts.window.scale = sessionSettings.scale;
    if (opts.window.fullscreen) {
        sessionSettings.fullscreen = true;
    }
    opts.window.fullscreen = sessionSettings.fullscreen;
    if (!opts.midiOut.empty()) {
        sessionSettings.midiOut = opts.midiOut;
    }
    if (opts.noMidiClock) {
        sessionSettings.clockOut = false;
    }
    if (!opts.midiIn.empty()) {
        sessionSettings.midiIn = opts.midiIn;
    }
    if (opts.midiOffsetGiven) {
        sessionSettings.midiOffsetMs = std::clamp(static_cast<int>(std::lround(opts.midiOffsetMs)), -ui::kMaxMidiOffsetMs, ui::kMaxMidiOffsetMs);
    }
    if (opts.autosaveGiven) {
        sessionSettings.autosaveSeconds = std::max(0, static_cast<int>(std::lround(opts.autosaveSeconds)));
    }
    std::printf("  settings: %s\n", settingsFile.empty() ? "(none)" : platform::pathText(settingsFile).c_str());
    for (const std::string& w : settingsWarnings) {
        std::printf("  settings warning: %s\n", w.c_str());
    }

    std::string error;
    auto window = platform::Window::create(opts.window, error);
    if (!window) {
        std::fprintf(stderr, "window: %s\n", error.c_str());
        return 1;
    }
    std::printf("  renderer %s, vsync %s, scale %dx\n", window->rendererName().c_str(),
                window->vsyncActive() ? "on" : "off", window->pixelScale());

    // Input: a log when replaying, otherwise the real devices.
    ui::InputLog replay;
    const bool replaying = !opts.replayPath.empty();
    std::unique_ptr<platform::Input> input;
    if (replaying) {
        std::string text;
        if (!readFile(opts.replayPath, text) || !ui::InputLog::parse(text, replay, error)) {
            std::fprintf(stderr, "replay %s: %s\n", opts.replayPath.c_str(),
                         error.empty() ? "cannot read file" : error.c_str());
            return 1;
        }
        std::printf("  replaying %s (%u frames)\n", opts.replayPath.c_str(), static_cast<unsigned>(replay.length()));
    } else {
        std::vector<std::string> warnings;
        input = platform::Input::create(app::inputConfigFor(sessionSettings), error, warnings);
        if (!input) {
            std::fprintf(stderr, "input: %s\n", error.c_str());
            return 1;
        }
        for (const std::string& w : warnings) {
            std::printf("  input warning: %s\n", w.c_str());
        }
        printGamepads(input->gamepadNames());
    }

    // The session. Destruction order matters: the audio device stops first,
    // then the engine, then the library that owns the samples.
    constexpr int kSampleRate = 48000;
    auto engine = std::make_unique<engine::Engine>(kSampleRate); // heap: queues, mirror, voices
    engine::SampleLibrary library(engine.get());
    engine::Document doc(engine.get());
    engine::RackHost racks(engine.get()); // rack effects: built here, swapped into the engine
    engine::WaveHost waves(engine.get()); // drawn-wave tables, the same way

    // Projects live in numbered slot folders; start with a new project (the
    // starter kit in slots 00-04, instruments 00-04 playing it).
    std::filesystem::path projectsDir = opts.projectsDir;
    if (projectsDir.empty()) {
        const std::filesystem::path& data = dataFolder();
        projectsDir = data.empty() ? std::filesystem::path("projects") : data / "projects";
    }
    const std::filesystem::path samplesDir = opts.samplesDir.empty() ? platform::homeDir() : std::filesystem::path(opts.samplesDir);
    app::ProjectSession session(doc, library, projectsDir, kSampleRate, samplesDir);
    // BOUNCE (decision 0063): bounces/ beside projects/ in the data folder (with --projects DIR: DIR/bounces).
    session.setBounceRoot(opts.projectsDir.empty() ? projectsDir.parent_path() / "bounces" : projectsDir / "bounces");
    session.newProject();
    session.setAutosaveInterval(sessionSettings.autosaveSeconds);
    session.setDemoFolder(platform::appDir() / "demos"); // M5.3: copied beside the app by the build
    std::printf("  demos: %d in %s\n", session.demoCount(), platform::pathText(platform::appDir() / "demos").c_str());
    std::printf("  projects: %s\n", platform::pathText(projectsDir).c_str());
    const ui::Recovery recovery = session.recovery();
    if (recovery.available) {
        std::printf("  recovery: unsaved work from %s (%s)\n", recovery.when.c_str(),
                    recovery.slot >= 0 ? ("slot " + std::to_string(recovery.slot)).c_str() : "never saved");
        if (opts.recover) {
            const ui::StoreResult r = session.recover();
            std::printf("  recover: %s, tempo %u\n", r.message.c_str(), static_cast<unsigned>(doc.song().project.tempo));
        }
    }
    if (opts.openSlot >= 0) {
        const ui::StoreResult loaded = session.load(opts.openSlot);
        std::printf("  open slot %d: %s\n", opts.openSlot, loaded.message.c_str());
        if (!loaded.ok) {
            return 1;
        }
    }

    AudioUser audioUser;
    audioUser.engine = engine.get();
    if (!opts.capturePath.empty()) {
        audioUser.capture.assign(static_cast<std::size_t>(std::max(0.0, opts.captureSeconds) * kSampleRate) * 2, 0.0f);
    }

    // The audio device, opened from the settings; the Settings screen reopens it.
    std::unique_ptr<platform::AudioDevice> audio;
    auto openAudio = [&](const platform::AudioConfig& config, std::string& why) {
        audio.reset(); // the old device stops before the new one starts
        audioUser.clock.clear(); // and its clock with it: MIDI clock in waits for the new one
        audio = platform::AudioDevice::create(config, &renderAudio, &audioUser, why);
        if (audio) {
            const auto s = audio->stats();
            std::printf("  audio: %s, %d Hz, device %d Hz, buffer %d frames\n", s.deviceName.c_str(), s.sampleRate,
                        s.deviceSampleRate, s.deviceBufferFrames);
        } else {
            std::printf("  audio unavailable (%s): continuing silently\n", why.c_str());
        }
        return audio != nullptr;
    };
    if (opts.audio) {
        platform::AudioConfig audioConfig;
        audioConfig.sampleRate = kSampleRate;
        audioConfig.bufferFrames = sessionSettings.bufferFrames;
        audioConfig.deviceName = sessionSettings.audioDevice;
        openAudio(audioConfig, error);
    }
    if (opts.tone) {
        engine->post({engine::Command::Type::ToneOn});
    }

    // MIDI (M4.2, M4.3): ports from the settings. A frame is heard about one device buffer after
    // its callback; the settings keep the latency up to date.
    app::MidiSync midi(*engine, audioUser.clock, kSampleRate, 0);
    ui::Framebuffer fb;
    ui::Framebuffer shot; // the frame a screenshot captured, until SAVE or COPY
    ui::Palette palette = ui::builtInPalette(sessionSettings.palette);

    app::AppSettings::Hooks hooks;
    if (opts.audio) {
        hooks.reopenAudio = openAudio;
    }
    hooks.audioInUse = [&] {
        ui::AudioInUse use;
        if (audio) {
            const platform::AudioStats s = audio->stats();
            use.open = true;
            use.device = s.deviceName;
            use.bufferFrames = s.deviceBufferFrames;
            use.sampleRate = s.deviceSampleRate; // the buffer's frames are at the device's rate
        }
        return use;
    };
    if (!replaying) {
        hooks.reopenInput = [&](const platform::InputConfig& config, std::string& why) {
            std::vector<std::string> warnings;
            auto next = platform::Input::create(config, why, warnings);
            for (const std::string& w : warnings) {
                std::printf("  input warning: %s\n", w.c_str());
            }
            if (!next) {
                return false;
            }
            input = std::move(next);
            return true;
        };
        hooks.takeKeyPress = [&] { return input ? input->takeKeyPress() : std::string(); };
    }
    hooks.window = window.get();
    hooks.palette = &palette;
    hooks.session = &session;
    hooks.midi = &midi;
    hooks.sampleRate = kSampleRate;
    // Exports (decision 0049): APP FOLDER is exports/ beside projects/ in the data folder
    // (with --projects DIR: DIR/exports, as before).
    const std::filesystem::path appExports =
        opts.projectsDir.empty() ? projectsDir.parent_path() / "exports" : projectsDir / "exports";
    hooks.exportRoot = [appExports](const ui::Settings& s) {
        return app::exportRootFor(s, appExports, [](platform::UserFolder f) { return platform::userFolder(f); });
    };
    app::AppSettings appSettings(settingsFile, fileSettings, sessionSettings, std::move(hooks));
    {
        std::vector<std::string> log;
        appSettings.start(log);
        for (const std::string& line : log) {
            std::printf("  %s\n", line.c_str());
        }
    }
    std::printf("  exports: %s\n", platform::pathText(session.exportRoot()).c_str());
    ui::PadGrammar grammar;
    ui::AppShell shell;
    shell.setScreen(opts.screen == StartScreen::Song ? ui::AppShell::Song : ui::AppShell::Phrase);
    if (session.recovery().available) {
        shell.setScreen(ui::AppShell::Project); // the recovery prompt: RECOVER, or B+A to throw it away
        shell.projectScreen().focusRecovery();
    }
    EngineTransport transport(*engine);
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, &library, &session, &appSettings};
    engine::ScopeFrame scope;
    bool haveScope = false;
    ui::InputLog recording;
    std::size_t knownPads = input ? input->gamepadNames().size() : 0;
    int exitCode = 0;

    // Fixed 60 Hz UI (DESIGN.md §2.1): one input sample, one update, one frame.
    constexpr std::uint64_t kFrameNs = 1'000'000'000ull / 60;
    std::uint64_t nextFrame = platform::nowNs();
    long frames = 0;
    app::QuitChord quitChord;

    for (;;) {
        const platform::WindowEvents events = window->pollEvents();
        if (events.quitRequested) {
            break;
        }
        if (events.fullscreenToggled) {
            appSettings.followWindow(window->isFullscreen());
        }
        if (replaying && static_cast<std::uint32_t>(frames) >= replay.length() && opts.maxFrames < 0) {
            break;
        }
        if (!audio) {
            engine->idle(); // no device to run it: keep its queues drained
        }
        bool capturedKeys = false; // KEYS was taking key presses as this frame began

        PadBits held = 0;
        bool sharePressed = false;
        if (replaying) {
            held = replay.at(static_cast<std::uint32_t>(frames));
        } else {
            held = input->poll();
            sharePressed = input->takeSharePress();
            const auto pads = input->gamepadNames();
            if (pads.size() != knownPads) {
                knownPads = pads.size();
                printGamepads(pads);
            }
            if (quitChord.update(held)) { // no window to close on a handheld (decision 0071)
                std::printf("  quit: L + R + SELECT + START held\n");
                break;
            }
        }
        if (!opts.recordPath.empty()) {
            recording.record(held);
        }

        // Telemetry snapshot for this frame (DESIGN.md §5.2).
        for (int t = 0; t < engine::model::kTrackCount; ++t) {
            const engine::TrackPosition p = engine->playPosition(t);
            ui::TrackTelemetry& tt = telemetry.tracks[static_cast<std::size_t>(t)];
            tt.playing = p.playing;
            tt.songRow = p.songRow;
            tt.chainStep = p.chainStep;
            tt.phraseStep = p.phraseStep;
            tt.phrase = p.phrase;
            tt.note = engine->soundingNote(t);
            tt.table = p.table;
            tt.chain = p.chain;
            tt.tableRow = p.tableRow;
            tt.queued = p.queued;
            tt.queuedAtPhrase = p.queuedAtPhrase;
        }
        telemetry.mode = engine->playMode();
        telemetry.rack.valid = true;
        telemetry.mixer.valid = true;
        telemetry.mixer.limiterDb = engine->limiterReductionDb();
        telemetry.sync.clockOut = midi.midiOutOpen() && appSettings.settings().clockOut;
        telemetry.sync.clockIn = midi.clockInOpen();
        telemetry.sync.externalBpm = engine->externalBpm();
        for (int s = 0; s < engine::model::kMixerSlots; ++s) {
            for (int q = 0; q < engine::model::kRackParams; ++q) {
                telemetry.mixer.values[static_cast<std::size_t>(s)][static_cast<std::size_t>(q)] = engine->liveMixerParam(s, q);
            }
        }
        for (int t = 0; t < engine::model::kTrackCount; ++t) {
            telemetry.tracks[static_cast<std::size_t>(t)].peak = engine->takeTrackPeak(t);
        }
        for (int t = 0; t < engine::model::kTrackCount; ++t) {
            for (int s = 0; s <= engine::model::kRackSlots; ++s) {
                for (int q = 0; q < engine::model::kRackParams; ++q) {
                    telemetry.rack.values[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)][static_cast<std::size_t>(q)] =
                        engine->liveRackParam(t, s, q);
                }
            }
        }
        telemetry.audio = ui::AudioView{};
        if (audio) {
            while (engine->popScope(scope)) {
                haveScope = true;
            }
            const engine::Levels levels = engine->takeLevels();
            const platform::AudioStats s = audio->stats();
            telemetry.audio.live = true;
            telemetry.audio.peakLeft = levels.peakLeft;
            telemetry.audio.peakRight = levels.peakRight;
            if (haveScope) {
                telemetry.audio.scope = scope.samples;
            }
            telemetry.audio.cpuPercent = static_cast<int>(s.cpuLoad * 100.0f + 0.5f);
            telemetry.audio.bufferFrames = s.deviceBufferFrames;
            telemetry.audio.xruns = s.xruns;
            telemetry.audio.rtAllocations = engine::rt::allocationsInRealtime();
        }

        if (opts.screen == StartScreen::Layout) {
            ui::drawLayoutTestScreen(fb);
        } else {
            capturedKeys = shell.capturingKeys(); // before the input: the press that ends KEYS is KEYS's
            shell.update(grammar.update(held), held, ctx);
            // The screenshot menu's choice (decision 0058), for the panel to show this frame.
            switch (shell.takeShotChoice()) {
            case ui::AppShell::ShotChoice::Save: {
                // Into screenshots/ in the app's data folder, never over an old one.
                const std::filesystem::path& data = dataFolder();
                const std::filesystem::path folder = (data.empty() ? std::filesystem::path(".") : data) / "screenshots";
                std::error_code ec;
                std::filesystem::create_directories(folder, ec);
                std::string why;
                const std::filesystem::path path = app::nextScreenshotPath(folder, &why);
                if (path.empty() && !why.empty()) {
                    std::printf("  screenshot: cannot use %s: %s\n", platform::pathText(folder).c_str(), why.c_str());
                    shell.shotDone("FAILED");
                } else if (path.empty()) {
                    std::printf("  screenshot: all 999 names in %s are used\n", platform::pathText(folder).c_str());
                    shell.shotDone("FULL");
                } else if (saveScreenshot(path, shot, palette, 4)) {
                    const std::string stem = platform::pathText(path.stem()); // screenshot-004
                    shell.shotDone("SAVED", "#" + stem.substr(stem.size() - 3));
                } else {
                    shell.shotDone("FAILED");
                }
                break;
            }
            case ui::AppShell::ShotChoice::Copy: {
                const bool ok = window->copyImageToClipboard(ui::encodePng(shot, palette, 4), ui::encodeBmp(shot, palette, 4));
                std::printf("  screenshot %s\n", ok ? "copied to the clipboard" : "NOT copied to the clipboard");
                shell.shotDone(ok ? "COPIED" : "FAILED");
                break;
            }
            case ui::AppShell::ShotChoice::None: break;
            }
            session.sync();    // sample audio follows the slot names (imports, undo)
            racks.sync(doc.song()); // rack effects follow the slot types
            racks.collect();
            waves.sync(doc.song()); // drawn-wave tables follow the waves' points
            waves.collect();
            doc.flush();       // send this frame's edits to the engine
            library.collect(); // free samples the engine handed back
            shell.draw(fb, ctx);
        }
        window->present(fb.pixels(), palette.argb);

        if (frames == 0 && !opts.screenshotPath.empty() &&
            !saveScreenshot(opts.screenshotPath, fb, palette, opts.screenshotScale)) {
            exitCode = 1;
        }
        // Screenshots (decision 0058): SELECT+B+A, a gamepad's Share button or F12 capture the
        // frame just shown, before the SAVE / COPY menu is drawn over it.
        const bool shotAsked = shell.takeShotRequest() || events.screenshotRequested || sharePressed;
        if (shotAsked && !shell.shotMenuOpen() && !capturedKeys && !shell.capturingKeys() && opts.screen != StartScreen::Layout) {
            shot = fb;
            shell.openShotMenu();
        }

        // Autosave (M4.5): fast replays keep time in frames, so tests do not depend on the machine.
        session.autosave(replaying && !opts.realtime ? static_cast<std::uint64_t>(frames + 1) * kFrameNs : platform::nowNs());
        if (opts.crashAtFrame >= 0 && frames >= opts.crashAtFrame) {
            std::printf("  crashing on purpose at frame %ld\n", frames);
            std::fflush(stdout);
            std::_Exit(3); // no destructors, no clean-up: what a crash or a kill leaves behind
        }

        ++frames;
        if (opts.maxFrames >= 0 && frames >= opts.maxFrames) {
            break;
        }

        // Replays run as fast as possible unless --realtime: timing is in frames, not seconds.
        if (!replaying || opts.realtime) {
            nextFrame += kFrameNs;
            const std::uint64_t now = platform::nowNs();
            if (now < nextFrame) {
                platform::sleepNs(nextFrame - now);
            } else if (now - nextFrame > kFrameNs) {
                nextFrame = now; // fell more than a frame behind: resync instead of catching up
            }
        }
    }

    if (!opts.finalShotPath.empty() && !saveScreenshot(opts.finalShotPath, fb, palette, opts.screenshotScale)) {
        exitCode = 1;
    }
    if (!opts.recordPath.empty()) {
        const std::string text = recording.serialize();
        const bool ok = writeFile(opts.recordPath, text.data(), text.size());
        std::printf("  recording %s: %s (%u frames)\n", ok ? "saved" : "FAILED", opts.recordPath.c_str(),
                    static_cast<unsigned>(recording.length()));
        exitCode = ok ? exitCode : 1;
    }
    if (audio) {
        const platform::AudioStats s = audio->stats();
        audio.reset(); // stop the device before reporting
        std::printf("  audio: %llu callbacks, %llu frames (%.1f s), xruns %u, cpu avg %.1f%% max %.1f%%, "
                    "real-time allocations %u\n",
                    static_cast<unsigned long long>(s.callbacks), static_cast<unsigned long long>(s.framesRendered),
                    static_cast<double>(s.framesRendered) / kSampleRate, s.xruns, s.cpuLoad * 100.0,
                    s.cpuLoadMax * 100.0, engine::rt::allocationsInRealtime());
        if (engine::rt::allocationsInRealtime() != 0) {
            exitCode = 1; // a real-time allocation is a bug (PLAN.md §5.2)
        }
    }
    if (!opts.capturePath.empty()) {
        const bool full = audioUser.captured == audioUser.capture.size() && !audioUser.capture.empty();
        const std::vector<std::uint8_t> wav = engine::io::encodeWavFloat(
            std::span<const float>(audioUser.capture.data(), audioUser.captured), 2, kSampleRate);
        const bool ok = writeFile(opts.capturePath, reinterpret_cast<const char*>(wav.data()), wav.size());
        std::printf("  capture %s: %s (%.2f s%s)\n", ok ? "saved" : "FAILED", opts.capturePath.c_str(),
                    static_cast<double>(audioUser.captured / 2) / kSampleRate, full ? "" : ", SHORT: playback did not last long enough");
        exitCode = ok && full ? exitCode : 1;
    }
    if (session.exportStatus().running) {
        std::printf("  waiting for the export to finish\n");
    }
    session.waitForExport();
    session.finish(); // unsaved work stays for the next run; otherwise this run's autosave goes
    if (midi.sent() > 0 || midi.received() > 0 || midi.midiOutOpen() || midi.clockInOpen()) {
        std::printf("  midi: %llu message(s) sent, %llu clock message(s) received\n", static_cast<unsigned long long>(midi.sent()),
                    static_cast<unsigned long long>(midi.received()));
    }
    std::printf("  edits: %llu\n", static_cast<unsigned long long>(doc.editsMade()));
    std::printf("  exited cleanly after %ld frame(s)\n", frames);
    return exitCode;
}
