#include "tracker/platform/platform.hpp"

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED // GlyphBox owns main(); SDL must not replace it
#include <SDL3/SDL_main.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <process.h> // _getpid
#else
#include <unistd.h> // getpid
#endif

namespace tracker::platform {

Runtime::Runtime()
{
    SDL_SetMainReady();
    SDL_SetAppMetadata("GlyphBox", nullptr, "io.github.noxbright.glyphbox");
    if (!SDL_Init(SDL_INIT_EVENTS)) {
        error_ = SDL_GetError();
        return;
    }
    ok_ = true;
}

Runtime::~Runtime()
{
    if (ok_) {
        SDL_Quit();
    }
}

std::string sdlVersion()
{
    const int v = SDL_GetVersion();
    return std::to_string(SDL_VERSIONNUM_MAJOR(v)) + "." +
           std::to_string(SDL_VERSIONNUM_MINOR(v)) + "." +
           std::to_string(SDL_VERSIONNUM_MICRO(v));
}

namespace {

// Moves each item of `from` into `to` unless `to` already has one of that name; folders on
// both sides are merged the same way. `from` is removed once empty. True if anything moved.
bool mergeInto(const std::filesystem::path& from, const std::filesystem::path& to)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> items; // listed first, then moved, without exceptions
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        items.push_back(it->path());
    }
    bool moved = false;
    for (const fs::path& item : items) {
        const fs::path dest = to / item.filename();
        std::error_code one;
        if (!fs::exists(dest, one)) {
            fs::rename(item, dest, one);
            if (!one) {
                moved = true;
                continue;
            }
            // A folder Windows won't rename (one shown in Explorer, say) can often still be
            // emptied: make it on the new side and move what is inside. A locked file stays.
            if (!fs::is_directory(item, one) || !fs::create_directory(dest, one)) {
                continue;
            }
        }
        if (fs::is_directory(item, one) && fs::is_directory(dest, one)) {
            moved = mergeInto(item, dest) || moved;
        } // a file on both sides: the new one wins and the old one stays where it is
    }
    if (fs::is_empty(from, ec) && !ec) {
        fs::remove(from, ec);
    }
    return moved;
}

} // namespace

bool adoptDataFolder(const std::filesystem::path& from, const std::filesystem::path& to)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (from.empty() || to.empty() || !fs::is_directory(from, ec) || fs::equivalent(from, to, ec)) {
        return false;
    }
    fs::create_directories(to, ec);
    return fs::is_directory(to, ec) && mergeInto(from, to);
}

std::filesystem::path userDataDir()
{
    char* path = SDL_GetPrefPath("NoxBright", "GlyphBox");
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    std::filesystem::path out(std::u8string(utf8.begin(), utf8.end())); // SDL paths are UTF-8
    SDL_free(path);
    adoptEarlierDataFolders(out.has_filename() ? out : out.parent_path());
    return out;
}

void adoptEarlierDataFolders(const std::filesystem::path& dir)
{
    // Earlier names' folders sit beside it: <org>/Glyph-Box (before the hyphen went, decision
    // 0069) and <org>/Tracker (the working name, decision 0048). Newest first: a file both
    // have comes from Glyph-Box, as nothing is moved over a file already there.
    adoptDataFolder(dir.parent_path() / "Glyph-Box", dir);
    adoptDataFolder(dir.parent_path() / "Tracker", dir);
}

std::filesystem::path appDir()
{
    const char* path = SDL_GetBasePath(); // owned by SDL
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

namespace {

unsigned long processId() noexcept
{
#ifdef _WIN32
    return static_cast<unsigned long>(_getpid());
#else
    return static_cast<unsigned long>(getpid());
#endif
}

} // namespace

std::filesystem::path folderAroundApp(const std::filesystem::path& exeDir)
{
    // A bundle is a "*.app" folder with Contents/ inside it (as macOS makes them): a folder that
    // only happens to end in .app, on any system, is just a folder.
    const std::vector<std::filesystem::path> parts(exeDir.begin(), exeDir.end());
    std::filesystem::path walked;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::filesystem::path ext = parts[i].extension();
        if ((ext == ".app" || ext == ".APP") && i + 1 < parts.size() && parts[i + 1] == "Contents") {
            return walked; // the folder that holds the bundle
        }
        walked /= parts[i];
    }
    return exeDir;
}

std::filesystem::path appFolder()
{
    const std::filesystem::path dir = appDir();
    return dir.empty() ? dir : folderAroundApp(dir);
}

bool isWritableFolder(const std::filesystem::path& folder)
{
    if (folder.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    // A name of its own per process and call: two copies starting at once never remove each
    // other's probe and take the folder as read-only.
    static std::atomic<unsigned> calls{0};
    const std::filesystem::path probe =
        folder / (".glyphbox-write-test-" + std::to_string(processId()) + "-" + std::to_string(calls.fetch_add(1)));
    std::FILE* f = nullptr;
#ifdef _WIN32
    if (_wfopen_s(&f, probe.c_str(), L"wb") != 0) {
        f = nullptr;
    }
#else
    f = std::fopen(probe.c_str(), "wb");
#endif
    if (f == nullptr) {
        return false;
    }
    const bool wrote = std::fputc('x', f) != EOF;
    const bool closed = std::fclose(f) == 0;
    std::filesystem::remove(probe, ec);
    return wrote && closed;
}

std::filesystem::path userFolder(UserFolder which)
{
    SDL_Folder f = SDL_FOLDER_MUSIC;
    switch (which) {
    case UserFolder::Music: f = SDL_FOLDER_MUSIC; break;
    case UserFolder::Documents: f = SDL_FOLDER_DOCUMENTS; break;
    case UserFolder::Desktop: f = SDL_FOLDER_DESKTOP; break;
    }
    const char* path = SDL_GetUserFolder(f); // owned by SDL
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::filesystem::path homeDir()
{
    const char* path = SDL_GetUserFolder(SDL_FOLDER_HOME); // owned by SDL
    if (path == nullptr) {
        return {};
    }
    const std::string utf8(path);
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::uint64_t nowNs() noexcept { return SDL_GetTicksNS(); }

void sleepNs(std::uint64_t ns) noexcept { SDL_DelayPrecise(ns); }

} // namespace tracker::platform
