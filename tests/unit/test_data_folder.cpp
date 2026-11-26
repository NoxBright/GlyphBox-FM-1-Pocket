// The renames (decisions 0048 and 0069): an earlier name's data folder is
// merged into the new one, never over data already there.

#include "tracker/platform/platform.hpp"

#include <doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-datafolder-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void writeFile(const fs::path& p, const std::string& text)
{
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
}

std::string readFile(const fs::path& p)
{
    std::ifstream in(p);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

} // namespace

TEST_CASE("the old data folder moves into an empty new one")
{
    TempDir t;
    const fs::path oldDir = t.path / "NoxBright" / "Tracker";
    const fs::path newDir = t.path / "NoxBright" / "GlyphBox";
    writeFile(oldDir / "settings.txt", "palette = 2\n");
    writeFile(oldDir / "projects" / "slot-00" / "project.trk", "song");
    fs::create_directories(newDir); // SDL_GetPrefPath has already made it

    CHECK(tracker::platform::adoptDataFolder(oldDir, newDir));
    CHECK(readFile(newDir / "settings.txt") == "palette = 2\n");
    CHECK(readFile(newDir / "projects" / "slot-00" / "project.trk") == "song");
    CHECK_FALSE(fs::exists(oldDir));

    // Once moved, later runs do nothing.
    CHECK_FALSE(tracker::platform::adoptDataFolder(oldDir, newDir));
}

TEST_CASE("the old data folder never overwrites data in the new one")
{
    TempDir t;
    const fs::path oldDir = t.path / "Tracker";
    const fs::path newDir = t.path / "GlyphBox";
    writeFile(oldDir / "settings.txt", "old\n");
    writeFile(newDir / "settings.txt", "new\n");

    CHECK_FALSE(tracker::platform::adoptDataFolder(oldDir, newDir));
    CHECK(readFile(newDir / "settings.txt") == "new\n");
    CHECK(readFile(oldDir / "settings.txt") == "old\n");
}

TEST_CASE("a move cut short finishes on a later start, merging folders")
{
    TempDir t;
    const fs::path oldDir = t.path / "Tracker";
    const fs::path newDir = t.path / "GlyphBox";
    // Last time settings.txt moved but projects/ was locked; since then the new app made its own projects/.
    writeFile(newDir / "settings.txt", "palette = 2\n");
    writeFile(newDir / "projects" / "autosave" / "new.trk", "today");
    writeFile(oldDir / "projects" / "autosave" / "old.trk", "yesterday");
    writeFile(oldDir / "projects" / "exports" / "new" / "mix.wav", "wav");

    CHECK(tracker::platform::adoptDataFolder(oldDir, newDir));
    CHECK(readFile(newDir / "projects" / "autosave" / "new.trk") == "today");
    CHECK(readFile(newDir / "projects" / "autosave" / "old.trk") == "yesterday");
    CHECK(readFile(newDir / "projects" / "exports" / "new" / "mix.wav") == "wav");
    CHECK_FALSE(fs::exists(oldDir));
}

TEST_CASE("no old data folder: nothing happens")
{
    TempDir t;
    CHECK_FALSE(tracker::platform::adoptDataFolder(t.path / "Tracker", t.path / "GlyphBox"));
}

TEST_CASE("earlier names' folders: Glyph-Box is adopted before Tracker, so its copy of a file wins")
{
    TempDir t;
    writeFile(t.path / "Tracker" / "settings.txt", "oldest");
    writeFile(t.path / "Tracker" / "projects" / "only-in-tracker.trk", "a");
    writeFile(t.path / "Glyph-Box" / "settings.txt", "newer");
    const fs::path dir = t.path / "GlyphBox";
    tracker::platform::adoptEarlierDataFolders(dir);
    CHECK(readFile(dir / "settings.txt") == "newer");
    CHECK(readFile(dir / "projects" / "only-in-tracker.trk") == "a");
    CHECK(fs::exists(t.path / "Tracker" / "settings.txt")); // the older copy stays where it was
}
