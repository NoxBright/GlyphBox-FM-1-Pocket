// Decision 0049: the app keeps its data beside itself, and exports go where the settings say.

#include "app_settings.hpp"
#include "quit_chord.hpp"
#include "session.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/ui/screens/settings_screen.hpp"

#include <doctest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-folders-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

fs::path fakeUser(platform::UserFolder f)
{
    switch (f) {
    case platform::UserFolder::Music: return fs::path("home") / "Music";
    case platform::UserFolder::Documents: return fs::path("home") / "Documents";
    case platform::UserFolder::Desktop: return {}; // the OS gave none
    }
    return {};
}

struct FakeHost : SettingsHost {
    Settings s;
    const Settings& settings() const override { return s; }
    StoreResult apply(const Settings& next) override
    {
        s = next;
        return {true, "SETTINGS SAVED"};
    }
};

struct NoTransport : Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

} // namespace

TEST_CASE("folders: the folder around a macOS app bundle; other paths stay as they are")
{
    const fs::path bundle = fs::path("/") / "Users" / "me" / "GlyphBox-1.0" / "GlyphBox.app" / "Contents" / "Resources";
    CHECK(platform::folderAroundApp(bundle) == fs::path("/") / "Users" / "me" / "GlyphBox-1.0");
    const fs::path plain = fs::path("C:/") / "Music" / "GlyphBox-1.0";
    CHECK(platform::folderAroundApp(plain) == plain);
}

TEST_CASE("folders: a writable folder is seen as one, and the probe file is gone after")
{
    TempDir t;
    CHECK(platform::isWritableFolder(t.path));
    CHECK(platform::isWritableFolder(t.path / "made" / "now")); // made if missing
    CHECK(fs::is_empty(t.path / "made" / "now"));
    CHECK_FALSE(platform::isWritableFolder({}));
}

TEST_CASE("folders: the export location in the settings file round-trips; a bad one warns")
{
    Settings s;
    s.exportLocation = ExportLocation::Custom;
    s.exportFolder = "D:/Mixes/From GlyphBox";
    std::vector<std::string> warnings;
    CHECK(parseSettings(formatSettings(s), warnings) == s);
    CHECK(warnings.empty());

    const Settings bad = parseSettings("export.location = attic\n", warnings);
    CHECK(warnings.size() == 1);
    CHECK(bad.exportLocation == ExportLocation::AppFolder);
}

TEST_CASE("folders: each export location resolves; unknown folders fall back to the app's")
{
    const fs::path app = fs::path("portable") / "exports";
    Settings s;
    CHECK(app::exportRootFor(s, app, fakeUser) == app);
    s.exportLocation = ExportLocation::Music;
    CHECK(app::exportRootFor(s, app, fakeUser) == fs::path("home") / "Music" / "GlyphBox");
    s.exportLocation = ExportLocation::Documents;
    CHECK(app::exportRootFor(s, app, fakeUser) == fs::path("home") / "Documents" / "GlyphBox");
    s.exportLocation = ExportLocation::Desktop; // no desktop folder known
    CHECK(app::exportRootFor(s, app, fakeUser) == app);
    s.exportLocation = ExportLocation::Custom; // no folder named
    CHECK(app::exportRootFor(s, app, fakeUser) == app);
    s.exportFolder = "mixes";
    CHECK(app::exportRootFor(s, app, fakeUser) == fs::path("mixes"));
}

TEST_CASE("folders: the session exports into the root it is given, and names it on screen")
{
    TempDir t;
    auto engine = std::make_unique<engine::Engine>(48000);
    engine::SampleLibrary library(engine.get());
    engine::Document doc(engine.get());
    app::ProjectSession session(doc, library, t.path / "projects", 48000, t.path);
    CHECK(session.exportPath() == t.path / "projects" / "exports" / "new"); // as before
    CHECK(session.exportFolder() == "EXPORTS/NEW");

    session.setExportRoot(t.path / "Music" / "GlyphBox");
    CHECK(session.exportPath() == t.path / "Music" / "GlyphBox" / "new");
    CHECK(session.exportFolder() == "GLYPHBOX/NEW");
}

TEST_CASE("folders: WHERE on the Settings screen steps to DESKTOP, and to CUSTOM once a folder is named")
{
    engine::Document doc;
    FakeHost host;
    NoTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, nullptr, nullptr, &host};
    SettingsScreen screen;
    while (screen.field() < SettingsScreen::ExportWhere) {
        screen.handle({ActionType::Move, Direction::Down}, ctx);
    }
    REQUIRE(screen.field() == SettingsScreen::ExportWhere);
    screen.handle({ActionType::ValueChange, Direction::Right}, ctx);
    CHECK(host.s.exportLocation == ExportLocation::Music);
    screen.handle({ActionType::ValueChange, Direction::Up}, ctx); // A + Up: the last choice
    CHECK(host.s.exportLocation == ExportLocation::Desktop);

    host.s.exportFolder = "mixes";
    screen.handle({ActionType::ValueChange, Direction::Right}, ctx);
    CHECK(host.s.exportLocation == ExportLocation::Custom);

    screen.handle({ActionType::Cut}, ctx); // B + A: the default
    CHECK(host.s.exportLocation == ExportLocation::AppFolder);
}

TEST_CASE("folders: a folder that only ends in .app is not a bundle; the write probe leaves nothing behind")
{
    const fs::path notBundle = fs::path("C:/") / "Games" / "tools.app" / "GlyphBox";
    CHECK(platform::folderAroundApp(notBundle) == notBundle);
    TempDir t;
    REQUIRE(platform::isWritableFolder(t.path));
    REQUIRE(platform::isWritableFolder(t.path));
    CHECK(fs::is_empty(t.path));
}

TEST_CASE("quit chord: L + R + SELECT + START held for a second quits, once; anything less does not")
{
    using tracker::app::QuitChord;
    QuitChord q;
    const PadBits all = QuitChord::kButtons;
    const PadBits playChord = padBit(PadButton::Select) | padBit(PadButton::Start); // plays: not a quit
    for (int i = 0; i < 200; ++i) {
        CHECK_FALSE(q.update(playChord));
    }
    for (int i = 1; i < QuitChord::kFrames; ++i) {
        CHECK_FALSE(q.update(all | padBit(PadButton::A))); // other buttons may be held too
    }
    CHECK(q.update(all));        // the 60th frame
    CHECK_FALSE(q.update(all));  // once
    CHECK_FALSE(q.update(0));    // let go: it starts again
    for (int i = 1; i < QuitChord::kFrames; ++i) {
        CHECK_FALSE(q.update(all));
    }
    CHECK(q.update(all));
}
