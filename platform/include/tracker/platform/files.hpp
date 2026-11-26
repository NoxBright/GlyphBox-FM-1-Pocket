#pragma once

// File access (DESIGN.md §5.1: the platform layer owns OS calls; §5.6: atomic saves).

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace tracker::platform {

// Reads a whole file. Returns false and fills `error` on failure: also when the file is
// larger than `maxBytes`, or there is not the memory to hold it.
bool readFile(const std::filesystem::path& path, std::vector<std::uint8_t>& out, std::string& error,
              std::uint64_t maxBytes = UINT64_MAX);

// A path as UTF-8 text, for messages and the screen. Never path::string(): on Windows that
// converts to the ANSI code page and throws on a name it cannot hold (Cyrillic, CJK, emoji
// in a user name or a file).
std::string pathText(const std::filesystem::path& path);

// Writes a whole file atomically: the bytes go to "<path>.tmp", are flushed,
// and only then is the temporary renamed over `path`. A crash or full disk
// leaves either the old file or the new one, never a half-written one.
// Creates missing parent directories.
bool writeFileAtomic(const std::filesystem::path& path, std::span<const std::uint8_t> bytes, std::string& error);

} // namespace tracker::platform
