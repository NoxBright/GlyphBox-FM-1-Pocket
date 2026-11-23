#include "tracker/platform/files.hpp"

#include <cstdio>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#include <io.h> // _commit
#else
#include <unistd.h> // fsync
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
    fs::path tmp = path;
    tmp += ".tmp";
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
    fs::rename(tmp, path, ec); // replaces the old file in one step
    if (ec) {
        fs::remove(tmp, ec);
        error = "cannot replace " + path.filename().string();
        return false;
    }
    return true;
}

} // namespace tracker::platform
