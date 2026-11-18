#pragma once

#include <string_view>

namespace tracker::engine {

// Project version, shared by every layer.
std::string_view versionString() noexcept;

} // namespace tracker::engine
