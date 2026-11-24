#include "screenshots.hpp"

#include <cstdio>
#include <system_error>

namespace tracker::app {

std::filesystem::path nextScreenshotPath(const std::filesystem::path& folder)
{
    char name[32];
    for (int n = 1; n <= 999; ++n) {
        std::snprintf(name, sizeof(name), "screenshot-%03d.png", n);
        const std::filesystem::path path = folder / name;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) && !ec) {
            return path;
        }
    }
    return {};
}

} // namespace tracker::app
