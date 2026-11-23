#include "tracker/platform/platform.hpp"

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED // Glyph-Box owns main(); SDL must not replace it
#include <SDL3/SDL_main.h>

#include <system_error>
#include <vector>

namespace tracker::platform {

Runtime::Runtime()
{
    SDL_SetMainReady();
    SDL_SetAppMetadata("Glyph-Box", nullptr, "io.github.noxbright.glyph-box");
    if (!SDL_Init(SDL_INIT_EVENTS)) {
        error_ = SDL_GetError();
        return;
    }
    ok_ = true;
}

Runtime::~Runtime()
{
    if (ok_) {
        SDL_Quit();
    }
}

std::string sdlVersion()
{
    const int v = SDL_GetVersion();
    return std::to_string(SDL_VERSIONNUM_MAJOR(v)) + "." +
           std::to_string(SDL_VERSIONNUM_MINOR(v)) + "." +
           std::to_string(SDL_VERSIONNUM_MICRO(v));
}

namespace {

// Moves each item of `from` into `to` unless `to` already has one of that name; folders on
// both sides are merged the same way. `from` is removed once empty. True if anything moved.
bool mergeInto(const std::filesystem::path& from, const std::filesystem::path& to)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> items; // listed first, then moved, without exceptions
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        items.push_back(it->path());
    }
    bool moved = false;
    for (const fs::path& item : items) {
        const fs::path dest = to / item.filename();
        std::error_code one;
        if (!fs::exists(dest, one)) {
            fs::rename(item, dest, one);
            if (!one) {
                moved = true;
                continue;
            }
            // A folder Windows won't rename (one shown in Explorer, say) can often still be
            // emptied: make it on the new side and move what is inside. A locked file stays.
            if (!fs::is_directory(item, one) || !fs::create_directory(dest, one)) {
                continue;
            }
        }
        if (fs::is_directory(item, one) && fs::is_directory(dest, one)) {
            moved = mergeInto(item, dest) || moved;
        } // a file on both sides: the new one wins and the old one stays where it is
    }
    if (fs::is_empty(from, ec) && !ec) {
        fs::remove(from, ec);
    }
    return moved;
}

} // namespace

bool adoptDataFolder(const std::filesystem::path& from, const std::filesystem::path& to)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (from.empty() || to.empty() || !fs::is_directory(from, ec) || fs::equivalent(from, to, ec)) {
        return false;
    }
    fs::create_directories(to, ec);
    return fs::is_directory(to, ec) && mergeInto(from, to);
}

std::filesystem::path userDataDir()
{
    char* path = SDL_GetPrefPath("NoxBright", "Glyph-Box");
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    std::filesystem::path out(std::u8string(utf8.begin(), utf8.end())); // SDL paths are UTF-8
    SDL_free(path);
    // The working name's folder sits beside it: <org>/Tracker next to <org>/Glyph-Box.
    const std::filesystem::path dir = out.has_filename() ? out : out.parent_path();
    adoptDataFolder(dir.parent_path() / "Tracker", dir);
    return out;
}

std::filesystem::path appDir()
{
    const char* path = SDL_GetBasePath(); // owned by SDL
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::filesystem::path homeDir()
{
    const char* path = SDL_GetUserFolder(SDL_FOLDER_HOME); // owned by SDL
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::uint64_t nowNs() noexcept { return SDL_GetTicksNS(); }

void sleepNs(std::uint64_t ns) noexcept { SDL_DelayPrecise(ns); }

} // namespace tracker::platform
