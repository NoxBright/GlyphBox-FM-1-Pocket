#include "tracker/platform/files.hpp"

#include <fstream>
#include <system_error>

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
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            error = "cannot write " + tmp.filename().string();
            return false;
        }
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f) {
            f.close();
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
