#include "tracker/platform/files.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#include <io.h>      // _commit
#include <process.h> // _getpid
#else
#include <unistd.h> // fsync, getpid
#endif

namespace tracker::platform {

namespace fs = std::filesystem;

bool readFile(const fs::path& path, std::vector<std::uint8_t>& out, std::string& error)
{
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        error = "cannot read " + path.filename().string() + ": " + ec.message();
        return false;
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open " + path.filename().string();
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!f && !out.empty()) {
        error = "read error in " + path.filename().string();
        return false;
    }
    return true;
}

bool writeFileAtomic(const fs::path& path, std::span<const std::uint8_t> bytes, std::string& error)
{
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) {
            error = "cannot create folder " + path.parent_path().string() + ": " + ec.message();
            return false;
        }
    }
    // A temporary of this writer's own (process and call), so two writers of one file (two
    // copies of the app, or the app and the renderer) never write into each other's.
    static std::atomic<unsigned> serial{0};
#ifdef _WIN32
    const int pid = _getpid();
#else
    const int pid = static_cast<int>(getpid());
#endif
    fs::path tmp = path;
    tmp += ".tmp" + std::to_string(pid) + "-" + std::to_string(serial.fetch_add(1, std::memory_order_relaxed));
    {
        std::FILE* f = nullptr;
#ifdef _WIN32
        if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0) {
            f = nullptr;
        }
#else
        f = std::fopen(tmp.c_str(), "wb");
#endif
        if (f == nullptr) {
            error = "cannot write " + tmp.filename().string();
            return false;
        }
        bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        ok = std::fflush(f) == 0 && ok;
        // Onto the disk before the rename (M5.B3): otherwise a power cut just after a save could leave
        // the new name pointing at a file whose data was never written.
#ifdef _WIN32
        ok = _commit(_fileno(f)) == 0 && ok;
#else
        ok = fsync(fileno(f)) == 0 && ok;
#endif
        ok = std::fclose(f) == 0 && ok;
        if (!ok) {
            fs::remove(tmp, ec);
            error = "write failed (disk full?)";
            return false;
        }
    }
    // Replaces the old file in one step. On Windows a file someone else has open for a
    // moment (a virus scanner, OneDrive syncing, another writer's rename) refuses it:
    // try again a few times, about a tenth of a second in all.
    fs::rename(tmp, path, ec);
#ifdef _WIN32
    for (int attempt = 0; ec && attempt < 20; ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        ec.clear();
        fs::rename(tmp, path, ec);
    }
#endif
    if (ec) {
        const std::string why = ec.message(); // before remove() reuses ec
        std::error_code ignored;
        fs::remove(tmp, ignored);
        error = "cannot replace " + path.filename().string() + ": " + why;
        return false;
    }
    return true;
}

} // namespace tracker::platform
