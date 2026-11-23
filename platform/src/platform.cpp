#include "tracker/platform/platform.hpp"

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED // Tracker owns main(); SDL must not replace it
#include <SDL3/SDL_main.h>

namespace tracker::platform {

Runtime::Runtime()
{
    SDL_SetMainReady();
    SDL_SetAppMetadata("Tracker", nullptr, "tracker");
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

std::filesystem::path userDataDir()
{
    char* path = SDL_GetPrefPath("NoxBright", "Tracker");
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    std::filesystem::path out(std::u8string(utf8.begin(), utf8.end())); // SDL paths are UTF-8
    SDL_free(path);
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
