// M4.5: autosave, rotating backups and crash recovery (decision 0037).

#include "session.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/ui/screens/project_screen.hpp"

#include <doctest.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace tracker;
using namespace tracker::engine::model;
namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t kSecond = 1'000'000'000ull;

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-autosave-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// One run of the app: a document, its samples and the session, on a projects folder.
struct RunRig {
    engine::Document doc;
    engine::SampleLibrary library;
    std::unique_ptr<app::ProjectSession> session;
    explicit RunRig(const fs::path& root)
    {
        session = std::make_unique<app::ProjectSession>(doc, library, root);
        session->newProject();
    }
    void tempo(int bpm) { REQUIRE(doc.edit(setTempo(doc.song(), static_cast<std::uint16_t>(bpm)))); }
};

int autosaveFolders(const fs::path& root)
{
    int n = 0;
    std::error_code ec;
    for (fs::directory_iterator it(root / "autosave", ec), end; !ec && it != end; it.increment(ec)) {
        n += it->is_directory(ec) ? 1 : 0;
    }
    return n;
}

std::vector<std::uint8_t> fileBytes(const fs::path& p)
{
    std::vector<std::uint8_t> out;
    std::string error;
    REQUIRE(platform::readFile(p, out, error));
    return out;
}

std::string utf8(const fs::path& p)
{
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

} // namespace

TEST_CASE("autosave: written only for new unsaved edits, at most once per interval")
{
    TempDir dir;
    RunRig run(dir.path);
    CHECK_FALSE(run.session->autosave(1 * kSecond)); // nothing unsaved
    CHECK_FALSE(fs::exists(run.session->autosaveFolder()));
    run.tempo(140);
    CHECK(run.session->autosave(1 * kSecond));
    CHECK(fs::is_regular_file(run.session->autosaveFolder() / "project.trk"));
    CHECK(fs::is_regular_file(run.session->autosaveFolder() / "info.txt"));
    CHECK_FALSE(run.session->autosave(30 * kSecond)); // no edit since
    run.tempo(141);
    CHECK_FALSE(run.session->autosave(5 * kSecond)); // within 10 s of the last one
    CHECK(run.session->autosave(11 * kSecond));
    const auto decoded = engine::io::decodeProject(fileBytes(run.session->autosaveFolder() / "project.trk"));
    REQUIRE(decoded.song);
    CHECK(decoded.song->project.tempo == 141);

    // What one autosave costs the UI thread (it runs between frames).
    const auto t0 = std::chrono::steady_clock::now();
    constexpr int kRuns = 20;
    for (int i = 0; i < kRuns; ++i) {
        run.tempo(150 + i);
        REQUIRE(run.session->autosaveNow());
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kRuns;
    MESSAGE("autosave: " << ms << " ms each, " << fs::file_size(run.session->autosaveFolder() / "project.trk") << " bytes");

    run.session->setAutosaveInterval(0); // off
    run.tempo(142);
    CHECK_FALSE(run.session->autosave(100 * kSecond));
}

TEST_CASE("autosave: after a crash the next run recovers the work, still unsaved, and can save it")
{
    TempDir dir;
    auto lost = std::make_unique<Song>();
    {
        RunRig run(dir.path);
        run.tempo(133);
        REQUIRE(run.doc.edit(setChainStep(run.doc.song(), 4, 0, ChainStep{9, 2})));
        REQUIRE(run.session->autosaveNow());
        *lost = run.doc.song();
        // The run ends without finish(): a crash or a kill.
    }
    RunRig next(dir.path);
    const ui::Recovery rec = next.session->recovery();
    REQUIRE(rec.available);
    CHECK(rec.slot == -1);
    CHECK(rec.when.size() == 16); // "YYYY-MM-DD HH:MM"
    CHECK_FALSE(next.session->modified());

    const ui::StoreResult r = next.session->recover();
    CHECK(r.ok);
    CHECK(r.message == "RECOVERED: SAVE IT TO KEEP IT");
    CHECK(std::memcmp(&next.doc.song(), lost.get(), sizeof(Song)) == 0);
    CHECK(next.session->modified());
    CHECK_FALSE(next.session->recovery().available); // it is the open project now
    CHECK(autosaveFolders(dir.path) == 1);           // and still on disk until saved

    // Quitting again without saving keeps it for the run after.
    next.session->finish();
    {
        RunRig third(dir.path);
        REQUIRE(third.session->recovery().available);
        REQUIRE(third.session->recover().ok);
        CHECK(third.doc.song().project.tempo == 133);
        CHECK(third.session->save(5).ok); // saved: nothing left to recover
        CHECK(autosaveFolders(dir.path) == 0);
        third.session->finish();
    }
    RunRig fourth(dir.path);
    CHECK_FALSE(fourth.session->recovery().available);
}

TEST_CASE("autosave: a clean exit leaves nothing; save, load and new remove this run's autosave")
{
    TempDir dir;
    {
        RunRig run(dir.path);
        run.tempo(100);
        REQUIRE(run.session->autosaveNow());
        REQUIRE(run.session->save(1).ok);
        CHECK_FALSE(fs::exists(run.session->autosaveFolder()));
        run.tempo(101);
        REQUIRE(run.session->autosaveNow());
        REQUIRE(run.session->newProject().ok);
        CHECK_FALSE(fs::exists(run.session->autosaveFolder()));
        run.session->finish();
    }
    CHECK(autosaveFolders(dir.path) == 0);
    RunRig next(dir.path);
    CHECK_FALSE(next.session->recovery().available);
}

TEST_CASE("autosave: recovery brings back the slot and imported samples that were never saved")
{
    TempDir dir;
    TempDir lib;
    {
        std::vector<float> pcm(777, 0.25f);
        std::string error;
        REQUIRE(platform::writeFileAtomic(lib.path / "hit.wav", engine::io::encodeWav16(pcm, 1, 44100), error));
    }
    {
        RunRig run(dir.path);
        REQUIRE(run.session->save(7).ok);
        REQUIRE(run.session->importSample(utf8(lib.path), "hit.wav", 0x20).ok);
        REQUIRE(run.session->autosaveNow());
    }
    RunRig next(dir.path);
    REQUIRE(next.session->recovery().available);
    CHECK(next.session->recovery().slot == 7);
    REQUIRE(next.session->recover().ok);
    CHECK(next.session->currentSlot() == 7);
    REQUIRE(next.library.get(0x20) != nullptr);
    CHECK(next.library.get(0x20)->frames == 777);
    REQUIRE(next.session->save(7).ok); // and saving copies it into the project at last
    CHECK(fs::is_regular_file(next.session->folder(7) / "samples" / "hit.wav"));
}

TEST_CASE("autosave: discarding throws the work away; another run's work is never overwritten")
{
    TempDir dir;
    {
        RunRig run(dir.path);
        run.tempo(90);
        REQUIRE(run.session->autosaveNow());
    }
    RunRig next(dir.path);
    REQUIRE(next.session->recovery().available);
    next.tempo(91); // working on without deciding: this run autosaves into its own folder
    REQUIRE(next.session->autosaveNow());
    CHECK(autosaveFolders(dir.path) == 2);
    CHECK(next.session->recovery().available);

    const ui::StoreResult d = next.session->discardRecovery();
    CHECK(d.ok);
    CHECK_FALSE(next.session->recovery().available);
    CHECK(autosaveFolders(dir.path) == 1);
    CHECK(next.doc.song().project.tempo == 91);
}

TEST_CASE("backups: each save keeps the file it replaces, five deep; an unchanged save adds none")
{
    TempDir dir;
    RunRig run(dir.path);
    std::vector<std::vector<std::uint8_t>> saves;
    for (int bpm = 100; bpm < 108; ++bpm) {
        run.tempo(bpm);
        REQUIRE(run.session->save(3).ok);
        saves.push_back(fileBytes(run.session->file(3)));
    }
    const fs::path backups = run.session->folder(3) / "backups";
    for (int i = 1; i <= 5; ++i) {
        REQUIRE(fs::is_regular_file(backups / ("project-" + std::to_string(i) + ".trk")));
        CHECK(fileBytes(backups / ("project-" + std::to_string(i) + ".trk")) == saves[saves.size() - 1 - static_cast<std::size_t>(i)]);
    }
    CHECK_FALSE(fs::exists(backups / "project-6.trk"));
    REQUIRE(run.session->save(3).ok); // the same song again
    CHECK(fileBytes(backups / "project-1.trk") == saves[saves.size() - 2]);
}

// --- The prompt on the Project screen ---------------------------------------------------

namespace {

struct FakeStore : ui::ProjectStore {
    ui::Recovery rec{true, 4, "2026-11-21 09:30"};
    bool dirty = false;
    int recovered = 0;
    int discarded = 0;
    ui::StoreResult save(int) override { return {true, "SAVED"}; }
    ui::StoreResult load(int) override { return {true, "LOADED"}; }
    ui::StoreResult newProject() override { return {true, "NEW"}; }
    bool exists(int) const override { return false; }
    bool modified() const override { return dirty; }
    int currentSlot() const override { return -1; }
    ui::Recovery recovery() const override { return rec; }
    ui::StoreResult recover() override
    {
        ++recovered;
        rec = {};
        return {true, "RECOVERED: SAVE IT TO KEEP IT"};
    }
    ui::StoreResult discardRecovery() override
    {
        ++discarded;
        rec = {};
        return {true, "UNSAVED WORK DISCARDED"};
    }
};

struct NoTransport : ui::Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

struct ScreenRig {
    engine::Document doc;
    FakeStore store;
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, nullptr, &store};
    ui::ProjectScreen screen;
    void act(ui::ActionType t, ui::Direction d = ui::Direction::Up) { screen.handle({t, d}, ctx); }
};

} // namespace

TEST_CASE("recovery prompt: RECOVER is there only with unsaved work; A opens it, B + A twice discards")
{
    ScreenRig r;
    r.screen.focusRecovery();
    r.store.dirty = true;
    r.act(ui::ActionType::Confirm); // the open project has changes: ask first
    CHECK(r.screen.pending() == ui::ProjectScreen::Recover);
    CHECK(r.store.recovered == 0);
    r.act(ui::ActionType::Confirm);
    CHECK(r.store.recovered == 1);
    CHECK(r.screen.message() == "RECOVERED: SAVE IT TO KEEP IT");

    // Gone now: the cursor cannot reach RECOVER.
    for (int i = 0; i < 10; ++i) {
        r.act(ui::ActionType::Move, ui::Direction::Down);
    }
    CHECK(r.screen.field() == ui::ProjectScreen::Demo); // the last field without a recovery (DEMO, M5.3)

    r.store.rec = {true, -1, "2026-11-21 10:00"};
    r.act(ui::ActionType::Move, ui::Direction::Down);
    REQUIRE(r.screen.field() == ui::ProjectScreen::Recover);
    r.act(ui::ActionType::Cut);
    CHECK(r.screen.pending() == ui::ProjectScreen::kDiscard);
    r.act(ui::ActionType::Move, ui::Direction::Up); // anything else cancels
    CHECK(r.screen.pending() == -1);
    r.act(ui::ActionType::Move, ui::Direction::Down);
    r.act(ui::ActionType::Cut);
    r.act(ui::ActionType::Cut);
    CHECK(r.store.discarded == 1);
    CHECK(r.screen.message() == "UNSAVED WORK DISCARDED");
    CHECK(r.screen.field() == ui::ProjectScreen::Export);
}

TEST_CASE("undo back to the saved song clears UNSAVED; redo sets it again (review fix)")
{
    TempDir dir;
    RunRig run(dir.path);
    CHECK_FALSE(run.session->modified());
    run.tempo(150);
    CHECK(run.session->modified());
    REQUIRE(run.doc.undo());
    CHECK_FALSE(run.session->modified()); // before the fix: still unsaved
    REQUIRE(run.doc.redo());
    CHECK(run.session->modified());

    REQUIRE(run.session->save(2).ok);
    CHECK_FALSE(run.session->modified());
    run.tempo(160);
    REQUIRE(run.doc.undo());
    CHECK_FALSE(run.session->modified()); // back at what slot 02 holds
    REQUIRE(run.doc.undo());
    CHECK(run.session->modified()); // further back than the save: a change from it
}
