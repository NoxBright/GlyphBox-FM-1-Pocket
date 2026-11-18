// Tracker entry point. Placeholder for M0.2: proves every layer links.
// The window and main loop arrive in M0.3.
#include "tracker/engine/version.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/ui/ui.hpp"

#include <cstdio>
#include <string>

int main()
{
    std::printf("Tracker %.*s\n",
                static_cast<int>(tracker::engine::versionString().size()),
                tracker::engine::versionString().data());
    std::printf("  SDL %s\n", tracker::platform::sdlVersion().c_str());
    std::printf("  %.*s\n",
                static_cast<int>(tracker::ui::describe().size()),
                tracker::ui::describe().data());

    std::string error;
    if (!tracker::platform::smokeTest(error)) {
        std::fprintf(stderr, "SDL init failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("  SDL init/quit OK\n");
    return 0;
}
