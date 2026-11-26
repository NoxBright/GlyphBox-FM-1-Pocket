#include "screenshots.hpp"

#include <cstdio>
#include <system_error>

namespace tracker::app {

std::filesystem::path nextScreenshotPath(const std::filesystem::path& folder, std::string* error)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        if (error != nullptr) {
            *error = ec ? ec.message() : "no such folder";
        }
        return {};
    }
    char name[32];
    for (int n = 1; n <= 999; ++n) {
        std::snprintf(name, sizeof(name), "screenshot-%03d.png", n);
        const std::filesystem::path path = folder / name;
        if (!std::filesystem::exists(path, ec)) {
            if (!ec) {
                return path;
            }
            if (error != nullptr) { // cannot tell whether it is there: do not guess
                *error = ec.message();
            }
            return {};
        }
    }
    return {};
}

} // namespace tracker::app
