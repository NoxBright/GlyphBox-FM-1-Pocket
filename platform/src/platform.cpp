#include "tracker/platform/platform.hpp"

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED // Tracker owns main(); SDL must not replace it
#include <SDL3/SDL_main.h>

namespace tracker::platform {

std::string sdlVersion()
{
    const int v = SDL_GetVersion();
    return std::to_string(SDL_VERSIONNUM_MAJOR(v)) + "." +
           std::to_string(SDL_VERSIONNUM_MINOR(v)) + "." +
           std::to_string(SDL_VERSIONNUM_MICRO(v));
}

bool smokeTest(std::string& error)
{
    // Tracker defines its own main(); tell SDL it does not need SDL_main.
    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_EVENTS)) {
        error = SDL_GetError();
        return false;
    }
    SDL_Quit();
    return true;
}

} // namespace tracker::platform
