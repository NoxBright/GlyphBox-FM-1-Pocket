#pragma once

// File access (DESIGN.md §5.1: the platform layer owns OS calls; §5.6: atomic saves).

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace tracker::platform {

// Reads a whole file. Returns false and fills `error` on failure.
bool readFile(const std::filesystem::path& path, std::vector<std::uint8_t>& out, std::string& error);

// Writes a whole file atomically: the bytes go to "<path>.tmp", are flushed,
// and only then is the temporary renamed over `path`. A crash or full disk
// leaves either the old file or the new one, never a half-written one.
// Creates missing parent directories.
bool writeFileAtomic(const std::filesystem::path& path, std::span<const std::uint8_t> bytes, std::string& error);

} // namespace tracker::platform
