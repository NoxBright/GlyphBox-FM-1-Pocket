// Tracker entry point.
// M0.3: opens the window and shows the layout test screen at a fixed 60 Hz.
//
// Options:
//   --scale N      start at N x scale (default: largest that fits the display)
//   --fullscreen   start in borderless fullscreen (toggle any time: F11 or Alt+Enter)
//   --no-vsync     disable vsync
//   --frames N     quit after N frames (used by the smoke test)
#include "tracker/engine/version.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/platform/window.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/palette.hpp"
#include "tracker/ui/test_screen.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

struct Options {
    tracker::platform::WindowConfig window;
    long maxFrames = -1; // -1 = run until the window is closed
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

    // Fixed 60 Hz UI (DESIGN.md §2.1): draw and present once per 1/60 s.
    constexpr std::uint64_t kFrameNs = 1'000'000'000ull / 60;
    std::uint64_t nextFrame = tracker::platform::nowNs();
    long frames = 0;

    for (;;) {
        if (window->pollEvents().quitRequested) {
            break;
        }

        tracker::ui::drawLayoutTestScreen(fb);
        window->present(fb.pixels(), palette.argb);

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
    return 0;
}
