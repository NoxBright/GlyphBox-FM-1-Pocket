#include "tracker/platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <dwmapi.h>
#include <windows.h>
#endif

namespace tracker::platform {

namespace {

// Windows 11 rounds window corners, which clips the corner pixels of the image.
// Ask the compositor for square corners. No effect on other systems.
void requestSquareCorners([[maybe_unused]] SDL_Window* window)
{
#if defined(_WIN32)
    auto hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (hwnd) {
        const DWM_WINDOW_CORNER_PREFERENCE pref = DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
    }
#endif
}

} // namespace

int bestIntegerScale(int availW, int availH, int logicalW, int logicalH) noexcept
{
    if (logicalW <= 0 || logicalH <= 0) {
        return 1;
    }
    return std::max(1, std::min(availW / logicalW, availH / logicalH));
}

struct Window::Impl {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    int logicalW = 0;
    int logicalH = 0;
    bool vsync = false;
    bool videoInitialised = false;
    bool console = false; // KMS/DRM (a handheld, decision 0071): the screen is the window

    ~Impl()
    {
        if (texture) SDL_DestroyTexture(texture);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
        if (videoInitialised) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
};

namespace {

// What COPY put on the clipboard (decision 0058). macOS, X11 and Wayland ask for it only when
// something pastes, through a callback that may come while SDL still runs after the window has
// gone, so it is kept for the whole process instead of in the window. Nothing clears the
// clipboard at exit either: by then another program may own it, and clearing would wipe
// whatever was copied there. (Windows takes its own copy when it is set.)
struct ClipboardImages {
    std::vector<std::uint8_t> png;
    std::vector<std::uint8_t> bmp;
};

ClipboardImages& clipboardImages()
{
    static auto* images = new ClipboardImages(); // never freed: the clipboard may ask until the end
    return *images;
}

// Initial whole-number scale: the largest that leaves room for the title bar
// and window border inside the display's usable area.
int initialScale(SDL_Window* window, int logicalW, int logicalH)
{
    SDL_Rect usable{0, 0, logicalW, logicalH};
    if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &usable)) {
        return 1;
    }
    const float density = std::max(1.0f, SDL_GetWindowPixelDensity(window));
    constexpr int kChromeW = 32; // window border allowance, in window units
    constexpr int kChromeH = 64; // title bar + border allowance, in window units
    const int availW = static_cast<int>(static_cast<float>(usable.w - kChromeW) * density);
    const int availH = static_cast<int>(static_cast<float>(usable.h - kChromeH) * density);
    return bestIntegerScale(availW, availH, logicalW, logicalH);
}

// Window size, in window units, that gives exactly `scale` real pixels per logical pixel.
void sizeForScale(SDL_Window* window, int logicalW, int logicalH, int scale)
{
    const float density = std::max(1.0f, SDL_GetWindowPixelDensity(window));
    const int w = static_cast<int>(std::ceil(static_cast<float>(logicalW * scale) / density));
    const int h = static_cast<int>(std::ceil(static_cast<float>(logicalH * scale) / density));
    SDL_SetWindowSize(window, w, h);
}

} // namespace

std::unique_ptr<Window> Window::create(const WindowConfig& config, std::string& error)
{
    auto impl = std::make_unique<Impl>();
    impl->logicalW = config.logicalWidth;
    impl->logicalH = config.logicalHeight;

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        error = std::string("video init: ") + SDL_GetError();
        return nullptr;
    }
    impl->videoInitialised = true;

    impl->window = SDL_CreateWindow(config.title.c_str(), config.logicalWidth, config.logicalHeight,
                                    SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!impl->window) {
        error = std::string("create window: ") + SDL_GetError();
        return nullptr;
    }
    requestSquareCorners(impl->window);
    // Straight to the screen, with no desktop: nothing to point at, and no window to be smaller
    // than the screen (decision 0071). SDL would otherwise draw its arrow over the picture.
    if (const char* driver = SDL_GetCurrentVideoDriver(); driver != nullptr && SDL_strcmp(driver, "kmsdrm") == 0) {
        impl->console = true;
        SDL_HideCursor();
    }
    if (config.icon32.size() == 32u * 32u * 4u) {
        // The icon, with the 16x16 as the image for small places (SDL picks per size).
        auto* data = const_cast<std::uint8_t*>(config.icon32.data()); // SDL only reads it
        if (SDL_Surface* icon = SDL_CreateSurfaceFrom(32, 32, SDL_PIXELFORMAT_RGBA32, data, 32 * 4)) {
            if (config.icon16.size() == 16u * 16u * 4u) {
                auto* data16 = const_cast<std::uint8_t*>(config.icon16.data());
                if (SDL_Surface* s = SDL_CreateSurfaceFrom(16, 16, SDL_PIXELFORMAT_RGBA32, data16, 16 * 4)) {
                    SDL_AddSurfaceAlternateImage(icon, s);
                    SDL_DestroySurface(s);
                }
            }
            SDL_SetWindowIcon(impl->window, icon);
            SDL_DestroySurface(icon);
        }
    }

    impl->renderer = SDL_CreateRenderer(impl->window, nullptr);
    if (!impl->renderer) {
        error = std::string("create renderer: ") + SDL_GetError();
        return nullptr;
    }
    impl->vsync = config.vsync && SDL_SetRenderVSync(impl->renderer, 1);

    impl->texture = SDL_CreateTexture(impl->renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                      config.logicalWidth, config.logicalHeight);
    if (!impl->texture) {
        error = std::string("create texture: ") + SDL_GetError();
        return nullptr;
    }
    SDL_SetTextureScaleMode(impl->texture, SDL_SCALEMODE_NEAREST);

    // Whole-number scaling with letterbox bars, handled by SDL on every resize.
    if (!SDL_SetRenderLogicalPresentation(impl->renderer, config.logicalWidth, config.logicalHeight,
                                          SDL_LOGICAL_PRESENTATION_INTEGER_SCALE)) {
        error = std::string("logical presentation: ") + SDL_GetError();
        return nullptr;
    }

    // A chosen scale is kept to what fits the display, as SCALE on the Settings screen is.
    const int fits = initialScale(impl->window, config.logicalWidth, config.logicalHeight);
    const int scale = config.scale > 0 ? std::min(config.scale, fits) : fits;
    sizeForScale(impl->window, config.logicalWidth, config.logicalHeight, scale);
    {
        const float density = std::max(1.0f, SDL_GetWindowPixelDensity(impl->window));
        SDL_SetWindowMinimumSize(impl->window,
                                 static_cast<int>(std::ceil(static_cast<float>(config.logicalWidth) / density)),
                                 static_cast<int>(std::ceil(static_cast<float>(config.logicalHeight) / density)));
    }
    SDL_SetWindowPosition(impl->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    if (config.fullscreen || impl->console) {
        SDL_SetWindowFullscreen(impl->window, true);
    }
    SDL_ShowWindow(impl->window);

    return std::unique_ptr<Window>(new Window(std::move(impl)));
}

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Window::~Window() = default;

WindowEvents Window::pollEvents()
{
    WindowEvents out;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            out.quitRequested = true;
            break;
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat) {
                const bool altEnter = e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT) != 0;
                if (e.key.key == SDLK_F11 || altEnter) {
                    setFullscreen(!isFullscreen());
                    out.fullscreenToggled = true;
                } else if (e.key.key == SDLK_F12) {
                    out.screenshotRequested = true;
                }
            }
            break;
        default:
            break;
        }
    }
    return out;
}

void Window::present(std::span<const std::uint8_t> indices, std::span<const std::uint32_t, 256> paletteArgb)
{
    const auto expected = static_cast<std::size_t>(impl_->logicalW) * static_cast<std::size_t>(impl_->logicalH);
    if (indices.size() < expected) {
        return;
    }

    void* pixels = nullptr;
    int pitch = 0;
    if (SDL_LockTexture(impl_->texture, nullptr, &pixels, &pitch)) {
        for (int y = 0; y < impl_->logicalH; ++y) {
            auto* row = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(pixels) +
                                                         static_cast<std::ptrdiff_t>(y) * pitch);
            const std::uint8_t* src = indices.data() + static_cast<std::size_t>(y) * impl_->logicalW;
            for (int x = 0; x < impl_->logicalW; ++x) {
                row[x] = paletteArgb[src[x]];
            }
        }
        SDL_UnlockTexture(impl_->texture);
    }

    // Letterbox bars use palette index 0 (Colour::Void).
    const std::uint32_t bar = paletteArgb[0];
    SDL_SetRenderDrawColor(impl_->renderer, static_cast<Uint8>(bar >> 16), static_cast<Uint8>(bar >> 8),
                           static_cast<Uint8>(bar), 255);
    SDL_RenderClear(impl_->renderer);
    SDL_RenderTexture(impl_->renderer, impl_->texture, nullptr, nullptr);
    SDL_RenderPresent(impl_->renderer);
}

void Window::setFullscreen(bool on) { SDL_SetWindowFullscreen(impl_->window, on || impl_->console); }

bool Window::copyImageToClipboard(std::vector<std::uint8_t> png, std::vector<std::uint8_t> bmp)
{
    if (png.empty() && bmp.empty()) {
        return false;
    }
    ClipboardImages& images = clipboardImages();
    images.png = std::move(png);
    images.bmp = std::move(bmp);
    const char* mimes[2];
    std::size_t count = 0;
#ifdef _WIN32
    // SDL's Windows clipboard puts only the first image type there: the DIB every Windows
    // program pastes. (PNG is there for the other systems.)
    if (!images.bmp.empty()) {
        mimes[count++] = "image/bmp";
    }
    if (!images.png.empty()) {
        mimes[count++] = "image/png";
    }
#else
    if (!images.png.empty()) {
        mimes[count++] = "image/png"; // first: the format most programs on macOS and Linux prefer
    }
    if (!images.bmp.empty()) {
        mimes[count++] = "image/bmp";
    }
#endif
    auto provide = [](void* userdata, const char* mime, size_t* size) -> const void* {
        const auto* held = static_cast<const ClipboardImages*>(userdata);
        const std::vector<std::uint8_t>& data = mime != nullptr && std::strcmp(mime, "image/png") == 0 ? held->png : held->bmp;
        *size = data.size();
        return data.empty() ? nullptr : data.data();
    };
    return SDL_SetClipboardData(provide, nullptr, &images, mimes, count);
}

void Window::setScale(int scale)
{
    if (isFullscreen()) {
        SDL_SetWindowFullscreen(impl_->window, false);
    }
    const int best = maxScale();
    const int s = scale > 0 ? std::min(scale, best) : best;
    sizeForScale(impl_->window, impl_->logicalW, impl_->logicalH, s);
    SDL_SetWindowPosition(impl_->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

int Window::maxScale() const { return initialScale(impl_->window, impl_->logicalW, impl_->logicalH); }

bool Window::isFullscreen() const { return (SDL_GetWindowFlags(impl_->window) & SDL_WINDOW_FULLSCREEN) != 0; }

int Window::pixelScale() const
{
    int w = 0;
    int h = 0;
    if (!SDL_GetCurrentRenderOutputSize(impl_->renderer, &w, &h)) {
        return 1;
    }
    return bestIntegerScale(w, h, impl_->logicalW, impl_->logicalH);
}

bool Window::vsyncActive() const { return impl_->vsync; }

std::string Window::rendererName() const
{
    const char* name = SDL_GetRendererName(impl_->renderer);
    return name ? name : "unknown";
}

} // namespace tracker::platform
