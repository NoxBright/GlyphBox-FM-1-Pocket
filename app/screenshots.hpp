#pragma once

// Where F12 puts a screenshot (main.cpp).

#include <filesystem>
#include <string>

namespace tracker::app {

// The first free screenshot-001.png .. screenshot-999.png in `folder`; empty when all
// are taken (no old screenshot is ever written over), or when the folder cannot be looked
// in: then `error` says why (it stays empty when the folder is just full).
std::filesystem::path nextScreenshotPath(const std::filesystem::path& folder, std::string* error = nullptr);

} // namespace tracker::app
