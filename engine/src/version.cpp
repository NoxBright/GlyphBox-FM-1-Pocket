#include "tracker/engine/version.hpp"

namespace tracker::engine {

std::string_view versionString() noexcept
{
    return TRACKER_VERSION_STRING;
}

} // namespace tracker::engine
