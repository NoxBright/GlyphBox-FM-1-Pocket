#pragma once

// SDL lifetime, version info and timing. Plain C++ types only: no SDL type may
// appear in a platform header (DESIGN.md §5.1).

#include <cstdint>
#include <filesystem>
#include <string>

namespace tracker::platform {

// Owns SDL's core lifetime. Create exactly one, before any other platform object,
// and destroy it last.
class Runtime {
public:
    Runtime();
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    bool ok() const noexcept { return ok_; }
    const std::string& error() const noexcept { return error_; }

private:
    bool ok_ = false;
    std::string error_;
};

// SDL version linked into the build, e.g. "3.4.20".
std::string sdlVersion();

// The per-user folder for the app's data (projects, settings), e.g.
// %APPDATA%/NoxBright/Glyph-Box on Windows, ~/Library/Application Support/... on
// macOS. Created if missing. Empty if the OS gives none. The first time, the data
// of the working name's folder (NoxBright/Tracker) is moved into it (decision 0048).
std::filesystem::path userDataDir();

// Moves everything in `from` into `to`, merging folders, but never over a file
// already in `to` (that one stays in `from`). Anything that can't be moved now (a
// locked folder) is tried again on the next call. `from` is removed once empty.
// True if anything moved.
bool adoptDataFolder(const std::filesystem::path& from, const std::filesystem::path& to);

// The user's home folder (where the File screen starts by default). Empty if unknown.
std::filesystem::path homeDir();

// The folder the app runs from: its resources (demos/) sit beside it; on macOS,
// an app bundle's Resources folder (M5.3, M5.4). Empty if unknown.
std::filesystem::path appDir();

// Monotonic clock in nanoseconds, and a precise sleep.
std::uint64_t nowNs() noexcept;
void sleepNs(std::uint64_t ns) noexcept;

} // namespace tracker::platform
