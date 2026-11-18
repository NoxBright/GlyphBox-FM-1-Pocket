// Tracker entry point.
// M0.4: shows a static mock screen (Phrase, Song, or the layout test) at a fixed 60 Hz.
//
// Options:
//   --screen NAME       phrase (default), song or layout
//   --scale N           start at N x scale (default: largest that fits the display)
//   --fullscreen        start in borderless fullscreen (toggle any time: F11 or Alt+Enter)
//   --no-vsync          disable vsync
//   --frames N          quit after N frames (used by tests)
//   --screenshot FILE   save the first frame as a PNG
//   --shot-scale N      pixel scale for --screenshot (default 1)
// Keys: F12 saves screenshot-NNN.png (4x) in the current folder.
#include "tracker/engine/version.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/platform/window.hpp"
#include "tracker/ui/framebuffer.hpp"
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
#include <string>
#include <vector>

namespace {

enum class Screen { Phrase, Song, Layout };

struct Options {
    tracker::platform::WindowConfig window;
    Screen screen = Screen::Phrase;
    long maxFrames = -1; // -1 = run until the window is closed
    std::string screenshotPath;
    int screenshotScale = 1;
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
        } else if (std::strcmp(a, "--shot-scale") == 0 && hasValue) {
            out.screenshotScale = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--screen") == 0 && hasValue) {
            const char* name = argv[++i];
            if (std::strcmp(name, "phrase") == 0) {
                out.screen = Screen::Phrase;
            } else if (std::strcmp(name, "song") == 0) {
                out.screen = Screen::Song;
            } else if (std::strcmp(name, "layout") == 0) {
                out.screen = Screen::Layout;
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

bool writeFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes)
{
    if (bytes.empty()) {
        return false;
    }
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(f);
}

bool saveScreenshot(const std::filesystem::path& path, const tracker::ui::Framebuffer& fb,
                    const tracker::ui::Palette& palette, int scale)
{
    const bool ok = writeFile(path, tracker::ui::encodePng(fb, palette, scale));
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

void drawScreen(Screen screen, tracker::ui::Framebuffer& fb)
{
    switch (screen) {
    case Screen::Phrase:
        tracker::ui::drawMockPhraseScreen(fb);
        break;
    case Screen::Song:
        tracker::ui::drawMockSongScreen(fb);
        break;
    case Screen::Layout:
        tracker::ui::drawLayoutTestScreen(fb);
        break;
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

    tracker::ui::Framebuffer fb;
    const tracker::ui::Palette palette = tracker::ui::defaultPalette();
    int exitCode = 0;

    // Fixed 60 Hz UI (DESIGN.md §2.1): draw and present once per 1/60 s.
    constexpr std::uint64_t kFrameNs = 1'000'000'000ull / 60;
    std::uint64_t nextFrame = tracker::platform::nowNs();
    long frames = 0;

    for (;;) {
        const tracker::platform::WindowEvents events = window->pollEvents();
        if (events.quitRequested) {
            break;
        }

        drawScreen(opts.screen, fb);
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

        nextFrame += kFrameNs;
        const std::uint64_t now = tracker::platform::nowNs();
        if (now < nextFrame) {
            tracker::platform::sleepNs(nextFrame - now);
        } else if (now - nextFrame > kFrameNs) {
            nextFrame = now; // fell more than a frame behind: resync instead of catching up
        }
    }

    std::printf("  exited cleanly after %ld frame(s)\n", frames);
    return exitCode;
}
