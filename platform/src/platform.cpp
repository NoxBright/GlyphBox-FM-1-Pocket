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

std::uint64_t nowNs() noexcept { return SDL_GetTicksNS(); }

void sleepNs(std::uint64_t ns) noexcept { SDL_DelayPrecise(ns); }

} // namespace tracker::platform
