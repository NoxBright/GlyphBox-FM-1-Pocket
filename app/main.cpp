// Tracker entry point.
// M0.5: the mock screens respond to a controller or keyboard through the
// virtual pad and its grammar. Input can be recorded and replayed.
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
// Keys: F12 saves screenshot-NNN.png (4x). Default pad keys: arrows, X = A, Z = B,
// A = L, S = R, Shift = SELECT, Return/Space = START.
#include "tracker/engine/version.hpp"
#include "tracker/platform/input.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/platform/window.hpp"
#include "tracker/ui/demo_shell.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/input_log.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/palette.hpp"
#include "tracker/ui/png.hpp"
#include "tracker/ui/test_screen.hpp"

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
};

bool parseOptions(int argc, char** argv, Options& out)
{
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (std::strcmp(a, "--scale") == 0 && hasValue) {
            out.window.scale = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--frames") == 0 && hasValue) {
            out.maxFrames = std::atol(argv[++i]);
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
        } else if (std::strcmp(a, "--fullscreen") == 0) {
            out.window.fullscreen = true;
        } else if (std::strcmp(a, "--no-vsync") == 0) {
            out.window.vsync = false;
        } else {
            std::fprintf(stderr, "unknown option: %s\n", a);
            return false;
        }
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
    const bool ok = !png.empty() && writeFile(path, png.data(), png.size());
    std::printf("  screenshot %s: %s\n", ok ? "saved" : "FAILED", path.string().c_str());
    return ok;
}

std::filesystem::path nextScreenshotName()
{
    char name[32];
    for (int n = 1; n < 1000; ++n) {
        std::snprintf(name, sizeof(name), "screenshot-%03d.png", n);
        if (!std::filesystem::exists(name)) {
            break;
        }
    }
    return name;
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

} // namespace

int main(int argc, char** argv)
{
    Options opts;
    if (!parseOptions(argc, argv, opts)) {
        return 2;
    }

    const std::string version(tracker::engine::versionString());
    std::printf("Tracker %s (SDL %s)\n", version.c_str(), tracker::platform::sdlVersion().c_str());

    tracker::platform::Runtime runtime;
    if (!runtime.ok()) {
        std::fprintf(stderr, "SDL init failed: %s\n", runtime.error().c_str());
        return 1;
    }

    opts.window.title = "Tracker " + version;
    opts.window.logicalWidth = tracker::ui::layout::kScreenW;
    opts.window.logicalHeight = tracker::ui::layout::kScreenH;

    std::string error;
    auto window = tracker::platform::Window::create(opts.window, error);
    if (!window) {
        std::fprintf(stderr, "window: %s\n", error.c_str());
        return 1;
    }
    std::printf("  renderer %s, vsync %s, scale %dx\n", window->rendererName().c_str(),
                window->vsyncActive() ? "on" : "off", window->pixelScale());

    // Input: a log when replaying, otherwise the real devices.
    tracker::ui::InputLog replay;
    const bool replaying = !opts.replayPath.empty();
    std::unique_ptr<tracker::platform::Input> input;
    if (replaying) {
        std::string text;
        if (!readFile(opts.replayPath, text) || !tracker::ui::InputLog::parse(text, replay, error)) {
            std::fprintf(stderr, "replay %s: %s\n", opts.replayPath.c_str(),
                         error.empty() ? "cannot read file" : error.c_str());
            return 1;
        }
        std::printf("  replaying %s (%u frames)\n", opts.replayPath.c_str(), static_cast<unsigned>(replay.length()));
    } else {
        std::vector<std::string> warnings;
        input = tracker::platform::Input::create(tracker::platform::defaultInputConfig(), error, warnings);
        if (!input) {
            std::fprintf(stderr, "input: %s\n", error.c_str());
            return 1;
        }
        for (const std::string& w : warnings) {
            std::printf("  input warning: %s\n", w.c_str());
        }
        printGamepads(input->gamepadNames());
    }

    tracker::ui::Framebuffer fb;
    const tracker::ui::Palette palette = tracker::ui::defaultPalette();
    tracker::ui::PadGrammar grammar;
    tracker::ui::DemoShell shell;
    shell.setScreen(opts.screen == StartScreen::Song ? tracker::ui::DemoShell::Song : tracker::ui::DemoShell::Phrase);
    tracker::ui::InputLog recording;
    std::size_t knownPads = input ? input->gamepadNames().size() : 0;
    int exitCode = 0;

    // Fixed 60 Hz UI (DESIGN.md §2.1): one input sample, one update, one frame.
    constexpr std::uint64_t kFrameNs = 1'000'000'000ull / 60;
    std::uint64_t nextFrame = tracker::platform::nowNs();
    long frames = 0;

    for (;;) {
        const tracker::platform::WindowEvents events = window->pollEvents();
        if (events.quitRequested) {
            break;
        }
        if (replaying && static_cast<std::uint32_t>(frames) >= replay.length() && opts.maxFrames < 0) {
            break;
        }

        tracker::PadBits held = 0;
        if (replaying) {
            held = replay.at(static_cast<std::uint32_t>(frames));
        } else {
            held = input->poll();
            const auto pads = input->gamepadNames();
            if (pads.size() != knownPads) {
                knownPads = pads.size();
                printGamepads(pads);
            }
        }
        if (!opts.recordPath.empty()) {
            recording.record(held);
        }

        if (opts.screen == StartScreen::Layout) {
            tracker::ui::drawLayoutTestScreen(fb);
        } else {
            shell.update(grammar.update(held), held);
            shell.draw(fb);
        }
        window->present(fb.pixels(), palette.argb);

        if (frames == 0 && !opts.screenshotPath.empty() &&
            !saveScreenshot(opts.screenshotPath, fb, palette, opts.screenshotScale)) {
            exitCode = 1;
        }
        if (events.screenshotRequested) {
            saveScreenshot(nextScreenshotName(), fb, palette, 4);
        }

        ++frames;
        if (opts.maxFrames >= 0 && frames >= opts.maxFrames) {
            break;
        }

        // Replays run as fast as possible: timing is in frames, not seconds.
        if (!replaying) {
            nextFrame += kFrameNs;
            const std::uint64_t now = tracker::platform::nowNs();
            if (now < nextFrame) {
                tracker::platform::sleepNs(nextFrame - now);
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

    std::printf("  exited cleanly after %ld frame(s)\n", frames);
    return exitCode;
}
