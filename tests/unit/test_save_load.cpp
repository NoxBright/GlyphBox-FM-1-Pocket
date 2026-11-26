// M1.7: saving and loading projects — Document::replaceSong, atomic files,
// project folders, and the Project screen's Save/Load/New.

#include "screenshots.hpp"
#include "session.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace tracker;
using namespace tracker::engine::model;
namespace fs = std::filesystem;

namespace {

bool sameBytes(const Song& a, const Song& b) { return std::memcmp(&a, &b, sizeof(Song)) == 0; }

// A fresh, empty folder under the system temp folder, removed afterwards.
struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-test-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

std::vector<std::uint8_t> bytes(std::string_view s) { return {s.begin(), s.end()}; }

} // namespace

// --- Document::replaceSong --------------------------------------------------------------

TEST_CASE("replaceSong makes the document and the engine's mirror equal the target")
{
    auto engine = std::make_unique<engine::Engine>(48000);
    engine::Document doc(engine.get());
    REQUIRE(doc.edit(setTempo(doc.song(), 90)));
    REQUIRE(doc.edit(setPhraseStep(doc.song(), 3, 4, PhraseStep{48, 0, 0, 0, 0, 0, 0, 0})));

    auto target = std::make_unique<Song>();
    for (const EditOp& op : engine::starterProjectEdits(*target)) {
        apply(*target, op);
    }
    apply(*target, setSongCell(*target, 10, 2, 0x05));
    apply(*target, setTempo(*target, 174));

    const std::size_t ops = doc.replaceSong(*target);
    CHECK(ops > 0);
    CHECK(sameBytes(doc.song(), *target));
    CHECK(doc.replaceSong(*target) == 0); // already equal: nothing to send

    std::vector<float> buffer(256 * 2);
    do {
        doc.flush();
        engine->process(buffer.data(), 256);
    } while (doc.pending() > 0);
    engine->process(buffer.data(), 0);
    CHECK(sameBytes(engine->mirror(), *target));
}

TEST_CASE("replaceSong handles a whole-song change bigger than the engine queue")
{
    auto engine = std::make_unique<engine::Engine>(48000);
    engine::Document doc(engine.get());
    auto target = std::make_unique<Song>();
    std::memset(&target->phrases, 0x11, sizeof(target->phrases)); // every byte of the big pools differs
    std::memset(&target->chains, 0x22, sizeof(target->chains));
    std::memset(&target->tables, 0x33, sizeof(target->tables));
    const std::size_t ops = doc.replaceSong(*target);
    CHECK(ops > engine::Engine::kEditQueueCapacity);
    std::vector<float> buffer(256 * 2);
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(buffer.data(), 256);
    }
    engine->process(buffer.data(), 0);
    CHECK(sameBytes(engine->mirror(), *target));
}

// --- Files ---------------------------------------------------------------------------

TEST_CASE("atomic writes to one file from several writers at once all succeed, and the file is whole")
{
    // Two copies of the app (or the app and the renderer) saving the same settings.txt
    // used to share one .tmp name: one writer's rename took the other's half-written file.
    TempDir dir;
    const fs::path file = dir.path / "settings.txt";
    constexpr int kWriters = 6;
    constexpr int kWrites = 40;
    std::atomic<int> failures{0};
    std::vector<std::thread> writers;
    for (int w = 0; w < kWriters; ++w) {
        writers.emplace_back([&, w] {
            const std::vector<std::uint8_t> mine(4096 + static_cast<std::size_t>(w), static_cast<std::uint8_t>('a' + w));
            for (int i = 0; i < kWrites; ++i) {
                std::string error;
                if (!platform::writeFileAtomic(file, mine, error)) {
                    ++failures;
                }
            }
        });
    }
    for (std::thread& t : writers) {
        t.join();
    }
    CHECK(failures.load() == 0);
    std::vector<std::uint8_t> back;
    std::string error;
    REQUIRE(platform::readFile(file, back, error));
    REQUIRE(back.size() >= 4096);
    const std::uint8_t c = back.front();
    CHECK(back.size() == 4096u + static_cast<std::size_t>(c - 'a')); // one writer's file, whole
    CHECK(std::all_of(back.begin(), back.end(), [&](std::uint8_t b) { return b == c; }));
    int others = 0;
    for (const auto& e : fs::directory_iterator(dir.path)) {
        others += e.path().filename() != "settings.txt" ? 1 : 0;
    }
    CHECK(others == 0); // no temporaries left behind
}

TEST_CASE("an atomic write that cannot replace the file says why")
{
    TempDir dir;
    const fs::path file = dir.path / "taken";
    fs::create_directories(file / "inside"); // a folder where the file should go
    std::string error;
    CHECK_FALSE(platform::writeFileAtomic(file, bytes("x"), error));
    CHECK(error.find("cannot replace taken: ") == 0); // the reason follows
    CHECK(error.size() > std::string("cannot replace taken: ").size());
    int others = 0;
    for (const auto& e : fs::directory_iterator(dir.path)) {
        others += e.path().filename() != "taken" ? 1 : 0;
    }
    CHECK(others == 0);
}

TEST_CASE("atomic writes create folders, replace old contents and leave no temporary")
{
    TempDir dir;
    const fs::path file = dir.path / "a" / "b" / "project.trk";
    std::string error;
    REQUIRE(platform::writeFileAtomic(file, bytes("first version"), error));
    REQUIRE(platform::writeFileAtomic(file, bytes("second"), error));
    std::vector<std::uint8_t> back;
    REQUIRE(platform::readFile(file, back, error));
    CHECK(back == bytes("second"));
    int others = 0; // no temporary left beside it
    for (const auto& e : fs::directory_iterator(dir.path / "a" / "b")) {
        others += e.path().filename() != "project.trk" ? 1 : 0;
    }
    CHECK(others == 0);

    REQUIRE(platform::writeFileAtomic(file, {}, error)); // empty files are files too
    REQUIRE(platform::readFile(file, back, error));
    CHECK(back.empty());

    CHECK_FALSE(platform::readFile(dir.path / "missing.trk", back, error));
    CHECK_FALSE(error.empty());
}

// --- Project folders -------------------------------------------------------------------

namespace {

struct SessionRig {
    TempDir dir;
    engine::Document doc;
    engine::SampleLibrary library;
    app::ProjectSession session{doc, library, dir.path};
    SessionRig() { session.newProject(); }
};

} // namespace

TEST_CASE("new project: starter kit, nothing modified, no slot")
{
    SessionRig r;
    CHECK_FALSE(r.session.modified());
    CHECK(r.session.currentSlot() == -1);
    for (int i = 0; i < engine::kStarterKitSize; ++i) {
        CHECK(r.library.get(i) != nullptr);
    }
    CHECK(r.library.get(engine::kStarterKitSize) == nullptr);
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 100)));
    CHECK(r.session.modified());
}

TEST_CASE("save then load restores the song exactly, in a project folder with samples/")
{
    SessionRig r;
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 151)));
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 2, 0, ChainStep{7, 3})));
    auto saved = std::make_unique<Song>(r.doc.song());

    const ui::StoreResult s = r.session.save(3);
    CHECK(s.ok);
    CHECK(s.message == "SAVED TO SLOT 03");
    CHECK(fs::is_regular_file(r.dir.path / "slot-03" / "project.trk"));
    CHECK(fs::is_directory(r.dir.path / "slot-03" / "samples"));
    CHECK(r.session.exists(3));
    CHECK_FALSE(r.session.exists(4));
    CHECK(r.session.currentSlot() == 3);
    CHECK_FALSE(r.session.modified());

    // The file is the format's encoding of the song, byte for byte.
    std::vector<std::uint8_t> file;
    std::string error;
    REQUIRE(platform::readFile(r.session.file(3), file, error));
    CHECK(file == engine::io::encodeProject(*saved));

    r.session.newProject();
    CHECK(r.doc.song().project.tempo == kDefaultTempo);

    const ui::StoreResult l = r.session.load(3);
    CHECK(l.ok);
    CHECK(l.message == "LOADED SLOT 03");
    CHECK(sameBytes(r.doc.song(), *saved));
    CHECK_FALSE(r.session.modified());
    CHECK(r.session.warnings().empty());
}

TEST_CASE("loading in a fresh session regenerates the starter kit from the slot names")
{
    TempDir dir;
    {
        engine::Document doc;
        engine::SampleLibrary library;
        app::ProjectSession session(doc, library, dir.path);
        session.newProject();
        REQUIRE(session.save(0).ok);
    }
    engine::Document doc; // an empty song, no samples
    engine::SampleLibrary library;
    app::ProjectSession session(doc, library, dir.path);
    REQUIRE(session.load(0).ok);
    const auto kit = engine::makeStarterKit();
    for (int i = 0; i < engine::kStarterKitSize; ++i) {
        const engine::SampleData* s = library.get(i);
        REQUIRE(s != nullptr);
        CHECK(s->frames == kit[static_cast<std::size_t>(i)]->frames);
    }
}

TEST_CASE("unreadable or missing sample files load as empty slots, with a warning each")
{
    SessionRig r;
    REQUIRE(r.doc.edit(setSampleFile(r.doc.song(), 0x10, "LOOP.WAV")));
    REQUIRE(r.doc.edit(setSampleFile(r.doc.song(), 0x11, "GONE.WAV")));
    REQUIRE(r.session.save(1).ok);
    std::string error;
    REQUIRE(platform::writeFileAtomic(r.session.folder(1) / "samples" / "LOOP.WAV", bytes("RIFF"), error));

    const ui::StoreResult l = r.session.load(1);
    CHECK(l.ok);
    CHECK(l.message == "LOADED SLOT 01 (2 WARNINGS)");
    REQUIRE(r.session.warnings().size() == 2);
    CHECK(r.session.warnings()[0].starts_with("LOOP.WAV: "));
    CHECK(r.session.warnings()[0] != "LOOP.WAV: missing from samples/");
    CHECK(r.session.warnings()[1] == "GONE.WAV: missing from samples/");
    CHECK(r.library.get(0x10) == nullptr);
    CHECK(r.library.get(0) != nullptr); // the kit is untouched
}

TEST_CASE("an empty slot or a damaged file loads nothing and keeps the open song")
{
    SessionRig r;
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 99)));
    const auto before = std::make_unique<Song>(r.doc.song());

    const ui::StoreResult empty = r.session.load(7);
    CHECK_FALSE(empty.ok);
    CHECK(empty.message == "SLOT 07 IS EMPTY");

    REQUIRE(r.session.save(8).ok);
    std::vector<std::uint8_t> file;
    std::string error;
    REQUIRE(platform::readFile(r.session.file(8), file, error));
    file[2000] ^= 0x40;
    REQUIRE(platform::writeFileAtomic(r.session.file(8), file, error));
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 98)));

    const ui::StoreResult damaged = r.session.load(8);
    CHECK_FALSE(damaged.ok);
    CHECK(damaged.message == "THE FILE IS DAMAGED (CHECKSUM MISMATCH)");
    CHECK(r.doc.song().project.tempo == 98);
    CHECK(r.session.modified());
    CHECK_FALSE(r.session.save(ui::ProjectStore::kSlotCount).ok);
}

// --- Project screen ---------------------------------------------------------------------

namespace {

struct FakeStore : ui::ProjectStore {
    std::vector<std::string> calls;
    bool slots[kSlotCount] = {};
    bool dirty = false;
    int open = -1;
    ui::StoreResult save(int slot) override
    {
        calls.push_back("save " + std::to_string(slot));
        slots[slot] = true;
        open = slot;
        dirty = false;
        return {true, "SAVED"};
    }
    ui::StoreResult load(int slot) override
    {
        calls.push_back("load " + std::to_string(slot));
        return {false, "SLOT IS EMPTY"};
    }
    ui::StoreResult newProject() override
    {
        calls.push_back("new");
        dirty = false;
        open = -1;
        return {true, "NEW PROJECT"};
    }
    bool exists(int slot) const override { return slots[slot]; }
    bool modified() const override { return dirty; }
    int currentSlot() const override { return open; }
};

struct NoTransport : ui::Transport {
    int stops = 0;
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override { ++stops; }
};

struct ScreenRig {
    engine::Document doc;
    FakeStore store;
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, nullptr, &store};
    ui::ProjectScreen screen;

    void act(ui::ActionType t, ui::Direction d = ui::Direction::Up) { screen.handle({t, d}, ctx); }
    void to(int field)
    {
        while (screen.field() > field) {
            act(ui::ActionType::Move, ui::Direction::Up);
        }
        while (screen.field() < field) {
            act(ui::ActionType::Move, ui::Direction::Down);
        }
    }
    void press() { act(ui::ActionType::Confirm); }
};

} // namespace

TEST_CASE("project screen: slot steps by 1 and 10 within 00-99")
{
    ScreenRig r;
    r.to(ui::ProjectScreen::Slot);
    r.act(ui::ActionType::ValueChange, ui::Direction::Right);
    CHECK(r.screen.slot() == 1);
    r.act(ui::ActionType::ValueChange, ui::Direction::Up);
    CHECK(r.screen.slot() == 11);
    for (int i = 0; i < 20; ++i) {
        r.act(ui::ActionType::ValueChange, ui::Direction::Up);
    }
    CHECK(r.screen.slot() == 99);
    r.act(ui::ActionType::ValueChange, ui::Direction::Left);
    CHECK(r.screen.slot() == 98);
    CHECK(r.store.calls.empty());
}

TEST_CASE("project screen: save asks again only before overwriting another project")
{
    ScreenRig r;
    r.to(ui::ProjectScreen::Save);
    r.press(); // empty slot 00: saves at once
    CHECK(r.store.calls == std::vector<std::string>{"save 0"});
    CHECK(r.screen.message() == "SAVED");
    r.press(); // slot 00 is the open project: saving again needs no question
    CHECK(r.store.calls.size() == 2);

    r.store.slots[5] = true; // another project lives in slot 05
    r.to(ui::ProjectScreen::Slot);
    for (int i = 0; i < 5; ++i) {
        r.act(ui::ActionType::ValueChange, ui::Direction::Right);
    }
    r.to(ui::ProjectScreen::Save);
    r.press();
    CHECK(r.store.calls.size() == 2);
    CHECK(r.screen.pending() == ui::ProjectScreen::Save);
    r.press();
    CHECK(r.store.calls.back() == "save 5");
    CHECK(r.screen.pending() == -1);
    CHECK(r.transport.stops == 0); // saving does not stop playback
}

TEST_CASE("project screen: load and new ask again when there are unsaved changes; anything else cancels")
{
    ScreenRig r;
    r.store.dirty = true;
    r.to(ui::ProjectScreen::New);
    r.press();
    CHECK(r.screen.pending() == ui::ProjectScreen::New);
    r.act(ui::ActionType::Move, ui::Direction::Up); // cancels
    CHECK(r.screen.pending() == -1);
    r.to(ui::ProjectScreen::New);
    r.press();
    r.act(ui::ActionType::Cut); // also cancels
    r.press();                  // a first press again
    CHECK(r.store.calls.empty());
    r.press();
    CHECK(r.store.calls == std::vector<std::string>{"new"});
    CHECK(r.transport.stops == 1);

    r.to(ui::ProjectScreen::Load);
    r.press(); // nothing unsaved now: loads at once (and the fake fails)
    CHECK(r.store.calls.back() == "load 0");
    CHECK(r.screen.message() == "SLOT IS EMPTY");
}

TEST_CASE("project screen: without storage, the file actions do nothing")
{
    engine::Document doc;
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry};
    ui::ProjectScreen screen;
    for (int i = 0; i < ui::ProjectScreen::Save; ++i) {
        screen.handle({ui::ActionType::Move, ui::Direction::Down}, ctx);
    }
    screen.handle({ui::ActionType::Confirm, ui::Direction::Up}, ctx);
    CHECK(screen.pending() == -1);
    ui::Framebuffer fb;
    screen.draw(fb, ctx); // draws "NO STORAGE" without touching a store
}

// --- M2.7: sample import ------------------------------------------------------------

namespace {

// A short mono WAV of `frames` frames, written to `file`.
void writeWav(const fs::path& file, int frames, float level = 0.5f)
{
    std::vector<float> pcm(static_cast<std::size_t>(frames), level);
    std::string error;
    REQUIRE(platform::writeFileAtomic(file, engine::io::encodeWav16(pcm, 1, 44100), error));
}

std::string slotText(const Song& s, int slot)
{
    const auto& f = s.samples[static_cast<std::size_t>(slot)].file;
    return std::string(f.data(), static_cast<std::size_t>(std::find(f.begin(), f.end(), '\0') - f.begin()));
}

std::string utf8(const fs::path& p)
{
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

} // namespace

TEST_CASE("the folder listing shows sub-folders first, then WAV files, and hides the rest")
{
    SessionRig r;
    TempDir lib;
    fs::create_directories(lib.path / "drums");
    fs::create_directories(lib.path / ".hidden");
    writeWav(lib.path / "b.wav", 10);
    writeWav(lib.path / "A.WAV", 10);
    std::string error;
    REQUIRE(platform::writeFileAtomic(lib.path / "notes.txt", bytes("x"), error));
    std::vector<ui::FileEntry> list;
    REQUIRE(r.session.listFolder(utf8(lib.path), list));
    REQUIRE(list.size() == 3);
    CHECK(list[0].name == "drums");
    CHECK(list[0].folder);
    CHECK(list[1].name == "A.WAV");
    CHECK(list[2].name == "b.wav");
    CHECK(list[2].bytes == 44 + 20);
    CHECK_FALSE(r.session.listFolder(utf8(lib.path / "nope"), list));
}

TEST_CASE("import puts a WAV in a slot; undo and redo bring the old and new audio back")
{
    SessionRig r;
    TempDir lib;
    writeWav(lib.path / "loop.wav", 300);
    const ui::StoreResult ok = r.session.importSample(utf8(lib.path), "loop.wav", 0x10);
    CHECK(ok.ok);
    CHECK(ok.message == "IMPORTED LOOP.WAV TO SLOT 10");
    CHECK(slotText(r.doc.song(), 0x10) == "loop.wav");
    REQUIRE(r.library.get(0x10) != nullptr);
    CHECK(r.library.get(0x10)->frames == 300);
    CHECK(r.library.get(0x10)->sampleRate == 44100);

    // Replace a kit sound, then undo: the kit sound comes back.
    REQUIRE(r.session.importSample(utf8(lib.path), "loop.wav", 0x00).ok);
    CHECK(r.library.get(0)->frames == 300);
    REQUIRE(r.doc.undo());
    r.session.sync();
    CHECK(slotText(r.doc.song(), 0) == "KIT:KICK");
    CHECK(r.library.get(0)->frames != 300);
    REQUIRE(r.doc.redo());
    r.session.sync();
    CHECK(r.library.get(0)->frames == 300);

    // A different file with the same name gets its own name.
    TempDir other;
    writeWav(other.path / "loop.wav", 50);
    REQUIRE(r.session.importSample(utf8(other.path), "loop.wav", 0x11).ok);
    CHECK(slotText(r.doc.song(), 0x11) == "loop~2.wav");
    CHECK(r.library.get(0x11)->frames == 50);

    // Long names: cut to fit, and a second file with the same long name still
    // gets its own (this used to loop for ever: the cut took the "~2" off again).
    const std::string longName = std::string(80, 'x') + ".wav";
    writeWav(lib.path / longName, 20);
    writeWav(other.path / longName, 30);
    REQUIRE(r.session.importSample(utf8(lib.path), longName, 0x13).ok);
    REQUIRE(r.session.importSample(utf8(other.path), longName, 0x14).ok);
    const std::string first = slotText(r.doc.song(), 0x13);
    const std::string second = slotText(r.doc.song(), 0x14);
    CHECK(first.size() == engine::model::kSampleFileLength - 1);
    CHECK(first.ends_with("~.wav"));
    CHECK(second.size() <= engine::model::kSampleFileLength - 1);
    CHECK(second.ends_with("~2.wav"));
    CHECK(r.library.get(0x14)->frames == 30);

    // Not a WAV: nothing changes.
    std::string error;
    REQUIRE(platform::writeFileAtomic(lib.path / "bad.wav", bytes("nope"), error));
    const auto edits = r.doc.editsMade();
    const ui::StoreResult bad = r.session.importSample(utf8(lib.path), "bad.wav", 0x12);
    CHECK_FALSE(bad.ok);
    CHECK(bad.message.starts_with("CANNOT IMPORT"));
    CHECK(r.doc.editsMade() == edits);
}

TEST_CASE("saving copies imported samples into the project; a fresh session loads them")
{
    TempDir lib;
    writeWav(lib.path / "pad.wav", 1234);
    TempDir projects;
    {
        engine::Document doc;
        engine::SampleLibrary library;
        app::ProjectSession session(doc, library, projects.path);
        session.newProject();
        REQUIRE(session.importSample(utf8(lib.path), "pad.wav", 0x20).ok);
        REQUIRE(session.save(4).ok);
        CHECK(fs::is_regular_file(session.folder(4) / "samples" / "pad.wav"));
    }
    fs::remove(lib.path / "pad.wav"); // the project no longer needs the original

    engine::Document doc;
    engine::SampleLibrary library;
    app::ProjectSession session(doc, library, projects.path);
    session.newProject();
    const ui::StoreResult l = session.load(4);
    CHECK(l.ok);
    CHECK(session.warnings().empty());
    REQUIRE(library.get(0x20) != nullptr);
    CHECK(library.get(0x20)->frames == 1234);

    // Saving again to another slot copies from the project folder.
    REQUIRE(session.save(5).ok);
    CHECK(fs::is_regular_file(session.folder(5) / "samples" / "pad.wav"));
}

TEST_CASE("a slot's saved name: read from its file, and read again when the file changes")
{
    SessionRig r;
    CHECK(r.session.savedName(4).empty()); // nothing saved there
    REQUIRE(r.doc.edit(setProjectName(r.doc.song(), "FIRST TAKE")));
    REQUIRE(r.session.save(4).ok);
    CHECK(r.session.savedName(4) == "FIRST TAKE");
    CHECK(r.session.savedName(5).empty());

    REQUIRE(r.doc.edit(setProjectName(r.doc.song(), "TAKE 2")));
    CHECK(r.session.savedName(4) == "FIRST TAKE"); // the file's name, not the open song's
    REQUIRE(r.session.save(4).ok);
    CHECK(r.session.savedName(4) == "TAKE 2");

    REQUIRE(r.doc.edit(setProjectName(r.doc.song(), "")));
    REQUIRE(r.session.save(4).ok);
    CHECK(r.session.savedName(4).empty());
    CHECK(r.session.savedName(-1).empty());
    CHECK(r.session.savedName(100).empty());
}

TEST_CASE("project screen: a question waiting for A again is forgotten when the screen is left")
{
    ScreenRig r;
    r.store.dirty = true;
    r.to(ui::ProjectScreen::New);
    r.press();
    REQUIRE(r.screen.pending() == ui::ProjectScreen::New);
    r.screen.leave(); // to another screen and back, minutes later
    CHECK(r.screen.pending() == -1);
    r.press();
    CHECK(r.store.calls.empty()); // asked again, not started new
    CHECK(r.screen.pending() == ui::ProjectScreen::New);
}

TEST_CASE("project screen: after RECOVER the cursor leaves the line that is no longer shown")
{
    struct RecoveryStore : FakeStore {
        bool available = true;
        ui::Recovery recovery() const override
        {
            ui::Recovery v;
            v.available = available;
            v.when = "2026-11-25 10:00";
            return v;
        }
        ui::StoreResult recover() override
        {
            available = false;
            return {true, "RECOVERED"};
        }
    };
    engine::Document doc;
    RecoveryStore store;
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, nullptr, &store};
    ui::ProjectScreen screen;
    screen.focusRecovery();
    screen.handle({ui::ActionType::Confirm, ui::Direction::Up}, ctx);
    REQUIRE_FALSE(store.recovery().available);
    CHECK(screen.field() == ui::ProjectScreen::Export);
}

TEST_CASE("a save that fails leaves the backups as they were")
{
    SessionRig r;
    for (int i = 0; i < 7; ++i) { // the project, then five backups of earlier saves
        REQUIRE(r.doc.edit(setTempo(r.doc.song(), static_cast<std::uint16_t>(100 + i))));
        REQUIRE(r.session.save(2).ok);
    }
    const fs::path dir = r.dir.path / "slot-02";
    auto snapshot = [&] {
        std::vector<std::vector<std::uint8_t>> all;
        for (int i = 1; i <= 5; ++i) {
            std::vector<std::uint8_t> b;
            std::string error;
            REQUIRE(platform::readFile(dir / "backups" / ("project-" + std::to_string(i) + ".trk"), b, error));
            all.push_back(b);
        }
        return all;
    };
    const auto before = snapshot();
    // The project can no longer be replaced, so the save fails. On Windows a read-only file
    // refuses it; on macOS and Linux replacing depends on the folder, so the slot's folder is
    // made read-only (its backups/ folder stays writable, so a rotation would still happen).
    constexpr auto kWrite = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
#ifdef _WIN32
    const fs::path locked = dir / "project.trk";
#else
    const fs::path locked = dir;
#endif
    fs::permissions(locked, kWrite, fs::perm_options::remove);
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 150)));
    for (int retry = 0; retry < 3; ++retry) {
        CHECK_FALSE(r.session.save(2).ok);
    }
    fs::permissions(locked, fs::perms::owner_write, fs::perm_options::add);
    const bool unchanged = snapshot() == before;
    CHECK(unchanged); // nothing rotated out for saves that never happened
}

TEST_CASE("screenshots: the first free name in the folder, and never over an old one")
{
    TempDir dir;
    CHECK(app::nextScreenshotPath(dir.path) == dir.path / "screenshot-001.png");
    std::string error;
    REQUIRE(platform::writeFileAtomic(dir.path / "screenshot-001.png", bytes("x"), error));
    CHECK(app::nextScreenshotPath(dir.path) == dir.path / "screenshot-002.png");
    for (int n = 2; n <= 999; ++n) {
        char name[32];
        std::snprintf(name, sizeof(name), "screenshot-%03d.png", n);
        std::ofstream(dir.path / name) << "x";
    }
    CHECK(app::nextScreenshotPath(dir.path).empty()); // all taken: none, rather than 999 again
}

TEST_CASE("projects whose samples share a name each play their own; a re-import replaces the audio")
{
    SessionRig r;
    TempDir src;
    const auto wav = [&](const char* sub, int frames) {
        fs::create_directories(src.path / sub);
        const std::vector<float> pcm(static_cast<std::size_t>(frames), 0.25f);
        std::string error;
        REQUIRE(platform::writeFileAtomic(src.path / sub / "kick.wav", engine::io::encodeWav16(pcm, 1, 48000), error));
        return (src.path / sub).string();
    };
    REQUIRE(r.session.importSample(wav("a", 100), "kick.wav", 0x10).ok);
    REQUIRE(r.session.save(1).ok);
    r.session.newProject();
    REQUIRE(r.session.importSample(wav("b", 200), "kick.wav", 0x10).ok);
    REQUIRE(r.session.save(2).ok);

    REQUIRE(r.session.load(1).ok);
    REQUIRE(r.library.get(0x10) != nullptr);
    CHECK(r.library.get(0x10)->frames == 100);
    REQUIRE(r.session.load(2).ok); // the same name in the same slot: still the other file
    REQUIRE(r.library.get(0x10) != nullptr);
    CHECK(r.library.get(0x10)->frames == 200);

    // The file edited and imported again under its name: the slot plays the new audio.
    REQUIRE(r.session.importSample(wav("b", 300), "kick.wav", 0x10).ok);
    REQUIRE(r.library.get(0x10) != nullptr);
    CHECK(r.library.get(0x10)->frames == 300);
}

TEST_CASE("paths with any characters: read, written and named in messages without throwing")
{
    // Cyrillic, CJK and an emoji: outside every Windows ANSI code page together. path::string()
    // would throw here on Windows; pathText gives UTF-8.
    TempDir t;
    const fs::path folder = t.path / fs::path(std::u8string(u8"Пример 音 \U0001F3B5"));
    const fs::path file = folder / fs::path(std::u8string(u8"кик.wav"));
    CHECK(platform::pathText(fs::path(std::u8string(u8"кик.wav"))) == "\xD0\xBA\xD0\xB8\xD0\xBA.wav");

    std::vector<std::uint8_t> got;
    std::string error;
    CHECK_FALSE(platform::readFile(file, got, error)); // missing: an error message, not an exception
    CHECK(error.find("\xD0\xBA\xD0\xB8\xD0\xBA.wav") != std::string::npos);

    REQUIRE(platform::writeFileAtomic(file, bytes("RIFF0000"), error));
    REQUIRE(platform::readFile(file, got, error));
    CHECK(got == bytes("RIFF0000"));

    // A size limit: the file is refused before it is read.
    CHECK_FALSE(platform::readFile(file, got, error, 4));
    CHECK(error.find("too big") != std::string::npos);
}

TEST_CASE("screenshots: a folder that cannot be looked in says why, rather than FULL")
{
    TempDir dir;
    std::string why;
    CHECK(app::nextScreenshotPath(dir.path / "missing", &why).empty());
    CHECK_FALSE(why.empty());
    why.clear();
    CHECK(app::nextScreenshotPath(dir.path, &why) == dir.path / "screenshot-001.png");
    CHECK(why.empty());
}

TEST_CASE("review fixes: a long UTF-8 sample name is cut between characters; the export folder's name with a trailing slash")
{
    SessionRig r;
    TempDir src;
    std::string name;
    for (int i = 0; i < 40; ++i) {
        name += "\xD0\x96"; // Cyrillic Zhe: two bytes
    }
    name += ".wav";
    const std::vector<float> pcm(100, 0.25f);
    std::string error;
    REQUIRE(platform::writeFileAtomic(src.path / fs::path(std::u8string(name.begin(), name.end())),
                                      engine::io::encodeWav16(pcm, 1, 48000), error));
    REQUIRE(r.session.importSample(platform::pathText(src.path), name, 0x10).ok);
    const auto& raw = r.doc.song().samples[0x10].file;
    const std::string slot(raw.begin(), std::find(raw.begin(), raw.end(), '\0'));
    REQUIRE_FALSE(slot.empty());
    // Valid UTF-8: every lead byte has all its continuation bytes.
    for (std::size_t i = 0; i < slot.size();) {
        const auto b = static_cast<unsigned char>(slot[i]);
        const std::size_t len = b < 0x80 ? 1 : (b >> 5) == 0x6 ? 2 : (b >> 4) == 0xE ? 3 : 4;
        REQUIRE(i + len <= slot.size());
        for (std::size_t k = 1; k < len; ++k) {
            REQUIRE((static_cast<unsigned char>(slot[i + k]) & 0xC0) == 0x80);
        }
        i += len;
    }

    r.session.setExportRoot(fs::path(platform::pathText(r.dir.path) + "/Mixes/"));
    CHECK(r.session.exportFolder() == "MIXES/NEW");
}

TEST_CASE("a slot empty in the project loaded next is emptied, not left with the last project's sample")
{
    SessionRig r;
    TempDir src;
    fs::create_directories(src.path / "a");
    const std::vector<float> pcm(100, 0.25f);
    std::string error;
    REQUIRE(platform::writeFileAtomic(src.path / "a" / "kick.wav", engine::io::encodeWav16(pcm, 1, 48000), error));
    REQUIRE(r.session.importSample(platform::pathText(src.path / "a"), "kick.wav", 0x10).ok);
    REQUIRE(r.session.save(1).ok);
    r.session.newProject();
    REQUIRE(r.session.save(2).ok); // slot 10 empty here

    REQUIRE(r.session.load(1).ok);
    REQUIRE(r.library.get(0x10) != nullptr);
    REQUIRE(r.session.load(2).ok);
    CHECK(r.library.get(0x10) == nullptr);
}
