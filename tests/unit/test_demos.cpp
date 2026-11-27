// M5.3: the demo songs shipped with the app (assets/demos/*.trk), and loading them.
//
// The files are made from the test fixtures that the golden audio checks
// (tests/audio/demo_song.hpp), so the demos always play the sound the tests
// listen for. To remake them after a fixture changes, run the unit tests with
// TRACKER_WRITE_DEMOS=1, then review and commit assets/demos.

#include "session.hpp"

#include "../audio/demo_song.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/platform/files.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;
namespace fs = std::filesystem;

namespace {

struct Demo {
    const char* file;
    const char* name; // the project name, shown on the Project screen
    std::unique_ptr<Song> (*make)();
};

const Demo kDemos[] = {
    {"1-kit-groove.trk", "KIT GROOVE", &test::m2DemoSong},
    {"2-chip-rack.trk", "CHIP RACK", &test::rackDemoSong},
    {"3-full-mix.trk", "FULL MIX", &test::mixDemoSong},
};

std::vector<std::uint8_t> demoBytes(const Demo& d)
{
    auto song = d.make();
    song->project.name = {};
    std::memcpy(song->project.name.data(), d.name, std::min(std::strlen(d.name), song->project.name.size()));
    return io::encodeProject(*song);
}

fs::path demoFolder() { return fs::path(TRACKER_SOURCE_DIR) / "assets" / "demos"; }

bool writeRequested()
{
#ifdef _MSC_VER
    char* v = nullptr;
    std::size_t n = 0;
    const bool set = _dupenv_s(&v, &n, "TRACKER_WRITE_DEMOS") == 0 && v != nullptr && v[0] == '1';
    std::free(v);
    return set;
#else
    const char* v = std::getenv("TRACKER_WRITE_DEMOS");
    return v != nullptr && v[0] == '1';
#endif
}

} // namespace

TEST_CASE("the shipped demo songs are the golden fixtures, byte for byte (M5.3)")
{
    std::string error;
    for (const Demo& d : kDemos) {
        CAPTURE(d.file);
        const std::vector<std::uint8_t> bytes = demoBytes(d);
        const fs::path file = demoFolder() / d.file;
        if (writeRequested()) {
            REQUIRE(platform::writeFileAtomic(file, bytes, error));
            MESSAGE("wrote " << file.string());
        }
        std::vector<std::uint8_t> shipped;
        REQUIRE_MESSAGE(platform::readFile(file, shipped, error), "missing: run the tests with TRACKER_WRITE_DEMOS=1");
        CHECK_MESSAGE((shipped == bytes), "out of date: run the tests with TRACKER_WRITE_DEMOS=1 and review");
        const io::DecodeResult r = io::decodeProject(shipped);
        REQUIRE(r.song);
        CHECK(r.warnings.empty());
    }
}

TEST_CASE("the session lists the demos and loads one as a new, unsaved project (M5.3)")
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root = fs::temp_directory_path() / ("tracker-demos-" + std::to_string(stamp));
    auto engine = std::make_unique<Engine>(48000);
    SampleLibrary library(engine.get());
    Document doc(engine.get());
    app::ProjectSession session(doc, library, root);
    session.newProject();
    CHECK(session.demoCount() == 0);
    session.setDemoFolder(demoFolder());
    REQUIRE(session.demoCount() == 3);
    CHECK(session.demoName(0) == "KIT GROOVE");
    CHECK(session.demoName(2) == "FULL MIX");

    const ui::StoreResult r = session.loadDemo(1);
    CHECK(r.ok);
    CHECK(r.message == "DEMO: CHIP RACK");
    CHECK(session.currentSlot() == -1); // saving asks for a slot, so the demo itself is never overwritten
    CHECK_FALSE(session.modified());
    const io::DecodeResult expected = io::decodeProject(demoBytes(kDemos[1]));
    REQUIRE(expected.song);
    CHECK(doc.song() == *expected.song);
    CHECK_FALSE(session.loadDemo(7).ok);

    std::error_code ec;
    fs::remove_all(root, ec);
}
