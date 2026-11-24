#pragma once

// Where F12 puts a screenshot (main.cpp).

#include <filesystem>

namespace tracker::app {

// The first free screenshot-001.png .. screenshot-999.png in `folder`; empty when all
// are taken (no old screenshot is ever written over).
std::filesystem::path nextScreenshotPath(const std::filesystem::path& folder);

} // namespace tracker::app
