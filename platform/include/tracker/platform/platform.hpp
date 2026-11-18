#pragma once

#include <string>

namespace tracker::platform {

// SDL version linked into the build, e.g. "3.4.20". Plain C++ types only:
// no SDL type may appear in a platform header.
std::string sdlVersion();

// Initialises and shuts down SDL's core. Returns false and fills `error` on failure.
bool smokeTest(std::string& error);

} // namespace tracker::platform
