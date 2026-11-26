#pragma once

// The application window: shows a small indexed framebuffer scaled by a whole
// number, letterboxed, with nearest-neighbour sampling (DESIGN.md §2.1).
// Plain C++ types only: no SDL type may appear here.

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace tracker::platform {

struct WindowConfig {
    std::string title = "GlyphBox";
    int logicalWidth = 320;
    int logicalHeight = 180;
    int scale = 0;           // initial whole-number scale; 0 = largest that fits the display
    bool fullscreen = false; // start in borderless fullscreen
    bool vsync = true;
    // The window's icon (title bar, taskbar, dock), RGBA row by row: a 32x32 image and a
    // 16x16 one for small places. Empty: the system's default.
    std::span<const std::uint8_t> icon32;
    std::span<const std::uint8_t> icon16;
};

// What happened since the last poll. Window-level shortcuts (fullscreen toggle)
// are handled inside the window; game input arrives with the virtual pad (M0.5).
struct WindowEvents {
    bool quitRequested = false;
    bool screenshotRequested = false; // F12
    bool fullscreenToggled = false;   // F11 or Alt+Enter
};

class Window {
public:
    // Returns nullptr and fills `error` on failure. Requires a live Runtime.
    static std::unique_ptr<Window> create(const WindowConfig& config, std::string& error);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    WindowEvents pollEvents();

    // `indices` is logicalWidth * logicalHeight palette indices, row-major.
    // `paletteArgb` maps each index to 0xAARRGGBB.
    void present(std::span<const std::uint8_t> indices, std::span<const std::uint32_t, 256> paletteArgb);

    // Puts a picture on the system clipboard (decision 0058), as PNG (what macOS and Linux
    // programs paste) and as BMP (a DIB on Windows, what every Windows program pastes).
    bool copyImageToClipboard(std::vector<std::uint8_t> png, std::vector<std::uint8_t> bmp);

    void setFullscreen(bool on);
    // Resizes the window to a whole-number scale (M4.6); 0 = the largest that fits the display.
    // Leaves fullscreen first.
    void setScale(int scale);
    // The largest whole-number scale that fits the display the window is on.
    int maxScale() const;
    bool isFullscreen() const;
    int pixelScale() const;          // current whole-number scale in real pixels
    bool vsyncActive() const;
    std::string rendererName() const;

private:
    struct Impl;
    explicit Window(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// Largest whole-number scale at which a logicalW x logicalH image fits inside
// availW x availH. Never less than 1. Pure function, used for the initial size.
int bestIntegerScale(int availW, int availH, int logicalW, int logicalH) noexcept;

} // namespace tracker::platform
