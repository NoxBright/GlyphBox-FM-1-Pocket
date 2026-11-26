// BOUNCE (decision 0063): a phrase rendered once to a WAV with a marker at each note,
// loaded back as a Sample instrument sliced at them; and WAV markers on import.

#include "session.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/ui/sample_kit.hpp"
#include "tracker/ui/screens/phrase_functions_screen.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 48000;
constexpr std::uint32_t kStep = 6 * 960; // at 125 BPM a tick is 960 frames at 48 kHz

PhraseStep note(int n, int instrument = 0, std::uint8_t cmd = kCmdNone, std::uint8_t value = 0)
{
    PhraseStep s;
    s.note = static_cast<std::uint8_t>(n);
    s.instrument = static_cast<std::uint8_t>(instrument);
    s.cmd = cmd;
    s.cmdValue = value;
    return s;
}

std::unique_ptr<Song> kitSong()
{
    auto s = std::make_unique<Song>();
    REQUIRE(apply(*s, setTempo(*s, 125)));
    for (int i = 0; i < kStarterKitSize; ++i) {
        for (const EditOp& op : setSampleFile(*s, i, std::string(kKitPrefix) + std::string(kStarterKitNames[static_cast<std::size_t>(i)]))) {
            REQUIRE(apply(*s, op));
        }
        for (const EditOp& op : setInstrument(*s, i, makeSampleInstrument(static_cast<std::uint8_t>(i), "KIT"))) {
            REQUIRE(apply(*s, op));
        }
    }
    return s;
}

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-bounce-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

struct NoTransport : ui::Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

} // namespace

TEST_CASE("bounce: one pass of the phrase, a hit at each note that starts a step, then its tail")
{
    auto s = kitSong();
    REQUIRE(apply(*s, setPhraseStep(*s, 0, 0, note(48, 0))));
    REQUIRE(apply(*s, setPhraseStep(*s, 0, 4, note(48, 1))));
    REQUIRE(apply(*s, setPhraseStep(*s, 0, 6, note(50, 1, kCmdGlide, 0x40)))); // glides: not a new hit
    REQUIRE(apply(*s, setPhraseStep(*s, 0, 8, note(48, 2, kCmdRetrigger, 0x02)))); // its retriggers are not hits
    REQUIRE(apply(*s, setPhraseStep(*s, 0, 12, note(48, 0))));
    REQUIRE(apply(*s, setPhraseStep(*s, 0, 15, note(48, 0)))); // rings on after the pass
    const BounceResult r = bouncePhrase(*s, kitSamplesFor(*s, kRate), kRate, 3, 0);
    CHECK(r.ended);
    CHECK(r.hits == std::vector<std::uint32_t>{0, 4 * kStep, 8 * kStep, 12 * kStep, 15 * kStep});
    CHECK(r.phraseFrames == 16 * kStep);
    CHECK(r.stereo.size() / 2 > r.phraseFrames); // the last note's tail
    CHECK(r.stereo.size() / 2 < r.phraseFrames + kRate * 3);
    CHECK(r.peak > 0.01f);

    // LENGTH ends the pass sooner; a phrase without notes has no hits.
    REQUIRE(apply(*s, setPhraseLength(*s, 0, 8)));
    const BounceResult shorter = bouncePhrase(*s, kitSamplesFor(*s, kRate), kRate, 3, 0);
    CHECK(shorter.hits == std::vector<std::uint32_t>{0, 4 * kStep});
    CHECK(shorter.phraseFrames == 8 * kStep);
    CHECK(bouncePhrase(*s, kitSamplesFor(*s, kRate), kRate, 3, 1).hits.empty());
}

TEST_CASE("WAV markers: written as a cue chunk, read back on decode, kept in order inside the audio")
{
    std::vector<float> pcm(2 * 1000, 0.25f);
    std::vector<std::uint8_t> wav = io::encodeWavFloat(pcm, 2, kRate);
    const std::vector<std::uint32_t> cues{0, 250, 999, 1200}; // the last is past the end
    io::appendCueChunk(wav, cues);
    const auto riff = static_cast<std::uint32_t>(wav[4] | (wav[5] << 8) | (wav[6] << 16) | (wav[7] << 24));
    CHECK(riff == wav.size() - 8);
    const DecodeResult d = decodeWav(wav, "kit.wav");
    REQUIRE(d.sample);
    CHECK(d.sample->frames == 1000);
    CHECK(d.sample->cues == std::vector<std::uint32_t>{0, 250, 999});
    // Without markers: none.
    const DecodeResult plain = decodeWav(io::encodeWavFloat(pcm, 2, kRate), "plain.wav");
    REQUIRE(plain.sample);
    CHECK(plain.sample->cues.empty());
}

TEST_CASE("WAV metadata that claims gigabytes is refused, and the audio still loads")
{
    // A LIST/INFO entry that says it holds 4 GB, in a file of a few KB: dr_wav would ask for
    // 4 GB before reading it. The capped allocator refuses; the audio loads without markers.
    std::vector<float> pcm(2 * 1000, 0.25f);
    std::vector<std::uint8_t> wav = io::encodeWavFloat(pcm, 2, kRate);
    const auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            wav.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }
    };
    for (char c : std::string_view("LIST")) {
        wav.push_back(static_cast<std::uint8_t>(c));
    }
    u32(12);
    for (char c : std::string_view("INFOINAM")) {
        wav.push_back(static_cast<std::uint8_t>(c));
    }
    u32(0xFFFFFF00u);
    const auto riff = static_cast<std::uint32_t>(wav.size() - 8);
    for (int i = 0; i < 4; ++i) {
        wav[static_cast<std::size_t>(4 + i)] = static_cast<std::uint8_t>(riff >> (8 * i));
    }
    const DecodeResult d = decodeWav(wav, "odd.wav");
    REQUIRE(d.sample);
    CHECK(d.sample->frames == 1000);
    CHECK(d.sample->cues.empty());
}

TEST_CASE("a marker's point never lands after its frame, and at most a point before it (two in the last, as FFFF is the end)")
{
    for (std::uint32_t frames : {2u, 100u, 65536u, 100000u, 1234567u}) {
        for (std::uint32_t f : {0u, 1u, frames / 3, frames / 2, frames - 1}) {
            const std::uint16_t p = ui::pointAtOrBefore(f, frames);
            const std::uint32_t at = pointToFrame(p, frames);
            CAPTURE(frames);
            CAPTURE(f);
            CHECK(at <= f);
            CHECK(f - at <= (f == frames - 1 ? 2 : 1) * (frames / 0x10000u + 1));
        }
    }
}

TEST_CASE("BOUNCE on Phrase Functions: a WAV in bounces/, a new instrument sliced at each note, one undo step")
{
    TempDir dir;
    Document doc;
    SampleLibrary library;
    app::ProjectSession session{doc, library, dir.path};
    session.newProject();
    REQUIRE(doc.edit(setTempo(doc.song(), 125)));
    for (int step : {0, 4, 8, 12}) {
        REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, step, note(48, step / 4))));
    }
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, &library, &session};
    ui::PhraseFunctionsScreen screen;
    screen.open(0, 2);
    for (int i = 0; i < 5; ++i) {
        screen.handle({ui::ActionType::Move, ui::Direction::Down}, ctx);
    }
    REQUIRE(screen.field() == ui::PhraseFunctionsScreen::Bounce);

    const Song before = doc.song();
    doc.beginGroup(false);
    screen.handle({ui::ActionType::Confirm, ui::Direction::Up}, ctx);
    doc.endGroup();
    CHECK(screen.message() == "4 HITS TO INSTRUMENT 05");
    CHECK(fs::is_regular_file(dir.path / "bounces" / "BOUNCE-P00.wav"));

    // Instrument 05 (the first free one) plays sample slot 05, sliced at the four notes.
    const Instrument& inst = doc.song().instruments[5];
    REQUIRE(inst.type == InstrumentType::Sample);
    const SampleParams sp = readSampleParams(inst);
    CHECK(sp.sampleSlot == 5);
    CHECK(sp.slices == 4);
    const SampleData* data = library.get(5);
    REQUIRE(data != nullptr);
    CHECK(data->cues == std::vector<std::uint32_t>{0, 4 * kStep, 8 * kStep, 12 * kStep});
    const std::uint32_t startFrame = pointToFrame(sp.start, data->frames);
    const std::uint32_t endFrame = pointToFrame(sp.end, data->frames);
    CHECK(startFrame == 0);
    CHECK(endFrame == data->frames);
    for (int k = 1; k < 4; ++k) {
        const std::uint32_t at = sliceStartFrame(startFrame, endFrame, 4, k, &doc.song().slices[5], data->frames);
        CAPTURE(k);
        CHECK(at <= static_cast<std::uint32_t>(k) * 4 * kStep);
        CHECK(static_cast<std::uint32_t>(k) * 4 * kStep - at <= data->frames / 0x10000u + 1);
    }

    // One undo takes the instrument and the sample slot back; the file stays.
    REQUIRE(doc.undo());
    CHECK(doc.song() == before);
    CHECK(fs::is_regular_file(dir.path / "bounces" / "BOUNCE-P00.wav"));

    // Again: a new file beside the first.
    screen.handle({ui::ActionType::Confirm, ui::Direction::Up}, ctx);
    CHECK(fs::is_regular_file(dir.path / "bounces" / "BOUNCE-P00-2.wav"));

    // An empty phrase: nothing happens.
    screen.handle({ui::ActionType::NextItem, ui::Direction::Up}, ctx);
    const Song now = doc.song();
    screen.handle({ui::ActionType::Confirm, ui::Direction::Up}, ctx);
    CHECK(screen.message() == "NO NOTES TO BOUNCE");
    CHECK(doc.song() == now);
}

TEST_CASE("importing a WAV with markers slices the instrument at them")
{
    TempDir dir, lib;
    Document doc;
    SampleLibrary library;
    app::ProjectSession session{doc, library, dir.path};
    session.newProject();
    std::vector<float> pcm(4000, 0.5f);
    std::vector<std::uint8_t> wav = io::encodeWavFloat(pcm, 1, kRate);
    io::appendCueChunk(wav, std::vector<std::uint32_t>{100, 1000, 3000});
    std::string error;
    REQUIRE(platform::writeFileAtomic(lib.path / "hits.wav", wav, error));
    REQUIRE(session.importSample(lib.path.string(), "hits.wav", 0x20).ok);
    for (const EditOp& op : setInstrument(doc.song(), 0x10, makeSampleInstrument(0x20, "HITS"))) {
        REQUIRE(doc.edit(op));
    }
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, &library, &session};
    CHECK(ui::sliceAtMarkers(ctx, 0x10, 0x20) == 3);
    const SampleParams sp = readSampleParams(doc.song().instruments[0x10]);
    CHECK(sp.slices == 3);
    CHECK(pointToFrame(sp.start, 4000) <= 100);
    CHECK(pointToFrame(sp.start, 4000) >= 99);
}

TEST_CASE("BOUNCE of one note that starts late: START at it, no slices")
{
    TempDir dir;
    Document doc;
    SampleLibrary library;
    app::ProjectSession session{doc, library, dir.path};
    session.newProject();
    REQUIRE(doc.edit(setTempo(doc.song(), 125)));
    REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 4, note(48, 0))));
    NoTransport transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, &library, &session};
    ui::PhraseFunctionsScreen screen;
    screen.open(0, 0);
    screen.handle({ui::ActionType::PageJump, ui::Direction::Down}, ctx); // BOUNCE
    REQUIRE(screen.field() == ui::PhraseFunctionsScreen::Bounce);
    screen.handle({ui::ActionType::Confirm, ui::Direction::Up}, ctx);
    CHECK(screen.message() == "1 HIT TO INSTRUMENT 05");
    const SampleParams sp = readSampleParams(doc.song().instruments[5]);
    const SampleData* data = library.get(5);
    REQUIRE(data != nullptr);
    CHECK(sp.slices < 2);
    const std::uint32_t start = pointToFrame(sp.start, data->frames);
    CHECK(start <= 4 * kStep); // the four silent steps before the note are skipped
    CHECK(4 * kStep - start <= data->frames / 0x10000u + 1);
}

TEST_CASE("bounce: how long it takes, a usual phrase and the longest one (reported, for the UI thread)")
{
    auto s = kitSong();
    for (int step = 0; step < 16; step += 2) {
        REQUIRE(apply(*s, setPhraseStep(*s, 0, step, note(48, step % 5))));
    }
    const SampleBank bank = kitSamplesFor(*s, kRate);
    auto timed = [&](const Song& song) {
        const auto t0 = std::chrono::steady_clock::now();
        const BounceResult r = bouncePhrase(song, bank, kRate, 0, 0);
        const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return std::pair<double, double>{ms, static_cast<double>(r.stereo.size() / 2) / kRate};
    };
    const auto usual = timed(*s);
    // The longest a phrase can last: 16 steps of 32 ticks at 20 BPM, a minute, and a note at its end.
    REQUIRE(apply(*s, setTempo(*s, kMinTempo)));
    for (int i = 0; i < 16; ++i) {
        REQUIRE(apply(*s, setGrooveTicks(*s, 0, i, 32)));
    }
    const auto longest = timed(*s);
    MESSAGE("bounce: usual " << usual.second << " s of audio in " << usual.first << " ms; longest " << longest.second
                             << " s in " << longest.first << " ms");
    CHECK(longest.second > 60.0);
}

TEST_CASE("BOUNCE with all 999 names taken fails and leaves every old bounce alone")
{
    TempDir dir;
    Document doc;
    SampleLibrary library;
    app::ProjectSession session{doc, library, dir.path};
    session.newProject();
    REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 0, note(48, 0))));
    const fs::path bounces = dir.path / "bounces";
    fs::create_directories(bounces);
    std::ofstream(bounces / "BOUNCE-P00.wav") << "old";
    for (int n = 2; n <= 999; ++n) {
        std::ofstream(bounces / ("BOUNCE-P00-" + std::to_string(n) + ".wav")) << "old";
    }
    const ui::Bounced b = session.bouncePhrase(0, 0);
    CHECK_FALSE(b.result.ok);
    CHECK(b.result.message == "BOUNCE FAILED: 999 BOUNCES OF P00 ALREADY");
    std::ifstream last(bounces / "BOUNCE-P00-999.wav");
    std::string text;
    last >> text;
    CHECK(text == "old");
}
